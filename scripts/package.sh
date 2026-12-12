#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
root="$PWD/build/root"
output="$PWD/build/4B-2054L-0.1.0-arm64.pkg"
filter="$root/Library/Printers/4Barcode2054L/Filter/rasterto2054l"
[[ -x "$filter" ]] || { echo "Run make package, not this script directly." >&2; exit 1; }
# Reject stale staging files rather than accidentally packaging another driver.
expected=$(cat <<'EOF'
.
./Library
./Library/Printers
./Library/Printers/4Barcode2054L
./Library/Printers/4Barcode2054L/Filter
./Library/Printers/4Barcode2054L/Filter/rasterto2054l
./Library/Printers/4Barcode2054L/LICENSE
./Library/Printers/4Barcode2054L/uninstall.sh
./Library/Printers/PPDs
./Library/Printers/PPDs/Contents
./Library/Printers/PPDs/Contents/Resources
./Library/Printers/PPDs/Contents/Resources/4B-2054L-native.ppd
EOF
)
actual=$(cd "$root" && /usr/bin/find . -print | LC_ALL=C /usr/bin/sort)
if [[ "$actual" != "$expected" ]]; then
  echo "Unexpected staging contents; refusing to package. Inspect build/root." >&2
  printf '%s\n' "$actual" >&2
  exit 1
fi
/usr/bin/lipo -verify_arch arm64 "$filter"
/usr/bin/codesign --verify --strict "$filter"
/usr/bin/pkgbuild --root "$root" --install-location / \
  --identifier org.openprinting.community.4barcode2054l \
  --version 0.1.0 --ownership recommended "$output"
/usr/sbin/pkgutil --payload-files "$output"
echo "Created unsigned installer: $output"
