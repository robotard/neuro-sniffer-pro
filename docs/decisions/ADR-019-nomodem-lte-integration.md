# ADR-019 — NoModem LTE integration: passive sensing (S3) + lab-gated transmit, with hard exclusions

- Status: Track A **built** (code below), still short of "Accepted" — the
  AGPL-3.0/MIT call in Consequences §1 is still Rob's to make, not picked
  on his behalf (2026-12-29 update). Track B: Proposed, blocked, nothing
  built.
- Date: 2026-12-27 (Track A implementation added 2026-12-29)
- Domains: FW, SEC, DOC, HW
- Tags: [lte, nomodem, ghost-tracker, licensing, safety]

> **2026-12-29 update:** Track A is now implemented — see "Track A, as
> built" below, inserted after the original Decision section rather than
> rewriting it, so what was actually decided on 2026-12-27 stays visible.
> The FW-019 pin-assignment question this ADR's Track A depended on is
> also resolved as part of this: S3's SPI slave pins were documented all
> along (`hardware/PCBWAY_KICAD_AI_PROMPT_SPINE.md` line 87), a grep miss
> in ADR-018, corrected there and here.

## Context

`robotard/nomodem` (a fork of jonathanmuller/NoModem, HEAD `961c3ac` as read) turns an
ESP32-S3's existing Wi-Fi radio into a software-defined radio (via `esp-sdr`), runs
part of srsRAN's open-source LTE stack on the S3's two cores, and authenticates with
a SoftSIM (a profile file, not a physical SIM, via `onomondo-uicc`). The repo ships
two genuinely separate capabilities:

- **`apps/cell_scan`** — receive-only. Reads LTE broadcast channels (cell ID, PCI,
  band, width, operator PLMN, area code, signal/SNR). The build checks that no
  transmit code is present in this app at all.
- **`apps/lte_sockets`** — transmits. Signs in to a real operator's core network
  over a lab test cell using the SoftSIM identity, gets a real IP, does UDP/TCP.
  Gated behind `LTE_SOCKETS_LAB=1`, off by default in every build.

Three things came up discussing whether/how to fold this into NSP, each with its own
resolution below.

**1. The `LTE_SOCKETS_LAB=1` flag carries no legal weight by itself.** It is a local
build-time switch NoModem's own build system reads to decide whether the transmit
path compiles in at all — equivalent to `#define ENABLE_TX 1`. It doesn't register
with anyone or request permission from a regulator or operator. The upstream README
is explicit that two things are required together, not one: a shielded lab **and**
"the board cabled to a test cell you are allowed to use, and permission to transmit
on its frequencies." A Faraday enclosure solves the interference half only; it does
not grant the legal right to use licensed spectrum. That permission is external to
this repo and external to this ADR — it is Rob's to arrange and confirm in writing
before Track B (below) is ever built against real RF.

**2. Client/UE emulation vs. base-station emulation are categorically different.**
What exists today (`lte_sockets`) signs the board in to an *existing, already
authorized* lab cell using its own SoftSIM identity — the same relationship a phone
has to a real tower. It cannot make anyone else's phone connect to it. The capability
that would actually earn "device spoofing" / IMSI-catcher characterization — acting
*as* the base station so nearby phones attach to it — does not exist in NoModem
today. It is listed on the upstream roadmap as unimplemented ("base station mode",
upstream issue #34, pending the maintainer's own hardware/funding). NSP treats this
as permanently out of scope regardless of what upstream ships (see Decision).

**3. Band/emergency-service overlap check.** NoModem's radio only reaches commercial
LTE bands — tested on bands 1/3/7, tunable (untested) across parts of bands
2/4/23/25/30/66/70, roughly 1710–2690 MHz. This does not overlap aviation VHF
(108–137 MHz) or P25/TETRA/DMR/FirstNet public-safety ranges, and is very likely
outside what a radio built around a 2.4 GHz Wi-Fi synthesizer can physically reach
even via the raw-I/Q hack. Not relied upon as the safety mechanism (see Decision).

**4. Software licensing.** NoModem is AGPL-3.0. NSP firmware is MIT (ML models
closed-source per ADR-012). Importing NoModem source as a build dependency, not
merely a reference, would likely obligate the combined firmware image to be made
available under AGPL-3.0 to anyone who receives it — a material change from the
current MIT-firmware/closed-ML-model posture, for firmware intended to ship to
customers. This is a business/IP decision for Rob, not a technical one, and nothing
in Track A or B below is implemented until it's made (see Consequences §1).

**5. C5 portability.** The software layers above the radio (NAS, SIM auth, sockets)
are ordinary, reasonably portable C. The hard, unproven part — `esp-sdr`'s raw I/Q
bypass — is built against the ESP32-S3's specific Wi-Fi radio hardware/register
behavior. ESP32-C5 is a different core (RISC-V vs. the S3's Xtensa) with its own
dual-band 2.4/5GHz RF frontend design; nothing in esp-sdr or NoModem supports it,
and nobody has demonstrated the bypass on that silicon. Porting this to C5 would be
a separate, unproven RF reverse-engineering effort, not a config toggle.

## Decision

Two-track adoption, plus three standing exclusions that apply regardless of
licensing status or upstream changes.

**Track A — passive `cell_scan` as a fifth Ghost Tracker fusion input, on S3 only.**
NSP already carries an ESP32-S3-WROOM-1U-N16R8 whose on-chip Wi-Fi radio is
otherwise idle under the current architecture (C5 owns the dual-band RF frontend;
S3 is TFLite + SPI peripherals). Cell presence/PCI/signal becomes a fifth input to
the existing multi-source fusion (Wi-Fi CSI + Sub-GHz passive + BLE density +
Zigbee/Thread + now LTE cell), with no new hardware. Proceeds once the licensing
question (Consequences §1) is resolved. Engineering note, not a blocker: `esp-sdr`
takes exclusive control of the S3's raw I/Q path while scanning — needs a clean
handoff design against the existing SPI-slave task and any `classify()`/TFLite work
once that's wired up (see ADR-018's open S3 item).

**Track B — `lte_sockets` transmit, under `LTE_SOCKETS_LAB=1`.** Blocked. Not
integrated into firmware until Rob confirms, in writing (for the audit trail, same
standard as every other TX-capable feature in NSP), a specific licensed/permitted
test-cell arrangement — who operates the cell, what permission covers transmitting
on its frequencies, and what site/shielding is used. Once confirmed, this follows
the existing `WIFI_JAM`/`SUBGHZ_JAM` "SHIELDED ONLY" confirm-dialog pattern
(`EXTERNAL_API_SPEC.md`), not a bare compile flag alone.

**Standing exclusions (apply unconditionally, independent of the above):**

1. NoModem "base station mode" (upstream issue #34) is permanently excluded from
   NSP. Never pulled in, even if upstream ships it, even under Track B's licensing
   conditions. Same tier as the ES/aviation hardcoded exclusions in the project
   brief.
2. Any NoModem-derived transmit path is routed through the existing RP2350-enforced
   frequency whitelist (the ADR-003 pattern) as defense in depth, regardless of
   NoModem's own band limits — not relying on "the radio probably can't reach
   there anyway."
3. C5 is out of scope for this capability for now. No port is attempted while
   Track B's licensing question is unresolved for the one chip (S3) already in
   play; logged as a speculative backlog research question, not a near-term target.

## Track A, as built (2026-12-29)

- `robotard/nomodem` added as a **git submodule**
  (`firmware/esp32_s3_ai/third_party/nomodem`, pinned at `961c3ac` — the
  commit this ADR's Context section was written against), not vendored
  source. `firmware/esp32_s3_ai/third_party/NOMODEM_LICENSE_NOTICE.md`
  states the boundary in the same terms as Consequences §1 below and
  must be kept in sync with whichever option Rob eventually picks there.
- `firmware/esp32_s3_ai/components/nomodem_scan/` — a new ESP-IDF
  component compiling exactly the five files upstream's own
  `apps/cell_scan` treats as receive-only (`scan.c pss.c sss.c synth.c
  sib1.c`), re-running upstream's own `no_tx.cmake` `nm`-symbol check
  against the final S3 image as a build-enforced guarantee, not just a
  claim. Never references `apps/lte_sockets`, `components/lte_ue`, or
  `lte_netif`.
- `firmware/esp32_s3_ai/src/lte_sense.c` (+ `.h`) — new file, MIT,
  written for NSP. Runs `scan_run()` on LTE band 1 every 5 minutes,
  queues a `CELLSCAN:{...}` report (cell count, strongest cell's
  band/PCI/signal/SNR, SIB1 identity fields when decodable) into a ring
  buffer, same pattern `ghost_tracker.c` uses for `GHOST:{...}`
  (ADR-018). Deliberately a slow, low-rate sensor (full scan ≈1.5 min
  per upstream's own numbers) — not run at Ghost Tracker's 500ms
  cadence, and not fused with C5's CSI output in firmware yet (that's
  separate future work, not this change).
- **FW-019 resolved as part of this**: S3's SPI slave (`main.cpp`) was
  never actually implemented despite the file's own header comment
  claiming it — see ADR-018's correction note. Implemented here,
  mirroring ADR-018's C5 pattern exactly, on the now-confirmed pins
  (GPIO5=CS, GPIO6=CLK, GPIO7=MOSI, GPIO8=MISO). RP2350B's
  `route_cmd()` now does a real full-duplex `spi_transfer()` to S3 for
  `SUBGHZ_*`/`NFC_*`/`AI_*`/`MODEL_*`/`CELLSCAN_STATUS`, same as it
  already did for C5. `CELLSCAN_STATUS` added to
  `EXTERNAL_API_SPEC.md`; `SUBGHZ_*` etc. dispatch itself is still
  unimplemented, unchanged by this.
- **Consequences §1 (AGPL vs. MIT) is still open.** Built in a form
  that doesn't foreclose any of options (a)–(d): the submodule
  isolation and the explicit non-reference to transmit-capable
  components mean `nomodem_scan` can be shipped under AGPL terms, kept
  out of production builds, or replaced with a from-spec
  reimplementation later, without undoing this work. **Not shipped in
  any production build configuration until Rob picks one.**
- **One build-system seam is unverified**: `nomodem_scan`'s `REQUIRES`
  (`esp_sdr sdr_os lte_phy lte20 board_xtal`) live under the
  submodule's own `components/`, not this project's — PlatformIO's
  `framework = espidf` integration needs to be told about that second
  component directory, and that hasn't been confirmed against this
  project's actual toolchain. Flagged, not assumed working.

## Alternatives considered

- **Ignore NoModem entirely.** Rejected — passive cell-scan is a well-scoped,
  no-new-hardware win for Ghost Tracker's stated multi-source fusion goal.
- **Wait for upstream base-station mode before deciding anything.** Rejected —
  the standing exclusion above makes that moot; NSP's position doesn't change
  based on what upstream ships.
- **Strip the AGPL question by reimplementing only `cell_scan`'s logic from public
  LTE broadcast-channel specs, without importing NoModem source.** Live option,
  listed under Consequences §1(c) — avoids the licensing question entirely at the
  cost of re-doing real RF/DSP engineering work NoModem has already proven out.

## Consequences

1. **Open decision, blocking both tracks:** how to handle AGPL-3.0 vs. NSP's MIT
   firmware. Options on the table, none selected yet:
   (a) relicense the specific NSP module/subtree that imports NoModem code as
   AGPL-3.0, accepting the likely obligation to make the combined shipped firmware
   image available under AGPL-3.0 to recipients;
   (b) keep NoModem integration in a separate, clearly-marked research
   fork/branch that is never distributed to customers;
   (c) reimplement only the non-copyleft-sensitive pieces (e.g., `cell_scan`'s
   broadcast-channel decode) from public spec rather than importing AGPL source,
   keeping shipped firmware MIT-clean;
   (d) decline integration altogether.
   This ADR stays **Proposed**, not Accepted, until Rob picks one.
2. Hardware/resource: S3 Wi-Fi radio has exclusive use while `cell_scan` runs;
   needs a scheduling/handoff design against the SPI-slave task and TFLite
   inference once those are both live on S3.
3. New data type for Ghost Tracker fusion carries the same privacy posture as
   existing RF-fingerprinting features — cell identity + area code can localize a
   person/site, same caution NoModem's own README gives about not posting raw
   scans.
4. No change to NSP's existing hardcoded ES/aviation exclusions; this ADR adds to
   the same framework rather than creating a parallel one.

## References

- `robotard/nomodem` README, commit `961c3ac1c07193c6ed492eb3cc1704ffa9005651`
- `docs/EXTERNAL_API_SPEC.md` (`WIFI_JAM`/`SUBGHZ_JAM` "SHIELDED ONLY" confirm pattern)
- ADR-003 (ES monitor — notify not block; frequency whitelist)
- ADR-012 (ML models closed source alpha — MIT firmware licence precedent)
- ADR-017 (HAL role naming + control/data plane split)
- ADR-018 (C5 SPI slave + closed-loop reply path — open S3 item referenced above, now resolved)
- `firmware/esp32_s3_ai/src/lte_sense.c`, `lte_sense.h`
- `firmware/esp32_s3_ai/components/nomodem_scan/CMakeLists.txt`
- `firmware/esp32_s3_ai/third_party/NOMODEM_LICENSE_NOTICE.md`
- `firmware/esp32_s3_ai/src/main.cpp` (S3 SPI slave, FW-019 fix)
- `firmware/rp2350b_master/src/main.cpp` (`spi_transfer`, `CELLSCAN_STATUS` routing)
- Trello [FW-019](https://trello.com/c/GCU24g5E) (resolved, closed as part of this)
