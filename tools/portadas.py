#!/usr/bin/env python3
"""Arma las imágenes de la burbuja y de la LiveArea con el arte de tu propia APK.

Uso: ./venv/bin/python tools/portadas.py apks/fz_2.0.8_dev.apk datos/portadas
CMake usa datos/portadas si existe; si no, los fondos lisos de extras/livearea. Son arte
del juego: la carpeta queda fuera de git.
La Vita exige tamaños exactos y PNG de 8 bits con paleta; si no, el VPK no se instala.
"""
import os, shutil, subprocess, sys, zipfile

import UnityPy
from PIL import Image, ImageDraw, ImageFont

AQUI = os.path.dirname(os.path.abspath(__file__))
AMARILLO, BLANCO, GRIS = (255, 214, 10), (255, 255, 255), (190, 175, 170)


def fuente(tam, estilo="Black"):
    try:  # la del título, si está en la PC; si no, la que trae Pillow
        r = subprocess.run(["fc-match", "-f", "%{family}|%{file}", f"Montserrat:style={estilo}"], capture_output=True, text=True).stdout
        if "Montserrat" in r:
            return ImageFont.truetype(r.split("|")[1], tam)
    except OSError:
        pass
    return ImageFont.load_default(tam)


def recorte(im, ancho, alto, escala, x, y):
    """im agrandada `escala` veces; (x, y) es la esquina del recorte. Lo que sobra queda negro."""
    g = im.convert("RGB").resize((round(im.width * escala), round(im.height * escala)), Image.LANCZOS)
    out = Image.new("RGB", (ancho, alto))
    out.paste(g, (-x, -y))
    return out


def oscurecer(im, desde, hasta, vertical=True):
    """Degradé a negro entre dos posiciones (en y, o en x)."""
    m = Image.new("L", im.size, 0)
    d = ImageDraw.Draw(m)
    for p in range(im.height if vertical else im.width):
        t = max(0.0, min(1.0, (p - desde) / (hasta - desde)))
        d.line([(0, p), (im.width, p)] if vertical else [(p, 0), (p, im.height)], fill=round(255 * t))
    im.paste((0, 0, 0), (0, 0), m)


def guardar(im, ruta):
    im.convert("RGB").quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG).save(ruta, optimize=True)
    print(ruta, im.size, os.path.getsize(ruta) // 1024, "KB")


def main(apk, salida):
    z = zipfile.ZipFile(apk)
    env = UnityPy.load(z.read("assets/bin/Data/data.unity3d"))
    quiero = {"Фон Коридор Зомби2": "pasillo", "Фон Улица": "calle"}
    arte = {}
    for o in env.objects:
        if o.type.name == "Texture2D":
            d = o.read()
            if d.m_Name in quiero:
                arte[quiero[d.m_Name]] = d.image.convert("RGB")
    assert len(arte) == 2, f"faltan fondos en la APK: {arte.keys()}"
    os.makedirs(salida, exist_ok=True)

    # Burbuja: los zombis de la calle, de cerca (la Vita la recorta en círculo)
    guardar(arte["calle"].crop((480, 150, 670, 340)).resize((128, 128), Image.LANCZOS), f"{salida}/icon0.png")

    # Fondo de la LiveArea. El botón de arranque tapa el centro (x 280-560, y 136-294).
    # La calle va abajo, para que las cabezas asomen, y el cielo que falta se completa espejado.
    im = recorte(arte["calle"], 840, 500, 1.0, 150, -115)
    franja = im.crop((0, 115, 840, 145))
    for i in range(4):
        franja = franja.transpose(Image.FLIP_TOP_BOTTOM)
        im.paste(franja, (0, 85 - 30 * i))
    oscurecer(im, 350, 445)
    d = ImageDraw.Draw(im)
    d.text((420, 428), "FLAT ZOMBIES", font=fuente(58), fill=AMARILLO, anchor="mm")
    d.text((420, 474), "CLEANUP & DEFENSE", font=fuente(20, "Bold"), fill=BLANCO, anchor="mm")
    guardar(im, f"{salida}/bg0.png")

    # Botón de arranque
    guardar(recorte(arte["pasillo"], 280, 158, 0.42, 41, 5), f"{salida}/startup.png")

    # Pantalla de carga
    im = recorte(arte["pasillo"], 960, 544, 1.36, 0, 0)
    d = ImageDraw.Draw(im)
    d.text((48, 190), "FLAT", font=fuente(84), fill=AMARILLO, anchor="ls")
    d.text((48, 268), "ZOMBIES", font=fuente(84), fill=AMARILLO, anchor="ls")
    d.text((52, 306), "CLEANUP & DEFENSE", font=fuente(24, "Bold"), fill=BLANCO, anchor="ls")
    d.text((52, 484), "Game by PaVolDev", font=fuente(18, "SemiBold"), fill=GRIS, anchor="ls")
    d.text((52, 510), "PS Vita port by tinchosalvatore", font=fuente(18, "SemiBold"), fill=GRIS, anchor="ls")
    guardar(im, f"{salida}/pic0.png")

    shutil.copy(os.path.join(AQUI, "../extras/livearea/template.xml"), salida)


if __name__ == "__main__":
    main(*sys.argv[1:3])
