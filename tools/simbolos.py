#!/usr/bin/env python3
"""Pone nombre de método C# a direcciones de libil2cpp.so (metadata v31).

Uso: ./venv/bin/python tools/simbolos.py apks/fz_2.0.8_dev.apk 23b8e2c I+9e796c ...
     ./venv/bin/python tools/simbolos.py apks/fz_2.0.8_dev.apk --buscar Texto
Las direcciones son relativas a la librería (las "I+..." de log.txt).
Lo que no es código C# (el runtime de il2cpp) sale como el método anterior
más cercano con un desplazamiento grande: no hay que creerle a esos nombres.
"""
import bisect, struct, sys, zipfile

SECC = ["literal", "literalData", "string", "events", "properties", "methods", "paramDef", "fieldDef",
        "defData", "marshaled", "params", "fields", "genParams", "genConstr", "genCont", "nested",
        "interfaces", "vtable", "ifaceOff", "types", "images", "assemblies"]


def cargar(apk):
    z = zipfile.ZipFile(apk)
    md = z.read("assets/bin/Data/Managed/Metadata/global-metadata.dat")
    so = z.read("lib/armeabi-v7a/libil2cpp.so")
    magia, version = struct.unpack_from("<II", md)
    assert magia == 0xFAB11BAF and version == 31, (hex(magia), version)
    sec = {n: struct.unpack_from("<II", md, 8 + 8 * i) for i, n in enumerate(SECC)}

    def cad(i):
        o = sec["string"][0] + i
        return md[o:md.index(b"\0", o)].decode("utf-8", "replace")

    phoff, = struct.unpack_from("<I", so, 28)
    phes, phn = struct.unpack_from("<HH", so, 42)
    seg = [struct.unpack_from("<8I", so, phoff + i * phes) for i in range(phn)]
    seg = [(s[2], s[1], s[4]) for s in seg if s[0] == 1]  # vaddr, offset, filesz

    def a_off(va):
        for v, o, n in seg:
            if v <= va < v + n:
                return va - v + o

    def a_va(off):
        for v, o, n in seg:
            if o <= off < o + n:
                return off - o + v

    tipos_o, metodos_o = sec["types"][0], sec["methods"][0]
    tabla = []
    for i in range(sec["images"][1] // 40):
        im = struct.unpack_from("<10i", md, sec["images"][0] + 40 * i)
        nombre = cad(im[0])
        ptrs = None
        p = -1
        clave = b"\0" + nombre.encode() + b"\0"
        while ptrs is None:
            p = so.find(clave, p + 1)
            if p < 0:
                break
            va = struct.pack("<I", a_va(p + 1) or 0)
            q = -1
            while True:
                q = so.find(va, q + 1)
                if q < 0:
                    break
                n, arr = struct.unpack_from("<II", so, q + 4)
                o = a_off(arr)
                if q % 4 == 0 and 0 < n < 200000 and o:
                    ptrs = struct.unpack_from(f"<{n}I", so, o)
                    break
        if ptrs is None:
            print(f"aviso: {nombre} sin tabla de métodos", file=sys.stderr)
            continue
        for t in range(im[2], im[2] + im[3]):
            td = struct.unpack_from("<16i8H", md, tipos_o + 88 * t)
            for m in range(td[9], td[9] + td[16]) if td[9] >= 0 else ():
                nom, _, _, _, _, _, tok = struct.unpack_from("<7I", md, metodos_o + 36 * m)
                rid = (tok & 0xFFFFFF) - 1
                if rid < len(ptrs) and ptrs[rid]:
                    ns = cad(td[1])
                    tabla.append((ptrs[rid] & ~1, f"{ns + '.' if ns else ''}{cad(td[0])}::{cad(nom)}", nombre))
    tabla.sort()
    return tabla


def main():
    tabla = cargar(sys.argv[1])
    if sys.argv[2] == "--buscar":
        for a, n, im in tabla:
            if sys.argv[3].lower() in n.lower():
                print(f"{a:08x} {n} [{im}]")
        return
    print(f"{len(tabla)} métodos, desde {tabla[0][0]:x} hasta {tabla[-1][0]:x}")
    dirs = [t[0] for t in tabla]
    for a in sys.argv[2:]:
        v = int(a.split("+")[-1], 16)
        i = bisect.bisect_right(dirs, v) - 1
        print(a, "fuera del código C#" if i < 0 else f"{tabla[i][1]}+0x{v - dirs[i]:x} [{tabla[i][2]}]")


if __name__ == "__main__": main()
