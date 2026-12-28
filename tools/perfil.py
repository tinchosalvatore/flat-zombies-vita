#!/usr/bin/env python3
"""Lee muestras.bin (source/na_sample.c) y dice en qué funciones se va el tiempo.

Uso: ./venv/bin/python tools/perfil.py <muestras.bin> [profundidad]
Cada muestra trae las direcciones de retorno que había en la pila, también las viejas que
quedaron debajo del puntero de pila. Una llamada vale solo si la distancia
hasta la anterior es justo lo que su función reserva en la pila (se lee de su prólogo).
La punta puede ser la última llamada que se hizo y no la actual: es una aproximación.
"""
import bisect, collections, contextlib, functools, os, pathlib, struct, sys

LIB = pathlib.Path(__file__).parent.parent / "datos/flatzombies/lib"
ESTADO = {1: "corriendo", 2: "listo, sin núcleo", 4: "listo, sin núcleo", 8: "esperando"}


class Lib:
    def __init__(self, nombre):
        self.b = b = (LIB / nombre).read_bytes()
        sho, = struct.unpack_from("<I", b, 32)
        n, istr = struct.unpack_from("<HH", b, 48)
        s = [struct.unpack_from("<10I", b, sho + 40 * i) for i in range(n)]
        nom = lambda o: b[s[istr][4] + o:b.index(b"\0", s[istr][4] + o)].decode()
        self.sec = {nom(x[0]): x for x in s}
        _, _, _, va, off, tam, *_ = self.sec[".ARM.exidx"]
        self.inicios = sorted((va + i + (((w & 0x7FFFFFFF) ^ 0x40000000) - 0x40000000)) & ~1
                              for i in range(0, tam, 8) for w in struct.unpack_from("<I", b, off + i))
        self.plt = self.leer_plt()

    def leer_plt(self):
        dyn, st, rel, plt = (self.sec[k] for k in (".dynsym", ".dynstr", ".rel.plt", ".plt"))
        got = {}
        for i in range(0, rel[5], 8):
            o, info = struct.unpack_from("<II", self.b, rel[4] + i)
            p = st[4] + struct.unpack_from("<I", self.b, dyn[4] + 16 * (info >> 8))[0]
            got[o] = self.b[p:self.b.index(b"\0", p)].decode()
        r = {}
        for a in range(plt[3], plt[3] + plt[5] - 8, 4):  # add ip,pc,#; add ip,ip,#; ldr pc,[ip,#]!
            x, y, z = struct.unpack_from("<III", self.b, plt[4] + a - plt[3])
            if x >> 12 != 0xE28FC or y >> 12 != 0xE28CC or z >> 12 != 0xE5BCF: continue
            rot = lambda v: ((v & 255) >> (2 * (v >> 8 & 15)) | (v & 255) << (32 - 2 * (v >> 8 & 15))) & 0xFFFFFFFF
            r[a] = got.get((a + 8 + rot(x) + rot(y) + (z & 0xFFF)) & 0xFFFFFFFF)
        return r

    def off(self, va):  # solo código; el de C# está en una sección aparte
        for n in (".text", "il2cpp"):
            t = self.sec.get(n)
            if t and t[3] <= va < t[3] + t[5]: return va - t[3] + t[4]

    @functools.lru_cache(None)
    def funcion(self, ret):
        """(inicio, palabras de pila) de la función que contiene la dirección de retorno"""
        thumb, va = ret & 1, ret & ~1
        ini = self.inicios[max(0, bisect.bisect_right(self.inicios, va) - 1)]
        o, fin = self.off(ini), self.off(va)
        if o is None or fin is None or fin - o > 200000: return None
        b, mejor, abierto = self.b, None, 0
        while o < fin:
            if thumb:
                h, = struct.unpack_from("<H", b, o)
                h2 = struct.unpack_from("<H", b, o + 2)[0] if h >= 0xE800 else 0
                ancho = 4 if h >= 0xE800 else 2
                push = lr = 0
                if h >> 8 in (0xB4, 0xB5): push, lr = bin(h & 0x1FF).count("1"), h >> 8 & 1
                elif h == 0xE92D: push, lr = bin(h2).count("1"), h2 >> 14 & 1
                elif h == 0xF84D and h2 & 0xFF00 == 0xED00: push, lr = (h2 & 255) // 4, 1
                elif h & 0xFFBF == 0xED2D and h2 >> 8 & 0xE == 0xA: push = h2 & 255
                elif h & 0xFF80 == 0xB080: push = h & 127
                elif h & 0xFBEF == 0xF1AD and h2 & 0x8F00 == 0x0D00: push = imm_t(h, h2) // 4
                elif h & 0xFBFF == 0xF2AD and h2 & 0x8F00 == 0x0D00: push = ((h >> 10 & 1) << 11 | (h2 >> 12 & 7) << 8 | h2 & 255) // 4
                salto = h >> 12 == 0xD or h >> 11 == 0x1C or h & 0xF500 == 0xB100 or (h >> 11 == 0x1E and h2 >> 15) or h >> 7 in (0x8E, 0x8F)
            else:
                w, = struct.unpack_from("<I", b, o)
                ancho, push, lr = 4, 0, 0
                if w >> 16 == 0xE92D: push, lr = bin(w & 0xFFFF).count("1"), w >> 14 & 1
                elif w & 0xFFFFF000 == 0xE24DD000:
                    r = 2 * (w >> 8 & 15)
                    push = (((w & 255) >> r | (w & 255) << (32 - r)) & 0xFFFFFFFF) // 4
                elif w & 0xFFBF0E00 == 0xED2D0A00: push = w & 255
                elif w & 0xFFFFF000 == 0xE52DE000: push, lr = (w & 0xFFF) // 4, 1
                salto = w >> 25 & 7 == 5
            if lr: mejor, abierto = [ini if o - self.off(ini) < 24 else ini + o - self.off(ini), push], 1
            elif push and abierto: mejor[1] += push
            if salto: abierto = 0
            o += ancho
        return tuple(mejor) if mejor else None

    def importada(self, ret):
        """nombre de la función importada, si la llamada anterior a ret va a la PLT"""
        t = self.destino(ret)
        return t and (self.plt.get(t) or self.plt.get(t + 4))

    @functools.lru_cache(None)
    def destino(self, ret):
        """a qué función llama la instrucción anterior a ret; None si es por puntero"""
        va = ret & ~1
        o = self.off(va - 4)
        if o is None: return None
        if ret & 1:
            h, l = struct.unpack_from("<HH", self.b, o)
            if h >> 11 != 0x1E or l >> 14 != 3: return None
            s, j1, j2 = h >> 10 & 1, l >> 13 & 1, l >> 11 & 1
            d = (s << 24 | (1 ^ j1 ^ s) << 23 | (1 ^ j2 ^ s) << 22 | (h & 1023) << 12 | (l & 2047) << 1)
            d -= s << 25
            return (va + d) if l >> 12 & 1 else ((va + d) & ~3)
        else:
            w, = struct.unpack_from("<I", self.b, o)
            if w >> 25 & 7 != 5: return None
            return va + 4 + ((((w & 0xFFFFFF) ^ 0x800000) - 0x800000) << 2) + (w >> 28 == 15 and w >> 24 & 1) * 2


def nombres():
    """dirección -> método de C#, si está la APK"""
    import simbolos
    apk = LIB.parent / "base.apk"
    if not apk.exists(): return lambda f: ""
    with open(os.devnull, "w") as nada, contextlib.redirect_stderr(nada): t = simbolos.cargar(apk)
    d = [x[0] for x in t]
    def de(f):
        if not f.startswith("I+") or int(f[2:], 16) < d[0]: return ""
        i = bisect.bisect_right(d, int(f[2:], 16)) - 1
        return " " + t[i][1] + (f"+{int(f[2:], 16) - d[i]:x}" if int(f[2:], 16) != d[i] else "")
    return de


def imm_t(h, h2):
    i = (h >> 10 & 1) << 11 | (h2 >> 12 & 7) << 8 | h2 & 255
    if i >> 10 == 0: return [i & 255, (i & 255) * 0x10001, (i & 255) * 0x1000100, (i & 255) * 0x1010101][i >> 8 & 3]
    r, v = i >> 7, 0x80 | i & 127
    return (v >> r | v << (32 - r)) & 0xFFFFFFFF


def leer(f):
    b, o, r = open(f, "rb").read(), 0, []
    while o + 24 <= len(b):
        mag, hilo, est, enf, n, cuadro, us, etapa, tope = struct.unpack_from("<I4B4I", b, o)
        if mag != 0x31504D53: break
        o += 24
        r.append((hilo, est, enf, cuadro, us, etapa, tope, [struct.unpack_from("<HI", b, o + 6 * i) for i in range(n)]))
        o = (o + 6 * n + 3) & ~3
    return r


def main():
    libs, nom = [Lib("libunity.so"), Lib("libil2cpp.so")], nombres()
    prof = int(sys.argv[2]) if len(sys.argv) > 2 else 12
    M = leer(sys.argv[1])
    print(f"{len(M)} muestras, cuadros {M[0][3]} a {M[-1][3]}")

    def cadena(m, D):
        """funciones desde afuera hacia adentro, y la importada que llama la última"""
        # mejor[d]: (puntos, d anterior, función, dirección) de la mejor cadena que llega a d
        mejor = {D: (0, None, None, None)}
        for d, v in m[7]:
            if m[6] and d > m[6]: break
            L = libs[v >> 31]
            f = L.funcion(v & 0x7FFFFFFF)
            if not f: continue
            base = d - f[1]
            # entre Unity y C# está invoke_na (source/na_prof.c), del loader: 16 palabras que no se ven
            if f[0] == 0x9e7908 and base not in mejor and (mejor.get(base - 16, (0, 0, None))[2] or (0,))[0] == 0x3d9880: base -= 16
            # una función que recibe una estructura entre registros y pila reserva hasta 4 palabras antes de guardar lr
            if base not in mejor and v >> 31: base = next((x for x in range(base - 1, base - 5, -1) if (mejor.get(x, (0,))[-1] or 0) >> 31), base)
            if base not in mejor: continue
            p, _, _, w = mejor[base]
            t = w is not None and libs[w >> 31].destino(w & 0x7FFFFFFF)
            # la llamada anterior apunta a esta función, es por puntero, o va a otra (puede saltar a esta)
            p += 1 if not t else 3 if w >> 31 == v >> 31 and abs(t - f[0]) < 24 else 0.2
            if d not in mejor or p > mejor[d][0]: mejor[d] = (p, base, f, v)
        r, d = [], max(mejor, key=lambda d: mejor[d][0])
        ult = mejor[d][3]
        while mejor[d][1] is not None:
            _, ant, f, v = mejor[d]
            r.append(("I+" if v >> 31 else "U+") + format(f[0], "x"))
            d = ant
        return r[::-1], ult and libs[ult >> 31].importada(ult & 0x7FFFFFFF)

    for hilo, nombre in enumerate(("PRINCIPAL", "DIBUJO")):
        T = [m for m in M if m[0] == hilo]
        if not T: continue
        muestra = T[::max(1, len(T) // 60)]
        D = max(range(-4, 260), key=lambda D: sum(min(len(cadena(m, D)[0]), 12) for m in muestra))
        print(f"\n===== HILO {nombre}: {len(T)} muestras (base {D})")
        for (e, w), n in collections.Counter((ESTADO.get(m[1], m[1]), m[2]) for m in T).most_common():
            print(f"  {100 * n / len(T):5.1f}% {e}{' en un futex' if w else ''}")
        for etapa, n in collections.Counter(m[5] for m in T).most_common(4):
            G = [m for m in T if m[5] == etapa]
            print(f"\n  --- etapa U+{etapa:x}: {100 * n / len(T):.0f}% del hilo; " + ", ".join(
                f"{ESTADO.get(k, k)} {100 * v / n:.0f}%" for k, v in collections.Counter(m[1] for m in G).most_common()))
            arbol, puntas, dentro = collections.Counter(), collections.Counter(), collections.Counter()
            for m in G:
                c, imp = cadena(m, D)
                if imp: c.append("-> " + imp)
                for i in range(1, min(len(c), prof) + 1): arbol[tuple(c[:i])] += 1
                puntas[" < ".join(c[-1:-4:-1])] += 1
                dentro.update(set(c))
            def ver(p):
                for k, v in sorted(((k, v) for k, v in arbol.items() if len(k) == len(p) + 1 and k[:len(p)] == p), key=lambda x: -x[1]):
                    if v / n < 0.03: break
                    print(f"  {100 * v / n:5.1f}% {'  ' * len(p)}{k[-1]}{nom(k[-1])}")
                    ver(k)
            ver(())
            print("    puntas:")
            for k, v in puntas.most_common(12): print(f"    {100 * v / n:5.1f}% {' < '.join(x + nom(x) for x in k.split(' < '))}")
            if any(nom(k) for k in dentro):
                print("    métodos de C# (con lo que llaman):")
                for k, v in [x for x in dentro.most_common() if nom(x[0])][:25]: print(f"    {100 * v / n:5.1f}%{nom(k)}")


if __name__ == "__main__": main()
