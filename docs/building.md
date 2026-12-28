**English** · [Español](es/compilar.md)

# Building

You don't need this to play: the compiled VPK is in Releases. This is for anyone who wants to work on the code. Tested on
Linux.

## Setting up

1. **The softfp variant of VitaSDK** ([vitasdk-softfp](https://github.com/vitasdk-softfp)), in `~/vitasdk`. The regular VitaSDK
   won't do: the Android libraries pass floating-point numbers differently. The build used was `master-linux-v2.22`.
2. **Its packages**, with `install-all.sh` from [vdpm](https://github.com/vitasdk-softfp/vdpm).
3. **Newer headers**: copy `include/psp2*` from [vita-headers](https://github.com/vitasdk/vita-headers) over
   `~/vitasdk/arm-vita-eabi/include/`. vitaGL uses definitions the SDK doesn't ship yet.
4. **The repository, with submodules**, and Python 3.11 or newer:

```sh
git clone --recursive <repository url> flat-zombies-vita
cd flat-zombies-vita
python3 -m venv venv
./venv/bin/pip install -r requirements.txt    # includes cmake
export VITASDK=$HOME/vitasdk PATH=$HOME/vitasdk/bin:$PWD/venv/bin:$PATH
```

## Building

```sh
cmake -S . -B build -G 'Unix Makefiles' -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8          # makes build/flatzombies.vpk
```

This VPK has plain backgrounds and no trophies. The art for the covers and icons is taken from the APK, before running `cmake`:

```sh
./venv/bin/python tools/portadas.py apks/fz_2.0.8_dev.apk datos/portadas   # covers
./venv/bin/python tools/trofeos.py apks/fz_2.0.8_dev.apk datos/trofeos     # trophies
```

`apks/` and `datos/` (data) are kept out of git: the APK and everything taken from it go there.

## Preparing the data on a PC

The loader extracts the data by itself on the first start. You can also copy it already extracted:

```sh
./venv/bin/python tools/preparar_datos.py apks/fz_2.0.8_dev.apk datos/
```

It checks that the APK is the right one (SHA256 `98d5846b457642b2db09cbf93e175c3e8c31baea2ffbd0be0920f827e13dfae7`) and leaves in
`datos/flatzombies/` what goes in `ux0:data/flatzombies/`.

`tools/para_consola.sh` puts that, the VPK and the shaders together in `datos/consola/data/`, ready to copy over `ux0:data/`.
It needs `datos/shader_cache/FLZV00001.pack`.

## Precompiled shaders

While playing, each new shader is compiled and saved in `ux0:data/shader_cache/FLZV00001.pack`. `tools/juntar_shaders.py` merges
the ones from several consoles or emulators:

```sh
./venv/bin/python tools/juntar_shaders.py output.pack one.pack another.pack
```

The file is only valid if `ux0:data/flatzombies/shader_cache_version.txt` holds the version `source/main.c` expects
(`translator-2`); otherwise the loader deletes it. That is why `shaders.zip` carries both.

## Testing on Vita3K

`tools/jugar.sh` opens the latest build and `tools/probar.sh` runs automatic fights. Both expect:

- The emulator at `~/Applications/Vita3K-x86_64.AppImage`.
- Its configuration in `datos/vita3k/cfg/Vita3K/`, with the console folder (`pref-path`) in `datos/vita3k/pref/`.
- Inside it: the firmware, `ur0/data/libshacccg.suprx`, the installed VPK and the game data.

Vita3K is good for finding bugs, not for measuring speed.

## Other tools

| Tool | Purpose |
|---|---|
| `check_imports.py` | Checks that every function the libraries ask for has an answer |
| `shader_test.c` | Tests the shader translator on a PC |
| `simbolos.py` | Turns the log's `I+...` addresses into C# method names |
| `tabla.py`, `perfil.py` | Summaries of a log and of the stack samples |
