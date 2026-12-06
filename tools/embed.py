#!/usr/bin/env python3
"""Turn user-program ELF files into a C file the kernel links in (copied to /bin at boot)."""
import sys, os
out = sys.argv[1]
progs = sys.argv[2:]
with open(out, "w") as f:
    f.write("struct userbin { const char *name; const unsigned char *data; unsigned len; };\n")
    for i, p in enumerate(progs):
        d = open(p, "rb").read()
        f.write("static const unsigned char d%d[] = {%s};\n" % (i, ",".join(str(b) for b in d)))
    f.write("const struct userbin userbins[] = {\n")
    for i, p in enumerate(progs):
        n = os.path.splitext(os.path.basename(p))[0]
        f.write('  {"%s", d%d, %d},\n' % (n, i, len(open(p, "rb").read())))
    f.write("};\nconst int nuserbins = %d;\n" % len(progs))
