# Implementation comparison and adaptation decision

Source inspection performed 2026-12-12, before implementing the adaptation.

## Pinned references and licensing

| Reference | Inspected commit | License / decision |
|---|---|---|
| [ZiJiang](https://github.com/johnyped/ZiJiang-printer-driver-for-macos-arm64) | `c1eeb6ce67aeee599c20b065ece715b4e6a05367` | No LICENSE found in the inspected tree. Study behavior only; do not copy code or redistribute its binaries. |
| [Glaucusec](https://github.com/glaucusec/4barcode-macos-driver) | `197c3006902db325dab7525f437c1033ee443a81` | MIT. Best adaptation base; retain its notice in LICENSE. |
| [LPrint](https://github.com/michaelrsweet/lprint) | `46879373dbf5ac8bbf4638e4e379a0929dab02da` | Apache-2.0. Protocol reference only; no LPrint/PAPPL code or runtime dependency imported. |

This project adapts Glaucusec's luminance conversion, dithering, bitmap
transforms, page buffering, and TSPL generation. Its MIT license permits this.
No manufacturer code, binary, or PPD is redistributed.

## Technical comparison

| Area | ZiJiang 2054A | Glaucusec 2054N | LPrint generic TSPL |
|---|---|---|---|
| Input | CUPS v1 page header; file/stdin | CUPS v2 header; file/stdin | PAPPL raster callbacks |
| Monochrome | 1/8/24/32 bpp, largely inferred from bpp | K/W/SW, RGB, RGBA, CMYK with polarity conversion | Shared LPrint dither infrastructure |
| Bitmap | MSB first, zero = black, white byte padding | Same; internal black mask complemented before output | Dither output requested as W; raw byte rows |
| BITMAP mode | 1 (OR) | 0 (overwrite) | 1 (OR) |
| Size | Rounded integer mm; padded pixel width / 203 | One decimal mm; unpadded pixels / raster DPI | Media dimensions converted to integer mm |
| Initialization | REFERENCE, GAP, OFFSET, vendor SETC commands | GAP/BLINE, RIBBON, TEAR/PEEL/CUTTER, REFERENCE, DIRECTION | SIZE, DIRECTION, GAP/BLINE, DENSITY, optional SPEED, CLS |
| Defaults | Gap 3, density 6, speed 4, fixed 203 dpi | Gap 3, density 8, speed 4 | Gap/mark 3; speed left at printer default |
| Dither | Threshold, Bayer 8x8, Floyd; gamma | Threshold, Bayer 4x4, Floyd | Shared gamma/dither layer |
| Orientation | No explicit transform | Software mirror and 180-degree rotation | DIRECTION based on IPP orientation |
| Copies | argv[4] on every page | Header NumCopies authoritative; argv fallback | Header NumCopies or 1 |
| Multi-page | Yes; may PRINT after truncated pixels | Yes; complete page read before emitting | Callback lifecycle |
| Errors | Weak layout/read/write checks | Better size/layout checks; loose option parsing and buffered-output errors remain | PAPPL supplies transport/job lifecycle |
| Install | Replaces existing LABEL filter | Standalone, but installer links inside /usr/libexec | Printer application, not a drop-in CUPS filter |

OR versus overwrite after CLS should be equivalent for one opaque full-page
bitmap, but that is a protocol hypothesis, not a 2054L hardware result.
The adaptation uses mode 1 to match the exact-model LPrint success path.
No compression or proprietary framing is justified by current evidence.

## Exact-model evidence

[LPrint #195](https://github.com/michaelrsweet/lprint/issues/195) identifies
the Vretti 420B as USB `4BARCODE/4B-2054L`, advertising `CMD:CEZD`.
The reporter found v1.3.1 silent, then reported success using master and
`tspl_203dpi` on 2025-08-22. This verifies reported USB compatibility only,
not Wi-Fi or every firmware revision.

The relevant TSPL fix since v1.3.1 is
[`bedb1c4`](https://github.com/michaelrsweet/lprint/commit/bedb1c47626e5de3cd82e188b59125ad9cbc4d06),
2025-05-01: use `PRINT 1,1` when NumCopies is zero, rather than `PRINT 0,1`.
[Issue #188](https://github.com/michaelrsweet/lprint/issues/188) includes
USB capture evidence of the zero-copy failure on a TSPL printer. This is a
strong explanation for #195, not an isolated causal proof for the 2054L.
No 2054L-specific compression or initialization change was identified.

## Local findings

The Downloads backups specified in the brief were absent. The installed
`/Library/Printers/PPDs/Contents/Resources/4B-2054L.ppd` was readable and
already referenced the replacement LABEL filter. `cupstestppd` reproduced
the missing defaults, size naming, and zh_TW translation failures in the brief.

Its 203 dpi, K grayscale, zero margins, 2x4/4x4/4x6 sizes, custom-size limits,
speed 2-6, density 0-15, gap 0-10, and software orientation options inform
the new definition. Numerous generic cutter/peeler/brightness/storage and
translation entries are not evidence of installed hardware capabilities.
The new PPD does not copy those extensions.

The LABEL replacement is universal ARM64/x86_64. The original
`rastertosnailtspl-4barcode` was not found in the inspected locations;
its architecture and command stream remain unknown. Manufacturer recovery
and decompilation are not prerequisites for this minimal implementation.

Non-printing checks reached `192.168.50.152` by ICMP and opened TCP 9100
successfully. That establishes reachability, not acceptance of TSPL.
No Vretti queue was registered at inspection time; unrelated queues were
left untouched. No evidence yet identifies a macOS filter-launch restriction.

## Minimum adaptation

1. Retain the MIT filter's raster conversion, with strict pixel-layout,
   203 dpi, bounds, option, allocation, and output error checks.
2. Read PPD defaults as well as job options; preserve header-authoritative
   copies to avoid multiplying renderer-expanded pages.
3. Use uncompressed, white-padded, MSB-first BITMAP mode 1 and PRINT copies,1.
   Do not add vendor SETC commands or unsupported finishing hardware.
4. Create an English-only model PPD with standard names and valid defaults.
   Keep transport entirely in Apple's existing USB/socket backends.
5. Install the filter at a dedicated absolute path under /Library/Printers.
   Do not copy upstream's /usr/libexec symlink or restart CUPS.
6. Package only this model, its license, and a targeted uninstaller.

## Reproducible validation

Generate real CUPS raster streams with libcups; compare binary bitmap bytes
to hand-derived patterns, not merely command substrings. Cover K/W polarity,
odd-width padding, chunked RGB/CMYK/RGBA, dithering, transforms, multi-page
and renderer-expanded copies, malformed/truncated input, PPD defaults, and
failed stdout. A full-size 812x1218 raster exercises 4x6 dimensions.

Run the same suite under address/undefined-behavior sanitizers. Validate PPD
structure without root during builds, then run strict validation against the
installed root-owned filter without ignoring filter errors.
Build an ARM64 ad-hoc-signed executable and inspect
the expanded package's paths, architecture, modes, and receipt metadata.

Generated tests are protocol regression tests, not known-good 2054L captures.
Hardware acceptance requires raw printing, standard CUPS rasterization,
USB, Wi-Fi, scannable barcodes, alignment, copies, repeated jobs, and a clean
Mac installation/uninstallation. See [subsequent validation](validation.md)
for completed checks and remaining limitations.
