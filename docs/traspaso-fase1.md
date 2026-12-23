# Flat Zombies → PS Vita: traspaso de la Fase 1 (22/12/2026)

## Objetivo y reglas del usuario
- Uso personal: no publicar la APK ni sus assets. No subirlos a ningún repo ni meterlos en el VPK.
- El usuario quiere aprender: en cada decisión técnica importante, explicar en pocas líneas qué se eligió, qué se descartó y por qué.
- Hito 1 de la Fase 2: que el juego arranque y muestre algo en pantalla, con logs. Primero en Vita3K, después en consola real. Un commit por hito.
- Python: siempre `./venv/bin/python`. Dependencias: primero a `requirements.txt`, después `vpip` (función de zsh del usuario).

## Versión elegida: 2.0.8 (build 599)
- `apks/fz_2.0.8_dev.apk`, del Drive oficial del desarrollador (enlace en https://pavoldev.github.io/games.html).
- SHA256 `98d5846b457642b2db09cbf93e175c3e8c31baea2ffbd0be0920f827e13dfae7`
- Certificado SHA-256 `4606422f98a29b78f1821784d5bae96a10f16e2934b16c1aa84cac6dfcd65fca`
- Paquete `com.mokvold.flatzombies_defense_free`. Unity **6000.2.7f2**, IL2CPP, metadata v31, sin cifrar en el header.
- `armeabi-v7a` y `arm64-v8a`. Pide OpenGL ES 3.0. Datos completos dentro de la APK, sin OBB.
- Descartadas: 2.0.9 (Unity 6000.3.10f1, metadata v39; en Aptoide falta `data.unity3d`) y 1.0.0. No se analizaron 2.1.x ni 1.5.8 a 2.0.0.

## Ruta: so-loader a partir de Ninja Arashi
`../refs/Ninja-Arashi-PS-Vita` (MIT, commit e0c7c50, con submódulos). Usa Unity 6000.2.6f2, un parche antes que el nuestro.
Su README dice que es jugable en consola real; `docs/NOTES.md` quedó viejo y dice lo contrario. No lo probamos nosotros.

Comparación medida contra nuestra APK:
- `libunity.so`: 348 imports, todos presentes también en la suya. Mismos 283 nombres `gl*`/`egl*`.
- `libil2cpp.so`: 288 imports. El único sin entrada en su tabla es `coshf`.
- `libxlua.so` (Lua 5.3.5): **Ninja Arashi no la tiene**. 124 imports; faltan `__get_h_errno`, `hstrerror`, `isdigit`. Es un tercer módulo a cargar.
- Las demás `.so` son de anuncios, Sentry y similares: la idea es no cargarlas.

Descartado: reconstruir en Unity 2018.2. Requiere el módulo PS Vita (solo con licencia de Sony) y AssetRipper no recupera los cuerpos de los métodos C# desde IL2CPP.

## Diferencias con Ninja Arashi que hay que atender
1. **Hardcodeado para su juego:** nombre de paquete, rutas `ux0:data/ninjaarashi`, title ID, `na_hud.c`, `na_input.c`, índice DXT (`extras/dxt_index.txt`, `na_dxtpatch.c`), LiveArea y direcciones de carga de los módulos.
2. **`boot.config`:** el nuestro trae `gfx-threading-mode=4`; el suyo, `gfx-disable-mt-rendering=1`. `na_java.c:618` ya intercepta ese archivo. Hipótesis sin probar: forzar ahí el render en un hilo.
3. **Datos:** los nuestros están en un único `data.unity3d` comprimido (55,7 MB) más Addressables en `assets/aa/` (41 MB). Los suyos son archivos `level*`/`sharedassets*` sueltos. Revisar su extracción y caché de assets.
4. **Texturas:** 1005 en `data.unity3d` (147 MB) y 371 en el bundle de armas (62 MB). Casi todas RGBA32/RGB24 sin comprimir y de tamaño no potencia de 2; solo 9 son ETC2. Su conversión ETC2→DXT5 no las cubre. Todo en DXT5 serían unos 60 MB (estimado).
5. **Shaders:** plataformas 9 (GLES3) y 18 (Vulkan). Propios del juego: `Custom/HoleInBodyMobileLow`, `HoleInBodyMobile`, `BrightnessShader`, `HoleInSpriteMobile`, `HoleInSpriteMini`. Todos contienen texto `std140`: falta confirmar si es solo una rama del preprocesador o si usan uniform blocks de verdad.
6. **Entrada:** los metadatos mencionan `GetAxis` y `GetButton`; no se investigó el sistema de controles.

## Riesgos
- **GC apagado** (`GC_DONT_GC=1`): el heap solo crece. Con partidas largas puede quedarse sin memoria. `../refs/bladeslinger-vita-port/src/reimpl/mono_gc_vita.c` tiene un GC cooperativo para mirar (es Mono, no IL2CPP).
- Memoria: ~60 MB solo de `libunity` + `libil2cpp`; hace falta `ATTRIBUTE2=12`.
- CPU: ragdolls con Box2D (465 Rigidbody2D, 418 HingeJoint2D en los assets).
- Estimación a ojo: 75% arranca, 50% jugable, 30% fluido y estable.

## Entorno
- VitaSDK softfp en `~/vitasdk` (autobuild master-linux-v2.22, el mismo que usa el CI de Ninja Arashi) con paquetes de vdpm y headers de `vitasdk/vita-headers`.
  `export VITASDK=$HOME/vitasdk PATH=$HOME/vitasdk/bin:$PWD/venv/bin:$PATH` (no se tocó `.zshrc`).
- `cmake` y `ninja` están en `./venv/bin`. No hay `g++` de host ni `patch` (el build usa `git apply`).
- Vita3K v0.2.1: `~/Applications/Vita3K-x86_64.AppImage`. Falta configurarlo: firmware y `libshacccg.suprx` los tiene que poner el usuario.
- `apksigner` y `aapt`: `~/Android/Sdk/build-tools/36.0.0/`.
- Referencias en `../refs/`: Ninja Arashi, bladeslinger, soloader-boilerplate.
- Skill `vita-port` en `.claude/skills/`: SKILL.md, so-loader.md y los scripts, leídos; el resto de las referencias, solo escaneado en busca de comandos peligrosos y texto oculto. Desaconseja Unity IL2CPP; estos ports lo contradicen.
- `tools/analisis/`: `assets.py` (texturas, audio, shaders), `sh.py` (palabras clave GLSL) y sus salidas.

## Pendiente del usuario
- ¿La Vita tiene HENkaku/Ensō y qué firmware? kubridge con `kuKernelMemProtect` pide 3.60 o 3.65, según el README de bladeslinger.
- Firmware y `libshacccg.suprx` para Vita3K y consola.

## Verificación del entorno
El loader de Ninja Arashi (e0c7c50) compila sin modificar con este entorno (`cmake -G 'Unix Makefiles' -DCMAKE_BUILD_TYPE=Release`) y su VPK pasa `check_vpk.py` con 0 errores. No se ejecutó en Vita3K ni en consola.
