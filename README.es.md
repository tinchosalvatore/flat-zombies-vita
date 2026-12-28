<p align="right"><a href="README.md">English</a> · <b>Español</b></p>

<p align="center">
  <img src="docs/img/portada.jpg" alt="Flat Zombies: Cleanup &amp; Defense" width="720">
</p>

<h1 align="center">Flat Zombies para PS Vita</h1>

<p align="center">
  Port no oficial de <b>Flat Zombies: Cleanup &amp; Defense</b> 2.0.8, el juego de Android de
  <a href="https://pavoldev.github.io/games">PaVolDev</a>, con botones, sticks y trofeos.
</p>

<p align="center">
  <a href="../../releases/latest"><b>Descargar</b></a> ·
  <a href="#instalación">Instalación</a> ·
  <a href="#controles">Controles</a> ·
  <a href="#si-algo-no-anda">Si algo no anda</a> ·
  <a href="#apoyar-el-port">Apoyar</a>
</p>

| | |
|---|---|
| ![Menú principal](docs/img/menu.jpg) | ![Pelea en el puente](docs/img/puente.jpg) |
| ![Pelea en el parque](docs/img/parque.jpg) | ![Oficina a oscuras](docs/img/oficina.jpg) |

## Qué trae

- Los modos del juego, jugables sin tocar la pantalla.
- Menús que se recorren con la cruceta. El táctil sigue funcionando igual que en el celular.
- 49 trofeos hechos para este port, con platino (opcionales).
- Resolución que se ajusta sola para mantener la fluidez.

No hay conexión a internet: los mods y todo lo que el juego baja de su servidor no están disponibles.

## Qué necesitás

- Una PS Vita con custom firmware. Si todavía no lo tiene, seguí [vita.hacks.guide](https://vita.hacks.guide/).
- [VitaShell](https://github.com/TheOfficialFloW/VitaShell/releases/latest), para instalar y copiar archivos.
- Unos 500 MB libres en `ux0:`.
- **La APK del juego, versión 2.0.8**: [descarga gratuita desde el Drive oficial de PaVolDev](https://drive.google.com/file/d/1uW-xzeQYZHtKzUOyAK27md3SIQiBrYqx/view).
  Tiene que ser esa: con otra versión no funciona.

## Instalación

### 1. Prepará la consola (una sola vez)

Si ya jugaste otros ports de Android, es probable que tengas las dos cosas.

**kubridge**
1. Bajá `kubridge.skprx` de [su página](https://github.com/bythos14/kubridge/releases/latest) y copialo a `ur0:tai/`.
2. Abrí `ur0:tai/config.txt` y agregá la segunda línea debajo de `*KERNEL`:

   ```
   *KERNEL
   ur0:tai/kubridge.skprx
   ```
3. Reiniciá la consola.

**libshacccg.suprx**
1. Instalá y abrí [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases/latest). Lo deja en su lugar solo.

### 2. Instalá el port

1. Bajá `flatzombies.vpk` y `shaders.zip` de [Releases](../../releases/latest).
2. Copiá el VPK a la consola e instalalo con VitaShell.
3. Descomprimí `shaders.zip` en `ux0:`, respetando sus carpetas. Es opcional, pero evita que el juego se congele
   unos segundos la primera vez que aparece cada efecto.

### 3. Copiá los archivos del juego

Una APK es un ZIP: en la PC, hacé una copia, cambiale la extensión a `.zip` y abrila. En la carpeta
`lib/armeabi-v7a/` están los tres archivos `.so` que hacen falta.

Dejá todo así en la consola:

```
ux0:data/flatzombies/
├── base.apk          ← la APK entera, con este nombre
└── lib/
    ├── libil2cpp.so
    ├── libunity.so
    └── libxlua.so
```

### 4. A jugar

Abrí la burbuja. **El primer arranque tarda más**, porque el juego extrae sus datos.

<details>
<summary><b>Opcional: activar los trofeos</b></summary>

1. Bajá `NoTrpDrm.suprx` de [su página](https://github.com/Rinnegatamante/NoTrpDrm/releases/latest) y copialo a `ur0:tai/`.
2. En `ur0:tai/config.txt`, agregá la segunda línea debajo de `*main`:

   ```
   *main
   ur0:tai/NoTrpDrm.suprx
   ```
3. Reiniciá la consola.

Sin el plugin se juega igual, y lo que ganes se entrega cuando lo instales.

> [!WARNING]
> **No los sincronices con PSN.** Son trofeos locales que Sony no conoce. No está comprobado qué pasa al intentarlo, y
> podría terminar en una sanción a la cuenta. Conviene apagar la sincronización automática de trofeos.

</details>

## Controles

| Botón | En la partida | En los menús |
|---|---|---|
| **Stick derecho** | Apuntar | Cursor libre |
| **R** | Disparar | |
| **Cruceta** o **stick izquierdo** | Caminar | Moverse entre opciones |
| **✕** | Usar (puertas) | Elegir |
| **◯** | Patada (también **L**) | Volver |
| **□** | Recargar | |
| **△** | Cambiar de arma | |
| **Start** | Pausa | Volver |
| **Select** | Mostrar u ocultar los botones táctiles | Volver |

**L + R + Arriba** cambia la resolución a mano.

## Estado

Se juega bien, con algún microcorte. En una PS Vita real anda a unos 50-60 fps en
las peleas normales y baja a 22-36 cuando la pantalla se llena de zombis. La versión 1.0 está
probada en una consola real y anda estable. La música del menú está silenciada.

## Si algo no anda

| Qué pasa | Qué hacer |
|---|---|
| `kubridge.skprx is not installed` | Revisá la línea en `config.txt`, debajo de `*KERNEL`, y reiniciá. |
| `libshacccg.suprx is not installed` | Abrí ShaRKBR33D otra vez y dejá que termine. |
| `Missing game file` | Falta el archivo que dice el mensaje. Compará tus carpetas con las del paso 3. |
| `Wrong game version?` | La APK no es la 2.0.8. |
| Se congela al aparecer algo nuevo | Falta copiar `shaders.zip` (paso 2). |
| No aparecen los trofeos | Revisá NoTrpDrm en `config.txt`, debajo de `*main`. |

¿Sigue sin andar? Abrí un [issue](../../issues) contando qué hacías y adjuntá `ux0:data/flatzombies/log.txt`. Copialo antes
de volver a abrir el juego, porque se pisa en cada arranque.

**¿Dónde está mi partida?** En `ux0:data/flatzombies/prefs.txt`; el avance de los trofeos, en `trofeos.txt`. Guardá una copia de los
dos antes de borrar la carpeta.

## Para curiosos

- [Cómo funciona](docs/es/como-funciona.md): cómo corre un juego de Android en la Vita y por qué se hizo así.
- [Compilar](docs/es/compilar.md): armar el VPK desde el código.
- [Rendimiento](docs/es/rendimiento.md): qué lo frenaba y qué se hizo.
- [Archivos de prueba](docs/es/archivos-de-prueba.md): interruptores para medir y buscar errores.

## Apoyar el port

<p align="center">
  <a href="https://paypal.me/tinchosalvatore"><img src="docs/img/apoyar.png" alt="Apoyá el port" width="720"></a>
</p>

<p align="center">
  <a href="https://paypal.me/tinchosalvatore"><img src="docs/img/paypal.png" alt="PayPal" height="44"></a>
  &nbsp;
  <a href="https://github.com/sponsors/tinchosalvatore"><img src="docs/img/sponsors.png" alt="GitHub Sponsors" height="44"></a>
</p>

El port es gratis y siempre lo va a ser. Si lo disfrutás, podés apoyar el trabajo que hay detrás con PayPal, o con GitHub Sponsors si
tenés cuenta de GitHub.

El juego en sí es obra de PaVolDev: podés apoyarlo en [su página de donaciones](https://pavoldev.github.io/donations).

## Créditos

- **[PaVolDev](https://pavoldev.github.io/games)**, creador de Flat Zombies. Si te gusta el juego,
  [apoyalo](https://pavoldev.github.io/donations).
- **tinchosalvatore**, port a PS Vita.
- **[RONIN0095](https://github.com/RONIN0095/Ninja-Arashi-PS-Vita)**, por el port de Ninja Arashi, que es la base de este.
- **Volodymyr Atamanenko** ([soloader-boilerplate](https://github.com/v-atamanenko/soloader-boilerplate), FalsoJNI),
  **Rinnegatamante** ([vitaGL](https://github.com/Rinnegatamante/vitaGL), so_util, ShaRKBR33D, NoTrpDrm),
  **Andy Nguyen** (so_util, kubridge) y **bythos14** (kubridge).

El código del port tiene [licencia MIT](LICENSE); las bibliotecas de `lib/` conservan las suyas. Flat Zombies, su arte y
sus archivos son de PaVolDev y no están cubiertos por esa licencia. PlayStation y PS Vita son marcas de Sony, que no tiene
relación con este proyecto.
