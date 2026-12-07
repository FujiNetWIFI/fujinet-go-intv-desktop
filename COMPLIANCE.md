# Compliance

## Licensing

This project links jzIntv (GPL-2.0-or-later, Copyright (c) 1998-2020 Joseph
Zbiciak and contributors) into a combined work distributed under
GPL-3.0-or-later. See `LICENSE`, and `tools/jzintv/jzintv-fujinet.patch`'s
header for provenance of the FujiNet mailbox peripheral patch applied on top
(itself GPL, from the FujiNet project).

jzIntv's own upstream: <http://spatula-city.org/~im14u2c/intv/>. This
repository vendors the `20200712` source release by URL + SHA256
(`cmake/Dependencies.cmake`); see `cmake/StageJzIntv.cmake` for how the
FujiNet patch is applied on top of the pristine download.

## EXEC, GROM, and the ECS ROM

`exec.bin` (the Intellivision's system ROM / EXEC), `grom.bin` (the Graphics
ROM / GROM), and `ecs.bin` (the Entertainment Computer System's cartridge ROM,
needed only when ECS support is turned on in Settings) are Mattel Electronics
copyrighted firmware. They are **not** freely licensed and this project does
not have redistribution rights to them.

- `-DWITH_INTV_ROMS=ON` (the default for a local development build) embeds
  all three images from `tools/jzintv/roms/` into the binary via
  `tools/jzintv/embed-roms.py`, so a checkout boots straight to a live
  Intellivision (or, with no cartridge, the FujiNet config ROM) without any
  extra setup, and ECS can be enabled from Settings with no further steps.
  **A binary built this way must not be redistributed.**
- `-DWITH_INTV_ROMS=OFF` (what every artifact this repository publishes is
  built with) embeds none of the three images. The app reads them from the
  user's own ROM directory at run time, provisioned through Machine > Import
  BIOS... (a file, a zip such as MAME's `intv` set, or a folder: each dump is
  recognised by size and CRC32, whatever it is called, and written as
  `exec.bin`, `grom.bin` or `ecs.bin`; MAME's three 8K ECS pieces are joined).
  Until the Executive and Graphics ROMs are imported the app shows a "No
  Intellivision BIOS" page and does not start; without an imported `ecs.bin`,
  the ECS option in Settings is disabled.
  `core/tests/no_embedded_roms.py` is registered as a ctest against every
  built frontend executable (plus `boot_smoke`, once it exists) and fails the
  build if a distinctive slice of any of the three images is found in the
  shipped binary -- see that script's own header for how the check works and
  why it scans the whole file rather than a fixed offset.

## TutorVision EXEC and GROM

`wbexec.bin` (the TutorVision's RO9580 "WBEXEC", 8K words) and `wbgrom.bin`
(its GROM) are INTV Corp. firmware and are never embedded or shipped, whatever
`WITH_INTV_ROMS` says. The user imports them with Machine > Import BIOS...:
`wbexec.bin` is recognised as any 16 KB image whose first 8 KB is a known
EXEC (that half *is* the Mattel EXEC), `wbgrom.bin` by its CRC32. The
repository holds only that CRC32; the TutorVision test in `hwopts_test`
stands in for the WBEXEC with the embedded EXEC padded with 8 KB of $FF.

If you build with `WITH_INTV_ROMS=ON` for your own local testing, do not
distribute the resulting binary, package, `.deb`/`.rpm`, flatpak, `.app`
bundle, or installer to anyone else.

## FujiNet runtime

The bundled FujiNet runtime (`cmake/FujiNetRuntime.cmake`) is built from
[fujinet-firmware](https://github.com/FujiNetWIFI/fujinet-firmware)
(GPL-3.0-or-later), pinned by commit in `cmake/Dependencies.cmake`. It is
built as a shared library and `dlopen`'d at run time by
`core/src/fujinet_runtime.c` (`-DWITH_FUJINET=OFF` skips building it, which
`intv_session` tolerates at link time since the dependency is purely
run-time).

## Keypad overlay cards

The Controllers window draws the running game's keypad overlay card over each
handset (`data/overlays/`, embedded by `tools/overlays/embed-overlays.py`).

- **The card images** (209 JPGs) are scans of the original overlay cards,
  copied byte for byte from jzIntvImGui
  (https://github.com/jenergy/jzIntvImGui, commit
  `1565c4be2d4285b964b68605649cc386e83a1b12`). The artwork is the copyright of
  its publishers: Mattel Electronics and its successors (Intellivision
  Entertainment, Atari since 2024), and the third-party and homebrew
  publishers. No licence covers it, and jzIntvImGui's MIT licence covers its
  own code and data, not the art. The maintainer chose to bundle the cards in
  the published builds. `-DWITH_INTV_OVERLAYS=OFF` builds without them (no
  card is ever drawn).
- **The manifest** (`data/overlays/manifest.tsv`, which game takes which card)
  is derived from jzIntvImGui's `jzIntvImGui.default.ini` (MIT, notice in
  `data/overlays/README.md`) and from jzIntv's `src/name/name_list.c` (public
  domain).
- **stb_image** (`core/third_party/stb/stb_image.h`, v2.34, commit
  `1da9ade1e66195252114f5da497f244704a6c58d` of https://github.com/nothings/stb) decodes them:
  public domain or MIT, at your choice.
