# Keypad overlay cards

The overlay cards the Controllers window draws over each handset's keypad
while a game that shipped with one is running.

- **Images:** 209 JPGs (203 cards, 6 of them with a separate right-hand
  card), 300x478, copied byte for byte from jzIntvImGui
  (https://github.com/jenergy/jzIntvImGui, `app/bin/resources/Images/Overlays/`,
  commit `1565c4be2d4285b964b68605649cc386e83a1b12`, 2026-12-05). They are
  scans of the original cards: the artwork is the copyright of its
  publishers (Mattel Electronics / Intellivision Entertainment / Atari, and
  the third-party and homebrew publishers). No licence covers them; they
  are bundled by the maintainer's choice. See COMPLIANCE.md. Two cards with
  an offensive hack title are left out.
- **manifest.tsv:** written by `tools/overlays/import-jzintvimgui.py`, then
  hand-editable. Its card-to-CRC map is derived from jzIntvImGui's
  `app/bin/jzIntvImGui.default.ini` (MIT, notice below), extended with
  same-name CRCs from jzIntv's public domain `src/name/name_list.c`, plus a
  hand table of short names (Baseball, Football, ...) for FujiNet netplay
  builds whose CRCs match nothing.

Build with `-DWITH_INTV_OVERLAYS=OFF` to leave the cards out of the binaries.

## jzIntvImGui licence (covers the manifest's ini-derived data)

MIT License

Copyright (c) 2021 jenergy

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
