#!/usr/bin/env python3
"""Arma el paquete de trofeos (TROPHY.TRP) con la lista de source/trofeos.def y arte de tu APK.

Uso: ./venv/bin/python tools/trofeos.py apks/fz_2.0.8_dev.apk datos/trofeos
CMake mete datos/trofeos/TROPHY.TRP en el VPK si existe. No está firmado: en la consola hace falta el
plugin NoTrpDrm. Si se cambia la lista después de publicar, subir VERSION.

El formato: cabecera de 0x40 bytes, una entrada de 0x40 por archivo y los archivos alineados a 16, todo
en big endian, con el SHA-1 del total en la cabecera (calculado con ese campo en cero).
"""
import hashlib, io, os, re, struct, sys, zipfile
from xml.sax.saxutils import escape

import UnityPy
from PIL import Image, ImageDraw, ImageOps

from portadas import AMARILLO, AQUI, BLANCO, fuente

ID, VERSION = "FLZV00001_00", "01.00"
TITULO, DETALLE = "Flat Zombies", "Flat Zombies: Cleanup & Defense. Game by PaVolDev, PS Vita port by tinchosalvatore"
MARCO = {"B": (190, 112, 56), "S": (200, 204, 212), "G": (250, 196, 40), "P": (150, 200, 235)}

# Fondo de cada ícono: textura y recorte (x, y, lado)
CIELO = ("Фон Мутант", 0, 0, 150)
FONDOS = {
    "P": ("Фон Мутант", 250, 40, 330), "KILLS": ("Фон Улица", 480, 150, 190), "MONEY": ("Фон Мутант Смена", 230, 40, 340),
    "MELEE_ONLY": ("Фон Коридор Зомби2", 360, 55, 210), "UNHURT": ("Фон Спецназ-", 480, 60, 330),
    "CORRIDORS": ("Фон Коридор Зомби2", 310, 20, 340), "HOSPITAL": ("Фон Учёные", 560, 0, 400), "DEFENSE": ("Фон Спецназ Ступеньки", 130, 0, 390),
    "OFFICE": ("Фон Этаж", 400, 20, 340), "ROOMS": ("Фон Ступеньки", 200, 0, 400), "STREET": ("Фон Улица", 60, 40, 330),
    "PARK": ("Фон Улица2", 280, 0, 340), "RESCUE": ("Фон Крыша", 330, 0, 390), "BRIDGE": ("Фон Город", 60, 0, 340),
}
# Silueta sobre el cielo rojo
SILUETAS = {"HANDGUN": "icon-DEagle", "SHOTGUN": "icon-Mossberg590", "RIFLE": "icon-AK308", "SNIPER": "icon-Barrett-M107A1",
            "SPECIAL": "icon-Cougar MS", "MELEE": "icon-Topor", "SILENCED": "icon-Sig-MPX", "BOUGHT": "icon-SCAR-H"}


def leer_lista():
    texto = open(os.path.join(AQUI, "../source/trofeos.def"), encoding="utf-8").read()
    filas = re.findall(r'^T\((\w),\s*(\w+),\s*(\w+),\s*(\d+),\s*"([^"]*)",\s*"([^"]*)"\)', texto, re.M)
    assert len(filas) == len(re.findall(r"^T\(", texto, re.M)), "hay una línea de trofeos.def que no se entiende"
    assert filas[0][0] == "P" and all(f[0] in "BSG" for f in filas[1:]) and len(filas) <= 64
    return filas


def sfm(lista, con_texto):
    s = ["<!--Sce-Np-Trophy-Signature: " + "x" * 320 + "-->", '<trophyconf version="1.1" platform="psp2" policy="large">',
         f" <npcommid>{ID}</npcommid>", f" <trophyset-version>{VERSION}</trophyset-version>",
         ' <parental-level license-area="default">0</parental-level>',
         f" <title-name>{escape(TITULO)}</title-name>", f" <title-detail>{escape(DETALLE)}</title-detail>"]
    for i, (grado, _, _, _, nombre, detalle) in enumerate(lista):
        s.append(f' <trophy id="{i:03d}" hidden="no" ttype="{grado}" pid="{"-1" if grado == "P" else "000"}">')
        if con_texto:
            s += [f"  <name>{escape(nombre)}</name>", f"  <detail>{escape(detalle)}</detail>"]
        s.append(" </trophy>")
    return ("\n".join(s + ["</trophyconf>"]) + "\n").encode()


def png(im):
    b = io.BytesIO()
    im.convert("RGB").quantize(256, dither=Image.Dither.FLOYDSTEINBERG).convert("RGB").save(b, "PNG", optimize=True)
    return b.getvalue()


def icono(arte, fila):
    grado, que, cual, cuanto, _, _ = fila
    clave = next(k for k in (cual, que, grado) if k in FONDOS or k in SILUETAS)
    tex, x, y, lado = FONDOS.get(clave, CIELO)
    im = arte[tex].convert("RGB").crop((x, y, x + lado, y + lado)).resize((240, 240), Image.LANCZOS)
    if clave in SILUETAS:
        alfa = ImageOps.contain(arte[SILUETAS[clave]].convert("RGBA").getchannel("A"), (190, 110), Image.LANCZOS)
        im.paste((0, 0, 0), ((240 - alfa.width) // 2, 100 - alfa.height // 2), alfa)
    d = ImageDraw.Draw(im)
    if int(cuanto) > 1:
        texto = "$25K" if que == "MONEY" else f"{int(cuanto):,}"
        d.text((120, 224), texto, font=fuente(52), fill=AMARILLO if que != "LEVEL" else BLANCO, anchor="ms", stroke_width=5, stroke_fill=(0, 0, 0))
    d.rectangle((0, 0, 239, 239), outline=MARCO[grado], width=9)
    return im


def titulo(arte):
    im = arte["Фон Коридор Зомби2"].convert("RGB").crop((60, 0, 787, 400)).resize((320, 176), Image.LANCZOS)
    d = ImageDraw.Draw(im)
    d.text((14, 78), "FLAT", font=fuente(34), fill=AMARILLO, anchor="ls")
    d.text((14, 110), "ZOMBIES", font=fuente(34), fill=AMARILLO, anchor="ls")
    return im


def empaquetar(archivos):
    pos = 0x40 + 0x40 * len(archivos)
    tabla, datos = b"", b""
    for nombre, b in archivos:
        relleno = -pos % 16
        datos += b"\0" * relleno + b
        tabla += struct.pack(">32sQQI12x", nombre.encode(), pos + relleno, len(b), 0)
        pos += relleno + len(b)
    trp = bytearray(struct.pack(">IIQIII20s16x", 0xDCA24D00, 2, pos, len(archivos), 0x40, 0, b"") + tabla + datos)
    trp[0x1C:0x30] = hashlib.sha1(trp).digest()
    return bytes(trp)


def main(apk, salida):
    lista = leer_lista()
    quiero = {f[0] for f in FONDOS.values()} | set(SILUETAS.values()) | {CIELO[0]}
    arte = {}
    for o in UnityPy.load(zipfile.ZipFile(apk).read("assets/bin/Data/data.unity3d")).objects:
        if o.type.name == "Texture2D":
            d = o.read()
            if d.m_Name in quiero:
                arte[d.m_Name] = d.image
    assert not quiero - arte.keys(), f"faltan en la APK: {quiero - arte.keys()}"
    iconos = [icono(arte, f) for f in lista]
    trp = empaquetar([("TROPCONF.SFM", sfm(lista, False)), ("TROP.SFM", sfm(lista, True)), ("ICON0.PNG", png(titulo(arte)))]
                     + [(f"TROP{i:03d}.PNG", png(im)) for i, im in enumerate(iconos)])
    os.makedirs(salida, exist_ok=True)
    open(f"{salida}/TROPHY.TRP", "wb").write(trp)
    hoja = Image.new("RGB", (10 * 130, (len(lista) + 9) // 10 * 130), (30, 30, 36))
    for i, im in enumerate(iconos):
        hoja.paste(im.resize((120, 120), Image.LANCZOS), (i % 10 * 130 + 5, i // 10 * 130 + 5))
    hoja.save(f"{salida}/vista.png")
    print(f"{len(lista)} trofeos ({', '.join(f'{sum(f[0] == g for f in lista)} {g}' for g in 'BSGP')}), {len(trp) // 1024} KB")


if __name__ == "__main__":
    main(*sys.argv[1:3])
