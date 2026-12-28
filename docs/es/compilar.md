[English](../building.md) · **Español**

# Compilar

Para jugar no hace falta: el VPK ya compilado está en Releases. Esto es para quien quiera tocar el código. Está probado en
Linux.

## Preparar el entorno

1. **VitaSDK en su variante softfp** ([vitasdk-softfp](https://github.com/vitasdk-softfp)), en `~/vitasdk`. El VitaSDK común no
   sirve: las librerías de Android pasan los decimales de otra forma. Se usó la compilación `master-linux-v2.22`.
2. **Sus paquetes**, con `install-all.sh` de [vdpm](https://github.com/vitasdk-softfp/vdpm).
3. **Cabeceras nuevas**: copiar `include/psp2*` de [vita-headers](https://github.com/vitasdk/vita-headers) sobre
   `~/vitasdk/arm-vita-eabi/include/`. vitaGL usa definiciones que el SDK todavía no trae.
4. **El repositorio, con submódulos**, y Python 3.11 o más nuevo:

```sh
git clone --recursive <url del repositorio> flat-zombies-vita
cd flat-zombies-vita
python3 -m venv venv
./venv/bin/pip install -r requirements.txt    # incluye cmake
export VITASDK=$HOME/vitasdk PATH=$HOME/vitasdk/bin:$PWD/venv/bin:$PATH
```

## Compilar

```sh
cmake -S . -B build -G 'Unix Makefiles' -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8          # deja build/flatzombies.vpk
```

Así el VPK sale con fondos lisos y sin trofeos. El arte de las portadas y de los íconos se saca de la APK, antes de `cmake`:

```sh
./venv/bin/python tools/portadas.py apks/fz_2.0.8_dev.apk datos/portadas
./venv/bin/python tools/trofeos.py apks/fz_2.0.8_dev.apk datos/trofeos
```

`apks/` y `datos/` están fuera de git: ahí van la APK y todo lo que sale de ella.

## Preparar los datos en la PC

El loader extrae los datos solo en el primer arranque. También se pueden llevar ya extraídos:

```sh
./venv/bin/python tools/preparar_datos.py apks/fz_2.0.8_dev.apk datos/
```

Comprueba que la APK sea la correcta (SHA256 `98d5846b457642b2db09cbf93e175c3e8c31baea2ffbd0be0920f827e13dfae7`) y deja en
`datos/flatzombies/` lo que va en `ux0:data/flatzombies/`.

`tools/para_consola.sh` junta eso, el VPK y los shaders en `datos/consola/data/`, listo para copiar sobre `ux0:data/`.
Necesita `datos/shader_cache/FLZV00001.pack`.

## Shaders ya compilados

Al jugar, cada shader nuevo se compila y se guarda en `ux0:data/shader_cache/FLZV00001.pack`. `tools/juntar_shaders.py` une
los de varias consolas o emuladores:

```sh
./venv/bin/python tools/juntar_shaders.py salida.pack uno.pack otro.pack
```

El archivo solo vale si `ux0:data/flatzombies/shader_cache_version.txt` tiene la versión que espera `source/main.c`
(`translator-2`); si no, el loader lo borra. Por eso `shaders.zip` trae los dos.

## Probar en Vita3K

`tools/jugar.sh` abre el último build y `tools/probar.sh` corre peleas automáticas. Los dos esperan:

- El emulador en `~/Applications/Vita3K-x86_64.AppImage`.
- Su configuración en `datos/vita3k/cfg/Vita3K/`, con la carpeta de la consola (`pref-path`) en `datos/vita3k/pref/`.
- Ahí adentro: el firmware, `ur0/data/libshacccg.suprx`, el VPK instalado y los datos del juego.

Vita3K sirve para encontrar errores, no para medir velocidad.

## Otras herramientas

| Herramienta | Para qué |
|---|---|
| `check_imports.py` | Comprueba que cada función que piden las librerías tenga respuesta |
| `shader_test.c` | Prueba el traductor de shaders en la PC |
| `simbolos.py` | Traduce las direcciones `I+...` del registro a métodos de C# |
| `tabla.py`, `perfil.py` | Resumen de un registro y de las muestras de pila |
