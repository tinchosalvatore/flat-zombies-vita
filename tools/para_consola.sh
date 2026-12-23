#!/bin/bash
# Arma datos/consola/ con lo que se copia a ux0: de la Vita: solo los datos del juego,
# los shaders ya compilados y el VPK. Deja afuera registros, cachés y archivos de prueba.
set -e
P=$(cd "$(dirname "$0")/.." && pwd); O=$P/datos/consola/data; D=$P/datos/flatzombies
rm -rf "$P/datos/consola"; mkdir -p "$O/flatzombies/files" "$O/shader_cache"
cp -aL "$D/lib" "$D/assets" "$D/base.apk" "$D/crc_ok.txt" "$O/flatzombies/"
cp -aL "$D/files/il2cpp" "$O/flatzombies/files/"
cp "$P/datos/shader_cache/FLZV00001.pack" "$O/shader_cache/"
printf translator-2 > "$O/flatzombies/shader_cache_version.txt" # igual que en source/main.c
cp "$P/build/flatzombies.vpk" "$O/"
du -sh "$P/datos/consola"; find "$P/datos/consola" -type f | wc -l
