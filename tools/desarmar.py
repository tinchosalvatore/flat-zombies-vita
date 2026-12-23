#!/usr/bin/env python3
"""Desarma tramos de libunity.so. El modo importa: a = ARM, t = Thumb (la librería mezcla los dos).
Uso: ./venv/bin/python tools/desarmar.py a|t <ini>-<fin>...   (en hexa, como los U+ de perfil.py)
"""
import os, subprocess, sys, tempfile

from perfil import Lib

if len(sys.argv) < 3 or sys.argv[1] not in ("a", "t"): sys.exit(__doc__)
L = Lib("libunity.so")
objdump = os.path.join(os.environ.get("VITASDK", os.path.expanduser("~/vitasdk")), "bin/arm-vita-eabi-objdump")
for tramo in sys.argv[2:]:
    ini, fin = (int(x, 16) for x in tramo.split("-"))
    o = L.off(ini)
    if o is None: sys.exit(f"{ini:x} no es código")
    with tempfile.NamedTemporaryFile() as t:
        t.write(L.b[o:o + fin - ini]); t.flush()
        r = subprocess.run([objdump, "-D", "-b", "binary", "-marm", f"--adjust-vma={ini:#x}"]
                           + (["-Mforce-thumb"] if sys.argv[1] == "t" else []) + [t.name],
                           capture_output=True, text=True, check=True)
    print("=====", tramo)
    for l in r.stdout.splitlines()[7:]:
        c = l.split("\t")
        print("\t".join([c[0].strip()] + c[2:]))
