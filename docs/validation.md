# Validation record

Date: 2026-12-12. Host: Apple Silicon, macOS 27.2.1, Apple clang 21.
Hardware: user's Vretti 420B / 4B-2054L, 4x6-inch gap labels, 3 mm gap.

## Verified

- Native ARM64 executable built with strict compiler warnings and an ad-hoc
  signature; no x86_64 slice or Rosetta dependency.
- Runtime dependencies: `/usr/lib/libcups.2.dylib` and libSystem only.
- PPD structural validation passed. Following installation, unrestricted
  `cupstestppd -v ppd/4B-2054L.ppd` passed with **NO ERRORS FOUND**, including
  the real filter path and root ownership. No validation warnings.
- CUPS raster regression suite passed normally and with AddressSanitizer /
  UndefinedBehaviorSanitizer. Cases cover K/W polarity, 1-bit and 8-bit
  samples, RGB/RGBA/CMYK, transparency, odd widths, white padding, dithering,
  negative/dither interaction, software mirror/rotation, multi-page input,
  copy precedence/fallback, PPD defaults and job overrides, invalid options,
  unsupported layouts/resolutions, truncated pixels, and broken stdout.
- Apple's `cgpdftoraster` converted the generated 288x432-point PDF to
  812x1218, 203-dpi, 8-bit K raster. The native filter emitted 102 bytes per
  row, 1218 rows, and SIZE 101.600 mm,152.400 mm.
- TCP 9100 accepted a connection. With explicit approval, raw text and
  Code 128 barcode TSPL printed; the user confirmed correct output.
- Standalone package installed successfully, with root:wheel files and
  correct 0755/0644 modes. Payload contains exactly the dedicated filter,
  model PPD, MIT license, and uninstaller plus their parent directories.
- With approval, a dedicated socket queue printed the PDF through CUPS.
  The user confirmed the border and squares aligned correctly. Gray blocks
  thresholded to black/white as expected for the default rendering mode.
- A two-copy job followed by a separate one-copy job completed. The user
  confirmed exactly three additional labels, all correct.
- Uninstaller refused while the dedicated queue referenced the driver.
  After approved removal of that queue, uninstallation removed the four files,
  dedicated directories, and receipt. Running the source uninstaller again
  succeeded without errors.
- SHA-256 checks confirmed Apple's USB backend, the previous LABEL filter,
  and manufacturer's PPD remained unchanged through uninstall. Canon/Dell
  queue URI snapshots matched exactly. Reinstallation succeeded and the
  native Wi-Fi queue was restored without sending more labels.
- Reinstalling the final rebuilt package over the existing installation
  succeeded as an upgrade and preserved the enabled queue. Installed filter,
  PPD, and uninstaller match the source build byte-for-byte. The package
  script also correctly rejected an intentionally added unexpected staging
  file; the probe was removed.

## Measured upstream comparison

The same real macOS 4x6 raster was processed by locally compiled upstream
ZiJiang, upstream Glaucusec, and the new filter. Each emitted a 124236-byte
bitmap (102 x 1218):

| Comparison | Result |
|---|---|
| Glaucusec vs new | Payload bytes identical; BITMAP mode 0 vs 1 |
| ZiJiang vs new | All 124236 bytes differ; 123018 are full byte complements; remaining 1218 bytes differ in the meaningful high four bits, with white padding preserved |

The latter is an input color-space mismatch: this raster uses K, where 255
means ink. ZiJiang treats 8-bit samples as W, where zero means black.
This confirms an incompatibility in the previous replacement path, but does
not establish why its old queue reported "Printer not responding."

## Not verified / limitations

- USB was explicitly skipped at the user's request.
- No pristine second Mac installation, minimum macOS 11 runtime, Intel host,
  or future removal of CUPS/PPD support was tested.
- No proprietary original 2054L filter was recovered. Its architecture and
  output are unknown. No packet capture was required after raw TSPL succeeded.
- No 2054L compression or framing quirk was identified; only the tested
  uncompressed TSPL path is claimed.
- Speed/density/gap/black-mark/continuous/dither commands have regression
  coverage; physical speed measurement, density calibration, black-mark stock,
  and continuous stock were not tested.
- No actual carrier shipping document or scanner-based verification of its
  rasterized barcode was performed. Raw native printer barcode output worked.
- No cutter, peeler, thermal-transfer ribbon, hardware collation, printer
  status polling, or proprietary mobile-app framing is implemented.
- CUPS' read-header API uses the same return value for EOF and header failure;
  pixel truncation is rejected, but arbitrary trailing partial headers are
  not independently parsed. Do not treat this filter as a general raster
  forensic validator.
- Executable is ad-hoc signed; package is unsigned and not notarized.

Final intended state: native package installed; `Vretti_420B_Native` enabled at
`socket://192.168.50.152:9100`. Old driver files and unrelated queues preserved.
