# Native 4BARCODE 4B-2054L / Vretti 420B driver

A small, MIT-licensed Apple Silicon CUPS raster filter and model-specific PPD.
Adapted from [Glaucusec's 2054N driver](https://github.com/glaucusec/4barcode-macos-driver);
see [the source comparison and licensing decision](docs/implementation-comparison.md).

## AI conversion and disclaimer

This driver was converted and adapted with AI assistance (GitHub Copilot)
from the upstream Glaucusec driver for the 4BARCODE 4B-2054L / Vretti 420B.
It is a community project, not an official manufacturer driver.

**Provided AS IS, without warranty of any kind**, including warranties of
merchantability, fitness for a particular purpose, and noninfringement.
Use at your own risk. There is no guarantee of compatibility, continued
maintenance, or support. See [LICENSE](LICENSE) for the full MIT license,
warranty disclaimer, and limitation of liability.

**Verified on the target printer:** Wi-Fi RAW TSPL on TCP 9100, macOS CUPS
PDF printing on 4x6 stock, alignment, two copies, and consecutive jobs.
Installation, guarded uninstallation, repeated uninstallation, and restoration
were exercised on macOS 27.2.1 ARM64. USB and a clean second Mac remain untested.
See [validation results](docs/validation.md).

No Rosetta, manufacturer software, Homebrew runtime, print server, background
service, custom USB backend, or protected-system-directory modification.
The installed executable links only to macOS libcups and libSystem.

## Build and test

Requires Apple Silicon macOS 11 or later and Xcode or Command Line Tools.
Only macOS 27.2.1 was actually tested; older-runtime compatibility is not certified.

```sh
make
make test
make sanitize
make package
```

Tests generate real CUPS raster streams, check binary output, and exercise
Apple's PDF rasterizer without printing. CoreGraphics/CoreText are used only
by the test PDF generator, not the installed filter.

Output: `build/4B-2054L-0.1.0-arm64.pkg`.

The executable has an **ad-hoc signature**. The installer is **unsigned and
not notarized**; no Developer ID identity is bundled or implied. Local source
builds work without a developer certificate. For public distribution, sign
the executable with Developer ID Application before staging, sign the package
with Developer ID Installer, submit it with `xcrun notarytool submit --wait`,
then staple and verify it. Do not disable SIP or Gatekeeper globally.

`make test` validates PPD structure with `-I filters` because an unprivileged
build tree is not root-owned. After installation, `make validate-strict` runs
unrelaxed `cupstestppd -v` including filter ownership/path checks, with no
ignored checks. This distinction is intentional.

## Install

Open the locally built package in Installer, or:

```sh
sudo -A /usr/sbin/installer -pkg build/4B-2054L-0.1.0-arm64.pkg -target /
make validate-strict
```

`make install` builds/tests/packages first and then invokes Installer.
Repeated installation replaces only this package's four files:

```text
/Library/Printers/4Barcode2054L/Filter/rasterto2054l
/Library/Printers/4Barcode2054L/LICENSE
/Library/Printers/4Barcode2054L/uninstall.sh
/Library/Printers/PPDs/Contents/Resources/4B-2054L-native.ppd
```

Directories/executables are root:wheel 0755; PPD/license are 0644.
There are no installer scripts, service restarts, automatic queues, or changes
to the older manufacturer's PPD or LABEL filter. The receipt identifier is
`org.openprinting.community.4barcode2054l`.

## Add a printer

In System Settings > Printers & Scanners, add a printer and choose
**4BARCODE 4B-2054L / Vretti 420B Native 0.1.0** under Select Software.
For Wi-Fi use protocol **HP Jetdirect - Socket**, address `192.168.50.152`.
Do not select AirPrint or IPP unless the printer separately supports it.

Equivalent explicit queue setup:

```sh
sudo -A lpadmin -p Vretti_420B_Native -D "Vretti 420B Native ARM64" \
  -v socket://192.168.50.152:9100 \
  -P /Library/Printers/PPDs/Contents/Resources/4B-2054L-native.ppd -E
lp -d Vretti_420B_Native -o PageSize=4x6.Fullbleed shipping-label.pdf
```

The target printer's TCP 9100 and raw TSPL operation were verified. If your
printer has a different address, check connectivity with
`nc -vz -G 2 ADDRESS 9100` before diagnosing raster conversion.

For USB, connect the printer and use the exact URI reported by `lpinfo -v`
(usually `usb://4BARCODE/4B-2054L?...`) instead of the socket URI. Keep Apple's
USB backend. USB compatibility is supported by upstream LPrint's exact-model
report, **not yet locally verified with this driver**.

## Options

```sh
lp -d Vretti_420B_Native -n 2 -o PageSize=4x6.Fullbleed \
  -o PrintSpeed=4 -o Darkness=8 -o GapsHeight=3 shipping-label.pdf
lp -d Vretti_420B_Native -o PageSize=Custom.100x150mm document.pdf
```

| Option | Values | Default |
|---|---|---|
| PageSize | 2x4.Fullbleed, 4x4.Fullbleed, 4x6.Fullbleed, Custom.WxHmm | 4x6.Fullbleed |
| PrintSpeed | 2-6 inches/sec | 4 |
| Darkness | 0-15 | 8 |
| GapsHeight | 0-10 mm (also mark height) | 3 |
| PaperType | LabelGaps, LabelMark, Continue | LabelGaps |
| Origin | Default, Rotation180 | Default |
| MirrorImage / NegativeImage | False, True | False |
| HalftoneType | None, Ordered, FloydSteinberg | None |

Use the normal print dialog for portrait/landscape layout; `Origin` is an
additional 180-degree bitmap rotation. No resampling occurs in the filter.
The printhead is fixed at 203 dpi. Full-page media size comes from the raster
header, not the padded bitmap width. Custom PPD limits follow the inspected
manufacturer definition (up to approximately 108 mm x 2286 mm); extremes
are not hardware-certified.

Threshold mode preserves sharp barcodes and makes a gray strip appear as
black/white blocks. Select `HalftoneType=FloydSteinberg` or `Ordered` for
photographic gray simulation. Always scan an actual rendered shipping-label
barcode before production use.

The raster header's NumCopies takes precedence over the job count, since
macOS can expand copies to repeated raster pages. A zero header count falls
back to the validated job count (1-999). Never emits PRINT 0,1. Collated job
expansion belongs to the macOS renderer; no hardware collation is claimed.

## Uninstall

First remove or reconfigure queues using this driver. The uninstaller refuses
to strand a matching queue, including queues with custom names.

```sh
sudo -A lpadmin -x Vretti_420B_Native
sudo -A /bin/bash /Library/Printers/4Barcode2054L/uninstall.sh
```

Only the four native-driver files, empty dedicated directories, and this
package's receipt are removed. Unrelated queues, drivers, manufacturer
receipts, and system backends are left alone. Source checkout fallback:
`make uninstall`. Never remove a differently named queue without checking it.

## Troubleshooting and comparison

- Check `lpstat -p Vretti_420B_Native` and
  `lpstat -W not-completed -o Vretti_420B_Native`. Queue completion alone is
  not proof that paper printed.
- Run `make validate-strict`; then inspect ownership, `file` and
  `codesign --verify --strict` on the installed filter.
- Run `make test` to isolate the PDF/raster/filter stages from transport.
  Logs are in `build/cupsfilter.log`, output in `build/2054L-test.tspl`.
- To inspect CUPS filter-launch failures, use Console or the system print
  logs. Do not assume a generic "Printer not responding" identifies a
  filter error. This Mac successfully launched the native filter.
- Do not reuse the ZiJiang filter blindly: its 8-bit path ignores the raster
  color space and inverts this Mac's K-grayscale pages. The new filter
  distinguishes K (ink) from W (luminance).
- Compare two single-page raw outputs with
  `build/test-driver --compare output-a.tspl output-b.tspl`.
  This compares BITMAP payloads; exit 1 means different data, not a crash.
- Original manufacturer binary recovery and mobile captures remain optional
  diagnostics, not required runtime components. Never redistribute proprietary
  binaries. Capture only authorized printer traffic if future firmware fails.

CUPS/PPD APIs are deprecated by Apple/OpenPrinting and may disappear in a
future macOS release. This is a working legacy CUPS integration, not a promise
of compatibility after that removal.
