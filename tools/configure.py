"""Einstellungen per USB setzen: configure.py PORT [Sekunden], JSON kommt über stdin."""
import json, sys, time, serial
cfg = json.dumps(json.load(sys.stdin), ensure_ascii=False, separators=(",", ":"))
s = serial.Serial(); s.port = sys.argv[1]; s.baudrate = 115200; s.timeout = 0.3; s.dtr = False; s.rts = False
s.open()
time.sleep(1.5)  # falls das Öffnen einen Neustart auslöst
s.reset_input_buffer()
s.write(b"\nconfig " + cfg.encode() + b"\n")
end = time.time() + float(sys.argv[2] if len(sys.argv) > 2 else 20)
while time.time() < end:
    line = s.readline().decode("utf-8", "replace").rstrip()
    if line.startswith(("config:", "Gw/oN", "Spiele", "WLAN", "MQTT")):
        print(time.strftime("%H:%M:%S"), line, flush=True)
