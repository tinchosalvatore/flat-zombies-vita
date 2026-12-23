"""Junta en un solo archivo los shaders ya compilados por varias copias del juego.

Uso: ./venv/bin/python tools/juntar_shaders.py SALIDA.pack ENTRADA.pack [ENTRADA.pack ...]

Compilar un shader la primera vez congela la partida un par de segundos. El resultado
(FLZV00001.pack, en ux0:data/shader_cache/) sirve igual en Vita3K y en la consola.
Formato: registros de hash (u64), tamaño (u32) y datos. "FAIL": no compiló; se omite.
"""
import struct
import sys
from pathlib import Path


def leer(ruta: Path) -> dict[int, bytes]:
    datos, pos, salida = ruta.read_bytes(), 0, {}
    while pos + 12 <= len(datos):
        clave, tam = struct.unpack_from("<QI", datos, pos)
        pos += 12
        if pos + tam > len(datos):
            print(f"aviso: {ruta} termina cortado")
            break
        if tam and datos[pos : pos + tam] != b"FAIL":
            salida[clave] = datos[pos : pos + tam]
        pos += tam
    return salida


def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    todos: dict[int, bytes] = {}
    for nombre in sys.argv[2:]:
        nuevos = leer(Path(nombre))
        distintos = [c for c in nuevos if c in todos and todos[c] != nuevos[c]]
        if distintos:
            print(f"aviso: {nombre} trae {len(distintos)} shaders con otro contenido")
        todos.update(nuevos)
        print(f"{nombre}: {len(nuevos)} shaders")
    salida = Path(sys.argv[1])
    salida.parent.mkdir(parents=True, exist_ok=True)
    salida.write_bytes(b"".join(struct.pack("<QI", c, len(d)) + d for c, d in todos.items()))
    print(f"{salida}: {len(todos)} shaders, {salida.stat().st_size} bytes")


if __name__ == "__main__":
    main()
