<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# DMR protocol and FEC modules

This directory contains a small, standalone C99 subset of the DMR hotspot
protocol code from [OpenGD77](https://github.com/open-ham/OpenGD77), which in
turn took these files from the MMDVM project by Jonathan Naylor G4KLX and
Ian Wraith. The main authors are Ian Wraith (BPTC19696) and Jonathan Naylor
G4KLX (CRC, LC, embedded data, slot type, Hamming, QR1676 and Reed-Solomon
code); Roger Clark VK3KYY / G4KYF ported them to OpenGD77.

Only the protocol/FEC layer is imported. The ordinary DMR hardware driver,
HR-C6000 code, `uiHotspot.c`, AMBE voice data and other vendor codec assets
are intentionally not part of this extraction.

## Source revision

The reference tree was `D:\tyt uv380\opengd77-ref\OpenGD77` at commit
`b843c1f` ("Merge pull request #2 from davidprush/patch-2").

Original paths in OpenGD77:

- `firmware/source/hotspot/<file>.c`
- `firmware/include/hotspot/<file>.h`

The extracted headers live in `openrtx/include/protocols/DMR/` and the
implementations in `openrtx/src/protocols/DMR/`.

## Source-to-destination map

| OpenGD77 file | AetherDX file | Status |
| --- | --- | --- |
| `BPTC19696.c/.h` | `BPTC19696.c/.h` | Extracted, GPL-2.0-or-later |
| `CRC.c/.h` | `DMRCRC.c/.h` | Extracted, functions renamed `DMRCRC_*` |
| `dmrDefines.c/.h` | `dmrDefines.c/.h` | Extracted, GPL-2.0-or-later |
| `DMREmbeddedData.c/.h` | `DMREmbeddedData.c/.h` | Extracted, GPL-2.0-or-later |
| `DMRFullLC.c/.h` | `DMRFullLC.c/.h` | Extracted, GPL-2.0-or-later |
| `DMRLC.c/.h` | `DMRLC.c/.h` | Extracted, GPL-2.0-or-later |
| `DMRShortLC.c/.h` | `DMRShortLC.c/.h` | Extracted, GPL-2.0-or-later |
| `DMRSlotType.c/.h` | `DMRSlotType.c/.h` | Extracted, GPL-2.0-or-later |
| `dmrUtils.c` | `dmrUtils.c` | **Not copied**: source header is GPL-2.0-only; rewritten, GPL-3.0-or-later |
| `dmrUtils.h` | `dmrUtils.h` | Extracted, GPL-2.0-or-later |
| `Hamming.c/.h` | `Hamming.c/.h` | Extracted, GPL-2.0-or-later |
| `QR1676.c/.h` | `QR1676.c/.h` | Extracted, GPL-2.0-or-later |
| `RS129.c/.h` | `RS129.c/.h` | Extracted, GPL-2.0-or-later |

## License review

The original file headers were checked individually before copying:

- `BPTC19696.c/.h`, `CRC.c/.h`, `dmrDefines.c/.h`, `DMREmbeddedData.c/.h`,
  `DMRFullLC.c/.h`, `DMRLC.c/.h`, `DMRShortLC.c/.h`, `DMRSlotType.c/.h`,
  `Hamming.c/.h`, `QR1676.c/.h`, `RS129.c/.h` and `dmrUtils.h` declare the
  GNU GPL "either version 2 of the License, or (at your option) any later
  version". They are retained as GPL-2.0-or-later and now carry the SPDX
  identifier `GPL-2.0-or-later`. The original copyright notices and GPL
  text are preserved.
- `dmrUtils.c` declares only "version 2 of the License" and has no "or later"
  clause. It was therefore treated as GPL-2.0-only and not copied. The five
  small bit-packing helpers it provided are needed by the other modules, so
  `dmrUtils.c` in this directory is a new implementation written for
  AetherDX and licensed GPL-3.0-or-later. It is not a copy of the OpenGD77
  file.
- AetherDX as a whole is GPL-3.0-or-later. A GPL-2.0-or-later module can be
  combined with it, so the extracted files keep their original license
  instead of being relabelled.

No reference-repository files were modified.

## Adaptations

The protocol logic was kept as close to the reference as possible. Changes
were limited to making it fit AetherDX's C99 and include conventions:

- Includes use the root-relative AetherDX form, e.g.
  `"protocols/DMR/BPTC19696.h"`; no `hotspot/...` paths remain.
- Public headers have `extern "C"` guards for the C++ unit test.
- The `DMRLC_T` typedef was replaced by `struct DMRLC` to follow the current
  OpenRTX style.
- `CRC_*` functions and the tables used by them were renamed to `DMRCRC_*`
  to avoid confusion with `core/crc.h`; the generic tables in `DMRCRC.c`,
  `QR1676.c` and `RS129.c` and the `m_state` object in
  `DMREmbeddedData.c` were made `static`.
- BPTC19696's OpenGD77 RAM-section attributes and its disabled debug helper
  were removed. The algorithm is unchanged.
- Missing declarations were added for `DMREmbeddedData_isValid()`,
  `DMREmbeddedData_reset()` and `DMRLC0()`, and the duplicate
  `DMREmbeddedData_getData()` declaration was removed.
- `dmrUtils.c` was rewritten as described above.

The BPTC19696, DMRShortLC and DMREmbeddedData implementations keep their
reference-repository module-global work buffers. They are not reentrant and
are intended to be called from one protocol context at a time.

## Tests

`tests/unit/DMR_protocol.cpp` is a Catch2 test executable (`dmr_protocol_test`).
The DMR sources are not in any firmware link list yet; only this standalone
test target builds them, with the C sources compiled as `-std=c99`.

Run it from the repository root:

```sh
meson compile -C build_linux dmr_protocol_test
meson test -C build_linux "DMR Protocol Test" --print-errorlogs
```

Coverage:

- `dmrUtils` byte/bit conversions for all 256 byte values and Hamming distance.
- CRC-8 check value for `"123456789"` is `0xF4`; CCITT-16 append/check round
  trips use the standard `"123456789"` result (`0x906E` reflected, `0xCE3C`
  non-reflected, stored in the module's byte order); five-bit CRC round trip.
- All six Hamming encoders round trip; each single-bit error position in each
  codeword is corrected.
- RS(12,9) encoding/checking uses the LC codeword obtained from OpenGD77's
  `VH_DMO1K` vector (`dstId` 9, `srcId` 1, parity bytes `46 D7 C4`); every
  single-byte corruption is rejected.
- BPTC(196,96) round trip and correction of every single-bit error in the
  196-bit code.
- QR(16,7) round trip for all 128 data values and correction of every
  single-bit error position. The low bit returned by the decoder is the
  codeword parity bit and is masked in the comparison.
- DMR slot type encode/decode for all colour-code/data-type pairs, plus the
  `VH_DMO1K` slot type (colour code 1, voice LC header).
- DMRLC field conversion through bytes and bits, and `DMRLC0` clearing.
- DMR Full LC encode/decode round trips for voice LC header and terminator,
  plus the upstream `VH_DMO1K` and `VT_DMO1K` vectors. Re-encoding the
  `VH_DMO1K` LC reproduces its 33-byte burst exactly.
- DMR Short LC round trips.
- DMREmbeddedData four-burst LC round trip with the reference LCSS sequence
  (1, 3, 3, 2), including the FLCO, IDs and packed raw LC bytes.

The upstream OpenGD77 tree contains no automated test suite for these files,
so the `VH_DMO1K`/`VT_DMO1K` bursts from `dmrDefines.c` are the only external
vectors used. The remaining checks are self-consistency/round-trip tests, not
over-the-air or hardware validation.

## Not extracted

- `uiHotspot.c` (USB/UI glue and OpenGD77 hardware integration)
- `firmware/source/hotspot/dmr_codec/*` and any AMBE binaries or vendor data
- HR-C6000/DMR transceiver driver, normal DMR OpMode, audio and UI code
- Any OpenGD77-specific startup, RAM-section, scheduler or display code
