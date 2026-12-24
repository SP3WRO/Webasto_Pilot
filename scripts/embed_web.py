# Pakuje web/index.html do tablicy w firmware, więc wgrywa się tylko jeden plik.
Import("env")
import gzip, os
src = os.path.join(env["PROJECT_DIR"], "web", "index.html")
dst = os.path.join(env["PROJECT_DIR"], "src", "web_page.h")
data = gzip.compress(open(src, "rb").read(), 9, mtime=0)
out = "#pragma once\n#include <Arduino.h>\n// plik generowany, zmieniaj web/index.html\nconst size_t WEB_PAGE_LEN = %d;\nconst uint8_t WEB_PAGE[] PROGMEM = {%s};\n" % (len(data), ",".join(map(str, data)))
if not os.path.exists(dst) or open(dst).read() != out:
    open(dst, "w").write(out)
print("web: %d B po kompresji" % len(data))
