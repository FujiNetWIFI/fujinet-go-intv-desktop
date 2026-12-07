# fujinet-go-intv-desktop

A self-contained Mattel Intellivision emulator with a built-in FujiNet, based
on [jzIntv](http://spatula-city.org/~im14u2c/intv/) patched with a FujiNet
mailbox peripheral (BoIP -- Bus Over IP -- to a real `fujinet-firmware`
instance bundled with the app). Part of the FujiNet Go Desktop family
alongside `fujinet-go-adam-desktop`, `fujinet-go-apple2-desktop`,
`fujinet-go-coco-desktop`, and `fujinet-go-msx-desktop`.

**Status: feature-complete locally, not yet released.** All four native
frontends (GNOME/GTK4, KDE/Qt6, Windows, macOS), the debugger window, the
skinned Controllers window (Intellivision II handsets) and ECS Keyboard window, and Linux/Windows packaging (DEB/RPM/TGZ, both
flatpak manifests, NSIS installer) exist and have been built and run --
GNOME/KDE/Windows verified directly (including via Wine for Windows), macOS
written but not yet compiled on real hardware. See `TODO` for the full
milestone-by-milestone history and exactly what remains: pushing to the
GitHub remote and getting all 5 CI workflows green there (macOS and Windows
CI in particular are the first real test of those builds outside this
machine), then cutting the `v0.1.0` release tag.

## Built-in Help

**Help ▸ FujiNet Go Intv Help** (Ctrl+Shift+H, ⌘? on a Mac) opens a searchable
Help, and the Help buttons in Preferences, the Controllers and ECS Keyboard windows,
the debugger and the console log open the topic for what they show. The text is
[data/help/help.md](data/help/help.md), which GitHub shows as it is; the build
embeds it and every frontend lays it out natively.

## External FujiNet

A switch in Preferences makes the app connect to another FujiNet instance at a host:port you enter, e.g. `127.0.0.1:65503`, instead of starting the built-in one.

## Building

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

By default this configures `FRONTEND=all` (whichever of GNOME/KDE it can
find on Linux, or the native frontend on Windows/macOS), `WITH_INTV_ROMS=ON`
(embeds Mattel's EXEC/GROM/ECS firmware for a zero-setup local build -- **not**
for redistribution, see `COMPLIANCE.md`), and `WITH_WEBVIEW=ON` (embeds the
FujiNet web UI via WebKitGTK/QtWebEngine).

Useful variations:

```sh
# Headless core + tests only, no GTK4/Qt6/WebKit dependencies, no ROMs
# embedded (what every published artifact is built with):
cmake -B build -DFRONTEND=none -DWITH_INTV_ROMS=OFF

# Just one frontend:
cmake -B build -DFRONTEND=gnome   # or kde, macos, windows
```

`ctest` runs 31 suites covering the headless jzIntv core, ROM embedding, the
frame/audio publish contract, pad and keyboard input mapping (including the
ECS keyboard/second controller pair and the ECS/Intellivoice/PAL machine
options), the Windows/evdev/macOS key-code tables, the keypad disc's 16-way
pointer geometry, the public session API, the peripheral bus' address decode
teardown (which the FujiNet cart hot-swap depends on), the debugger's symbol
table, the IntyBASIC source map and line stepping (the latter on a real
running machine, against a ROM built by the real `intybasic` and `as1600`),
STIC views and FujiBus packet decoder, and (when `WITH_INTV_ROMS=OFF`)
that no Mattel firmware bytes ended up in the shipped binary.

The ECS keyboard has three of those to itself, because its shifted layer is
reached by synthesising SHIFT rather than by a key of its own: `ecs_key`
pins the matrix bit each key writes, `ecs_scan` reads the result back over
the emulated bus to prove the synthesised SHIFT actually reaches a scan, and
`ecs_key_event` covers the host-side bookkeeping -- releasing Shift before
the key it shifted must not strand a bit, which would leave the machine
reading SHIFT on every later keystroke.

`hid_keys` deserves a note: it checks all three platforms' key-code tables
from whatever host it runs on, deliberately. The maintainer has no Windows
machine, so a mistake in the Windows table is otherwise invisible until a
user reports that some key will not map -- which is exactly how the missing
fallback those tables replaced was found.

Set `INTV_OPEN_DEBUGGER=1`, `INTV_OPEN_KEYPAD=1` and/or (Windows only)
`INTV_OPEN_SETTINGS=1` in the environment before launching a built frontend
to have it open those windows on startup. The Windows one exists because
that frontend is only ever exercised by cross-building and running under
Wine, where there is no way to drive a menu.
`INTV_DEBUGGER_TAB` picks the debugger's tab when it opens: a number from 0,
or the start of a tab's name (`cpu`, `basic`, `memory`, `breakpoints`, `watches`, `cart`, `trace`, `history`, `stic`, `symbols`, `fujinet`).
`INTV_BASIC_IMPORT=<file.bas or folder>` imports IntyBASIC source into the
debugger's BASIC tab as it opens, and `INTV_BASIC_BREAK=<name.bas>:<line>` sets
a breakpoint on one of its lines (GNOME, KDE and Windows; macOS is unbuilt like
the rest of its debugger).

## Project layout

- `core/` -- the toolkit-agnostic session library (`intvsession.h`): vendored
  jzIntv (`core/jzintv-generated/`, staged and patched by
  `cmake/StageJzIntv.cmake`), the headless SDL-free `gfx_desktop`/
  `snd_desktop` backends, frame/audio publish-and-copy buffers, pad/keyboard
  input injection, settings/paths, the debugger and STIC-view helpers
  (`core/debugger/`), and `core/tests/`.
- `frontends/{gnome,kde,macos,windows}/` -- one native UI per platform, each
  wrapping the same `core/` library: fixed 4:3 display, a debugger window
  (BACKTAB/MOB grid/GRAM-GROM sheet/palette), a skinned Controllers window for
  the hand controllers (Intellivision II handsets) and an ECS Keyboard window, and a Settings dialog for the four machine
  options -- ECS (the Entertainment Computer System: a second controller
  pair, its own keyboard, and extra sound), Intellivoice (speech synthesis),
  NTSC/PAL video standard, and Console (Intellivision, or the TutorVision /
  INTV88 that jzIntv already emulates once given the TutorVision EXEC). ECS and Intellivoice are tri-state
  (Auto/Off/On, matching jzIntv's own cart-metadata-driven default);
  changing any of the four restarts the emulator to apply. The ECS
  keyboard has its own input-mode toggle (in Settings, or live from a
  frontend's View menu) since the host keyboard can't drive both the ECS
  keyboard and the hand controllers at once. In that mode keys are read by
  the character they type rather than by position, so `%`, `/`, `+`, `-`,
  `=`, `?` and the rest reach the machine from the key that prints them --
  the ECS's own shifted layer is nothing like a PC's (`%` lives on
  SHIFT+left-arrow over there, `/` on SHIFT+7). ECS is only selectable once
  an `ecs.bin` has been embedded or imported -- see `COMPLIANCE.md`.
- **Machine > Import BIOS...** imports the Mattel ROMs from files, a zip (MAME's
  `intv` set works) or a folder; **Import Cartridge to SD...** and **Open SD
  Folder** put `.rom`/`.bin`/`.int`/`.itv` images (and their `.cfg`) where
  CONFIG finds them.
- `tools/jzintv/` -- the jzIntv source patch, staging/patch scripts, and the
  Mattel EXEC/GROM/ECS images used for `WITH_INTV_ROMS=ON` builds.
- `tools/icons/` -- icon rendering (`make-icons.py`) from `data/icons/src/`
  into every installed size plus `.icns`/`.ico`.
- `build-aux/` -- flatpak manifests (GNOME + KDE) and the Windows NSIS
  installer script. Note: despite the name, this is committed source, not a
  build directory (see `.gitignore`'s `!build-aux/` exception).
- `.github/workflows/` -- per-platform CI (`linux.yml`, `macos.yml`,
  `windows.yml`), `flatpak.yml`, and `release.yml` (tag-triggered, builds and
  uploads every artifact; fails if the `vX.Y.Z` tag doesn't match
  `CMakeLists.txt`'s `project() VERSION`).

## Cutting a release

Bump `project(... VERSION x.y.z)` in `CMakeLists.txt` (and the matching
`<release version="x.y.z">` entry in both frontends'
`data/*.metainfo.xml`), commit, then push a `vx.y.z` tag. `release.yml`
verifies the tag matches before building anything.

## License

GPL-3.0-or-later. See `LICENSE` and `COMPLIANCE.md`.
