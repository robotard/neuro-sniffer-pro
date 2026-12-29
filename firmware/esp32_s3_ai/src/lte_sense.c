/**
 * lte_sense.c — Passive LTE cell presence, a fifth RF-fusion input for Ghost Tracker
 * ESP32-S3-WROOM-1U-N16R8 | Neuro-Sniffer Pro v0.3.3.0
 *
 * New file, written for NSP, MIT licensed. It calls into the `nomodem_scan`
 * component (see ../components/nomodem_scan/), which compiles five files
 * vendored from the robotard/nomodem submodule (AGPL-3.0-or-later) — see
 * ../third_party/NOMODEM_LICENSE_NOTICE.md before changing what gets linked.
 *
 * LEGAL: receive only. scan_run() below never calls an esp_sdr TX/DAC entry
 * point, and nomodem_scan's CMakeLists re-runs upstream's own no_tx.cmake
 * check against the linked S3 image, so the build itself fails if a
 * transmit symbol is ever pulled in here. This file must never grow a call
 * into lte_sockets/lte_ue/lte_netif (the transmit-capable side of NoModem,
 * the `LTE_SOCKETS_LAB=1` path) — see ADR-019 for why that stays a separate,
 * currently-blocked decision, not something this file should casually add.
 *
 * What this adds: band-1 LTE broadcast-channel presence (cell count, the
 * strongest cell's PCI/band/signal/SNR, and SIB1 identity fields when a
 * cell is strong enough to decode one) as a periodic CELLSCAN:{...} report,
 * queued the same way ghost_tracker.c queues GHOST:{...} — picked up by the
 * S3 SPI slave task (main.cpp) and forwarded to RP2350B, same pattern as
 * ADR-018 on the C5 side. This is a parallel sensing vector, not fused with
 * Ghost Tracker's Wi-Fi CSI output in firmware yet — true cross-chip fusion
 * (one landscape map from both) is future work, tracked separately so this
 * stays a right-sized addition rather than a rewrite of Ghost Tracker.
 *
 * A full scan is slow (the upstream README: ~1.5 min for one band, longer
 * before a crystal value is known) and PRIVACY-sensitive (cell identity +
 * area code + operator point to the towers around the board, i.e. roughly
 * where it is) — so this runs on a long period, not Ghost Tracker's 500ms
 * cadence, and reports only the minimum needed for presence/landscape use,
 * not raw SIB1 dumps.
 */
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include "scan.h"        /* nomodem_scan component (submodule: apps/cell_scan/main/scan.h) */
#include "cell_search.h" /* same component: cell_search.h */
#include "lte_sense.h"

static const char *TAG = "LTE_SENSE";

/* Band 1 downlink, per the submodule's own apps/cell_scan/main/scan.c bands[] table
 * ({1, 21100, 21700}, MHz x10): 2110.0-2170.0 MHz in kHz. One band, not scan_run's
 * full multi-band sweep — keeps each pass bounded (~1.5 min per upstream's own
 * numbers) instead of the ~7 min full-band scan. */
static const int32_t band1_range[1][2] = {{2110000, 2170000}};
#define SCAN_PERIOD_S (5 * 60) /* every 5 minutes: this is a slow sensor, not a 20Hz one */
#define RING_SIZE_BYTES 1024
#define REPORT_MAX 192

static RingbufHandle_t lte_ring;
static struct cell cells[SCAN_CELLS_MAX];

static void report_strongest(const struct cell *c, int n) {
    char rep[REPORT_MAX];
    int l;
    if (n <= 0) {
        l = snprintf(rep, sizeof(rep), "CELLSCAN:{\"cells\":0}\n");
    } else {
        /* strongest by signal_db (least negative = closest to the tower) */
        int best = 0;
        for (int i = 1; i < n; i++) if (c[i].signal_db > c[best].signal_db) best = i;
        const struct cell *b = &c[best];
        if (b->sib1 && b->si.nplmn > 0) {
            l = snprintf(rep, sizeof(rep),
                "CELLSCAN:{\"cells\":%d,\"khz\":%ld,\"band\":%d,\"pci\":%d,\"signal_db\":%.1f,"
                "\"snr_db\":%.1f,\"tac\":%u,\"cell_id\":%u,\"plmn\":\"%03d%0*d\",\"barred\":%d}\n",
                n, (long)b->khz, b->band, b->pci, b->signal_db, b->snr_db,
                b->si.tac, b->si.cell_id, b->si.plmn[0].mcc, b->si.plmn[0].mnc_digits,
                b->si.plmn[0].mnc, (int)b->si.barred);
        } else {
            /* no SIB1 decode (weak cell, or not a 10MHz/2-port cell per upstream's
             * current limits) — still worth reporting presence + signal for fusion */
            l = snprintf(rep, sizeof(rep),
                "CELLSCAN:{\"cells\":%d,\"khz\":%ld,\"band\":%d,\"pci\":%d,\"signal_db\":%.1f,"
                "\"snr_db\":%.1f,\"sib1\":false}\n",
                n, (long)b->khz, b->band, b->pci, b->signal_db, b->snr_db);
        }
    }
    if (l > 0) xRingbufferSend(lte_ring, rep, (size_t)l, pdMS_TO_TICKS(10));
}

static void lte_sense_task(void *p) {
    (void)p;
    while (1) {
        int n = scan_run(band1_range, 1, CS_SHIFTS_WIDE, cells, SCAN_CELLS_MAX);
        if (n < 0) {
            ESP_LOGW(TAG, "scan_run failed (%d)", n);
            n = 0;
        }
        ESP_LOGI(TAG, "band 1 scan: %d cell(s)", n);
        report_strongest(cells, n);
        vTaskDelay(pdMS_TO_TICKS(SCAN_PERIOD_S * 1000));
    }
}

void lte_sense_init(void) {
    if (scan_init() != 0) {
        ESP_LOGE(TAG, "scan_init failed — nomodem_scan not sensing. Not fatal: the rest "
                      "of S3 (TFLite, emergency monitor, SX1262/PN532) is unaffected.");
        return;
    }
    lte_ring = xRingbufferCreate(RING_SIZE_BYTES, RINGBUF_TYPE_NOSPLIT);
    xTaskCreatePinnedToCore(lte_sense_task, "lte_sense", 8192, NULL, 3, NULL, 0);
    ESP_LOGI(TAG, "LTE cell-scan active. Receive only. Every %ds.", SCAN_PERIOD_S);
}

/* Same non-blocking pull pattern as ghost_tracker_get_reply() on C5 (ADR-018):
 * the S3 SPI slave task drains this instead of writing into a void. */
bool lte_sense_get_reply(char *out, size_t maxlen) {
    if (!lte_ring || !out || maxlen == 0) return false;
    size_t item_size = 0;
    void *item = xRingbufferReceive(lte_ring, &item_size, 0);
    if (!item) return false;
    size_t n = (item_size < maxlen - 1) ? item_size : maxlen - 1;
    memcpy(out, item, n);
    out[n] = '\0';
    vRingbufferReturnItem(lte_ring, item);
    return true;
}
