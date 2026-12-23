#!/usr/bin/env python3
"""Arma la carpeta de datos del port a partir de tu APK (2.0.8, build 599).

    ./venv/bin/python tools/preparar_datos.py apks/fz_2.0.8_dev.apk datos/

Deja en <salida>/flatzombies lo que hay que copiar a ux0:data/flatzombies/.
El loader también puede extraer los assets solo, desde base.apk, pero en la
consola tarda: acá salen ya extraídos. crc_ok.txt le dice al loader cuáles
están verificados (zipfile comprueba el CRC al leer), para que no los relea.
"""
import hashlib
import shutil
import sys
import zipfile
from pathlib import Path

SHA256 = "98d5846b457642b2db09cbf93e175c3e8c31baea2ffbd0be0920f827e13dfae7"
LIBS = ("libunity.so", "libil2cpp.so", "libxlua.so")
ASSETS = ("assets/bin/Data/", "assets/aa/")
MANAGED = "assets/bin/Data/Managed/"  # Unity los busca en files/il2cpp/


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    apk, out = Path(sys.argv[1]), Path(sys.argv[2]) / "flatzombies"
    with open(apk, "rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != SHA256:
            sys.exit(f"{apk} no es la 2.0.8 esperada: las direcciones de carga no servirían.")

    def write(name, data):
        p = out / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)

    ok = []
    with zipfile.ZipFile(apk) as z:
        for lib in LIBS:
            write(f"lib/{lib}", z.read(f"lib/armeabi-v7a/{lib}"))
        for name in z.namelist():
            if name.startswith(ASSETS) and not name.endswith("/"):
                data = z.read(name)
                write(name, data)
                ok.append(name)
                if name.startswith(MANAGED):
                    write("files/il2cpp/" + name[len(MANAGED):], data)
    write("crc_ok.txt", "".join(n + "\n" for n in ok).encode())
    shutil.copyfile(apk, out / "base.apk")
    total = sum(p.stat().st_size for p in out.rglob("*") if p.is_file())
    print(f"{out}: {len(ok)} assets, {total / 2**20:.0f} MB. Copiar a ux0:data/flatzombies/")


if __name__ == "__main__":
    main()
