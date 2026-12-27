#!/bin/sh
# Per USB aufspielen und die Startmeldung lesen: tools/flash.sh /dev/cu.usbserial-XXXX [Sekunden]
set -e
cd "$(dirname "$0")/.."
log=$(mktemp)
uvx --python 3.12 esptool --port "$1" --baud 460800 write-flash 0x0 .pio/build/d1_mini/firmware.bin >"$log" 2>&1 || { tail -8 "$log"; exit 1; }
grep verified "$log"
exec uvx --python 3.12 --with pyserial python tools/serial_log.py "$1" "${2:-5}" reset
