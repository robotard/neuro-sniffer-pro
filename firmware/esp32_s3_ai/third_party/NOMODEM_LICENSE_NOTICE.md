# NoModem — licensing boundary (read before touching this submodule)

`firmware/esp32_s3_ai/third_party/nomodem/` is a **git submodule**, not vendored
source. It tracks `robotard/nomodem` (upstream: `jonathanmuller/NoModem`),
pinned at commit `961c3ac`. Everything inside it is **AGPL-3.0-or-later**,
not MIT.

NSP's own firmware (everywhere outside this directory) is MIT. That is a
deliberate, load-bearing boundary, not an oversight:

- **Only `nomodem_scan` (see `firmware/esp32_s3_ai/components/nomodem_scan/`)
  references this submodule in any build.** That component compiles exactly
  five upstream files — `scan.c`, `pss.c`, `sss.c`, `sib1.c`, `synth.c`, the
  receive-only cell-search path also known upstream as `apps/cell_scan`
  (its own build deliberately contains no transmit code — see the upstream
  README). Nothing else in this submodule — `apps/lte_sockets`,
  `components/lte_ue`, `lte_phy`, `lte20`, `sdr_os`, `lte_netif`,
  `board_xtal` — is referenced by any `CMakeLists.txt`, `EXTRA_COMPONENT_DIRS`,
  or `REQUIRES` anywhere in this repo. It sits in the submodule checkout for
  reference and possible future work, not compiled into any firmware image.
- **If that ever changes** — if any shipped NSP build links against the
  transmit-capable parts of this submodule, or if `nomodem_scan` itself is
  ever distributed as part of a firmware image — the resulting binary must
  be distributed under AGPL-3.0-or-later, including making the complete
  corresponding source available to anyone who receives it. That is a
  licensing decision for Rob to make explicitly (see ADR-019), not something
  that should happen as a side effect of a CMake change. If `nomodem_scan`
  ships in a production image, flag it here and in ADR-019's status before
  merging, and update this notice.
- **The transmit-capable parts are separately gated for a different reason**
  — see ADR-019 and `EXTERNAL_API_SPEC.md` §6: LTE is licensed spectrum, and
  transmitting on it needs a real, confirmed, permitted test cell, not just
  a compile flag. That gate is independent of and in addition to the
  licensing boundary described above.

## Updating the pin

```sh
cd firmware/esp32_s3_ai/third_party/nomodem
git fetch origin
git checkout <new-commit>
cd ../../../..
git add firmware/esp32_s3_ai/third_party/nomodem
git commit -m "chore: bump nomodem submodule to <new-commit>"
```

Re-check after any bump that `apps/cell_scan/main/*.c` hasn't grown a
dependency on a transmit-capable component, and that `no_tx.cmake` (upstream's
own build-time check that the scanner contains no TX code) still exists and
still passes.
