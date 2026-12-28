#!/bin/sh
# Firmware über WLAN aufspielen: tools/ota.sh 10.2.4.79 (Kennwort aus include/secrets.h)
set -e
cd "$(dirname "$0")/.."
pw=$(sed -nE 's/^#define AP_PASSWORD "(.*)"/\1/p' include/secrets.h)
printf 'user = "admin:%s"\n' "$pw" | curl -sS -K - --digest --connect-timeout 10 -m 150 -H 'X-Gwon: 1' -w ' (HTTP %{http_code}, %{time_total}s)\n' \
  -F "firmware=@.pio/build/d1_mini/firmware.bin" "http://$1/api/update"
