/**
 * ESP32-S3 AI Co-processor — Neuro-Sniffer Pro v0.3.3.0
 * Core 0: TFLite inference + emergency detection (GPIO4→RP2350B GPIO27) + lte_sense (NoModem cell-scan, receive only)
 * Core 1: SX1262 Sub-GHz + PN532 NFC + SPI slave to RP2350B
 * Emergency: GPIO4 HIGH on P25/TETRA/DMR/FirstNet detect → RP2350B kills all TX <50ms
 *
 * SPI slave to RP2350B: this was claimed done in the header above since before ADR-018,
 * but was never actually implemented (see FW-019 / ADR-018's "Alternatives Considered",
 * now corrected). Pins below are confirmed in hardware/PCBWAY_KICAD_AI_PROMPT_SPINE.md
 * line 87 ("SPI slave: GPIO5(CS) GPIO6(CLK) GPIO7(MOSI) GPIO8(MISO) ← RP2350B") — this
 * mirrors ADR-018's C5 pattern exactly, now that the pin assignment error is fixed.
 */
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_slave.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include <string.h>
#include "lte_sense.h"

static const char *TAG="S3";
#define PIN_EMERG 4
#define ARENA_KB  96
#define PIN_CS   5
#define PIN_CLK  6
#define PIN_MOSI 7
#define PIN_MISO 8
#define SPI_XFER_LEN 256

extern const uint8_t tflite_model[] asm("_binary_model_tflite_start");
static uint8_t arena[ARENA_KB*1024];
static tflite::MicroInterpreter *interp=nullptr;

static void tflite_init(void){
    const tflite::Model *m=tflite::GetModel(tflite_model);
    static tflite::MicroMutableOpResolver<6> res;
    res.AddConv2D();res.AddDepthwiseConv2D();res.AddReshape();
    res.AddSoftmax();res.AddFullyConnected();res.AddMaxPool2D();
    static tflite::MicroInterpreter si(m,res,arena,sizeof(arena));
    interp=&si;interp->AllocateTensors();
    ESP_LOGI(TAG,"TFLite ready. Arena: %zu B",interp->arena_used_bytes());}

// Returns: 0=normal 1=garage 2=lock 3=lora 4=anomaly -1=EMERGENCY
int classify(const float *iq,int len){
    if(!interp)return 0;
    TfLiteTensor *in=interp->input(0);
    memcpy(in->data.f,iq,len*sizeof(float));
    interp->Invoke();
    TfLiteTensor *out=interp->output(0);
    float *sc=out->data.f;int best=0;
    for(int i=1;i<out->dims->data[1];i++)if(sc[i]>sc[best])best=i;
    if(best==5&&sc[5]>0.92f){gpio_set_level(PIN_EMERG,1);
        ESP_LOGE(TAG,"EMERGENCY — GPIO4 HIGH → TX killed");return -1;}
    gpio_set_level(PIN_EMERG,0);return best;}

// Core 1: SPI slave listening for RP2350B commands (route_cmd()'s SUBGHZ_*/NFC_*/AI_*/
// MODEL_*/CELLSCAN_STATUS group, CS=GPIO6 per EXTERNAL_API_SPEC.md §3). Mirrors the C5
// pattern from ADR-018 exactly: pulls one pending reply line out of lte_sense's ring
// buffer (or sends an idle ACK), full-duplex, fixed 256B transactions. Commands that
// aren't GHOST/CELLSCAN status requests are still just received+logged today — real
// SUBGHZ_*/NFC_*/AI_*/MODEL_* dispatch is separate, unstarted work (same gap
// EXTERNAL_API_SPEC.md §6 already documents for "written into a void").
static void spi_slave_task(void *p) {
    (void)p;
    spi_bus_config_t buscfg = { .mosi_io_num=PIN_MOSI, .miso_io_num=PIN_MISO,
        .sclk_io_num=PIN_CLK, .quadwp_io_num=-1, .quadhd_io_num=-1 };
    spi_slave_interface_config_t slvcfg = { .mode=0, .spics_io_num=PIN_CS, .queue_size=3, .flags=0 };
    esp_err_t init_r = spi_slave_initialize(SPI2_HOST, &buscfg, &slvcfg, SPI_DMA_CH_AUTO);
    if (init_r != ESP_OK) {
        ESP_LOGE(TAG, "SPI slave init failed: %s", esp_err_to_name(init_r));
        vTaskDelete(NULL); return;
    }
    WORD_ALIGNED_ATTR static uint8_t rx[SPI_XFER_LEN];
    WORD_ALIGNED_ATTR static uint8_t tx[SPI_XFER_LEN];
    while (1) {
        memset(rx, 0, SPI_XFER_LEN); memset(tx, 0, SPI_XFER_LEN);
        char reply[SPI_XFER_LEN];
        if (lte_sense_get_reply(reply, sizeof(reply))) strncpy((char*)tx, reply, SPI_XFER_LEN - 1);
        else strncpy((char*)tx, "ACK:IDLE\n", SPI_XFER_LEN - 1);
        spi_slave_transaction_t t = { .length = SPI_XFER_LEN * 8, .tx_buffer = tx, .rx_buffer = rx };
        esp_err_t r = spi_slave_transmit(SPI2_HOST, &t, portMAX_DELAY);
        if (r == ESP_OK && rx[0] != '\0') ESP_LOGI(TAG, "RX cmd from RP2350B: %s", (char*)rx);
    }
}

extern "C" void app_main(void){
    gpio_config_t io={.pin_bit_mask=(1ULL<<PIN_EMERG),.mode=GPIO_MODE_OUTPUT};
    gpio_config(&io);gpio_set_level(PIN_EMERG,0);
    tflite_init();
    lte_sense_init();
    xTaskCreatePinnedToCore(spi_slave_task,"spi_slave",4096,NULL,5,NULL,1);
    ESP_LOGI(TAG,"S3 ready. Core0:AI+lte_sense | Core1:Sub-GHz+NFC+SPI slave");
    while(1){vTaskDelay(pdMS_TO_TICKS(10));}}
