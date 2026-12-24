# Po kompilacji składa jeden plik do wgrania od adresu 0x0.
Import("env")
import os
def merge(source, target, env):
    b = env.subst("$BUILD_DIR")
    parts = [(0x1000, b + "/bootloader.bin"), (0x8000, b + "/partitions.bin")]
    for off, p in env.get("FLASH_EXTRA_IMAGES", []):
        o = int(str(env.subst(str(off))), 16)
        if o == 0xE000: parts.append((o, env.subst(str(p))))
    parts.append((0x10000, b + "/firmware.bin"))
    img = bytearray()
    for off, p in sorted(parts):
        img += b"\xff" * (off - len(img))
        img += open(p, "rb").read()
    open(b + "/webasto-pilot-full.bin", "wb").write(img)
    print("scalony obraz: %d B" % len(img))
env.AddPostAction("$BUILD_DIR/firmware.bin", merge)
