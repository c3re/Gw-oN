"""Bricht den Build ab, wenn die Firmware für ein WLAN-Update zu groß wird."""
import os
Import("env")  # noqa: F821

LIMIT = (958448 // 4096 * 4096) // 2 - 4096


def check(source, target, env):
    size = os.path.getsize(str(target[0]))
    print("WLAN-Update: %d von %d Bytes" % (size, LIMIT))
    if size > LIMIT:
        print("Fehler: Firmware zu groß für WLAN-Updates")
        return 1


env.AddPostAction("$BUILD_DIR/firmware.bin", check)  # noqa: F821
