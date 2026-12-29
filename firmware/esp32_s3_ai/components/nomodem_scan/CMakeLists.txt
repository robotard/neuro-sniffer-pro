# nomodem_scan — ESP-IDF component wrapper around NoModem's receive-only cell scanner.
#
# SPDX-License-Identifier: AGPL-3.0-or-later (the five SRCS below; see
# ../../third_party/NOMODEM_LICENSE_NOTICE.md for what that means for this repo)
#
# This compiles EXACTLY the five files upstream's own apps/cell_scan/main/CMakeLists.txt
# treats as the receive-only cell-search path (scan.c, pss.c, sss.c, synth.c, sib1.c —
# "plain C, also built on the PC" per cell_search.h). It deliberately does NOT add
# app_main.c or ../../lab_shell.c (that's NoModem's own CLI; NSP drives this through
# lte_sense.c instead, see firmware/esp32_s3_ai/src/lte_sense.c) and it deliberately
# does NOT add anything from apps/lte_sockets, components/lte_ue, lte_netif — see
# ADR-019 and the license notice for why that boundary matters and must stay.
#
# REQUIRES mirrors upstream's own main/CMakeLists.txt exactly (esp_sdr sdr_os lte_phy
# lte20 board_xtal esp_timer): esp_sdr is a shared RX+TX radio driver component, but
# scan.c's call graph never reaches its esp_sdr_tx_*/esp_sdr_dac_* entry points, which
# is exactly what the no_tx.cmake check two lines down verifies on the linked ELF
# rather than just trusting the source.
#
# KNOWN GAP, NOT YET VERIFIED: this component's REQUIRES (esp_sdr, sdr_os, lte_phy,
# lte20, board_xtal) live under third_party/nomodem/components/, not under this
# project's own components/. PlatformIO's espidf integration needs to be told about
# that second component directory (its own EXTRA_COMPONENT_DIRS) for this to resolve
# — check platformio.ini's board_build.cmake_extra_args note next to this file before
# assuming this builds clean. Flagged here rather than silently assumed working.

set(nomodem_root "${CMAKE_CURRENT_LIST_DIR}/../../third_party/nomodem")
set(cell_scan_main "${nomodem_root}/apps/cell_scan/main")

idf_component_register(
    SRCS "${cell_scan_main}/scan.c" "${cell_scan_main}/pss.c" "${cell_scan_main}/sss.c"
         "${cell_scan_main}/synth.c" "${cell_scan_main}/sib1.c"
    INCLUDE_DIRS "${cell_scan_main}"
    REQUIRES esp_sdr sdr_os lte_phy lte20 board_xtal esp_timer
)
# lte_phy_internal.h is private to lte_phy's own source dir, same trick upstream uses.
target_include_directories(${COMPONENT_LIB} PRIVATE "${nomodem_root}/components/lte_phy")
set_source_files_properties(
    "${cell_scan_main}/pss.c" "${cell_scan_main}/sss.c" "${cell_scan_main}/synth.c"
    PROPERTIES COMPILE_OPTIONS "-O2;-ffast-math"
)

# Reuse upstream's own build-time guarantee rather than re-deriving it: fails the build
# if any esp_sdr_dac_*/esp_sdr_tx_* symbol is actually linked into the final S3 image.
add_custom_command(TARGET ${CMAKE_PROJECT_NAME}.elf POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DELF=$<TARGET_FILE:${CMAKE_PROJECT_NAME}.elf>
            -P "${nomodem_root}/apps/cell_scan/no_tx.cmake")
