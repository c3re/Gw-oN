"""Serielle Meldungen mitlesen: serial_log.py PORT SEKUNDEN [reset]"""
import sys, time, serial
s = serial.Serial(); s.port = sys.argv[1]; s.baudrate = 115200; s.timeout = 0.3; s.dtr = False; s.rts = False
s.open()
started = "reset" not in sys.argv
if not started:
    s.rts = True; time.sleep(0.1); s.rts = False
end = time.time() + float(sys.argv[2])
while time.time() < end:
    line = s.readline().decode("utf-8", "replace").rstrip()
    started = started or line.startswith("LED-Reaktionsspiel") or line.startswith("Gw/oN")
    if line and started:
        print(time.strftime("%H:%M:%S"), line, flush=True)
if not started:
    sys.exit("keine Startmeldung")
