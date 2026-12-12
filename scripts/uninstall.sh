#!/bin/bash
set -euo pipefail
if [[ $EUID -ne 0 ]]; then
  echo "Run with sudo -A /bin/bash $0" >&2
  exit 1
fi
# Refuse to strand a queue using this filter, including a custom-named queue.
shopt -s nullglob
for ppd in /etc/cups/ppd/*.ppd; do
  if /usr/bin/grep -Fq '/Library/Printers/4Barcode2054L/Filter/rasterto2054l' "$ppd"; then
    echo "Remove or reconfigure the queue using $ppd before uninstalling." >&2
    exit 1
  fi
done
/bin/rm -f /Library/Printers/4Barcode2054L/Filter/rasterto2054l \
  /Library/Printers/4Barcode2054L/LICENSE \
  /Library/Printers/PPDs/Contents/Resources/4B-2054L-native.ppd
receipt=org.openprinting.community.4barcode2054l
if /usr/sbin/pkgutil --pkg-info "$receipt" >/dev/null 2>&1; then
  /usr/sbin/pkgutil --forget "$receipt"
fi
/bin/rm -f /Library/Printers/4Barcode2054L/uninstall.sh
for directory in /Library/Printers/4Barcode2054L/Filter /Library/Printers/4Barcode2054L; do
  if [[ -d "$directory" ]]; then
    remaining=$(/bin/ls -A "$directory")
    if [[ -z "$remaining" ]]; then /bin/rmdir "$directory"; fi
  fi
done
echo "Removed only the native 2054L driver. No queues or system backends were changed."
