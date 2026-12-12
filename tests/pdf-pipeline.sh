#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
build/test-driver --pdf build/2054L-test.pdf
if ! /usr/sbin/cupsfilter -p ppd/4B-2054L.ppd -i application/pdf \
  -m application/vnd.cups-raster -o PageSize=4x6.Fullbleed \
  build/2054L-test.pdf >build/2054L-test.ras 2>build/cupsfilter.log; then
  cat build/cupsfilter.log >&2
  exit 1
fi
PPD="$PWD/ppd/4B-2054L.ppd" build/rasterto2054l 1 test "PDF raster test" 1 "" \
  build/2054L-test.ras >build/2054L-test.tspl
LC_ALL=C grep -aFq 'SIZE 101.600 mm,152.400 mm' build/2054L-test.tspl
LC_ALL=C grep -aFq 'BITMAP 0,0,102,1218,1,' build/2054L-test.tspl
echo "PASS: macOS PDF -> 812x1218 CUPS raster -> TSPL (no printing)"
