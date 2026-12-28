#!/bin/bash
# Abre el juego en una copia propia de Vita3K (datos/vita3k), con el último build.
# Uso: tools/jugar.sh        La partida guardada queda en datos/vita3k.
P=$(cd "$(dirname "$0")/.." && pwd); R=$P/datos/vita3k
[ -d "$R/pref" ] || { echo "falta $R (ver docs/es/compilar.md)"; exit 1; }
cp "$P/build/eboot.bin" "$R/pref/ux0/app/FLZV00001/eboot.bin" || exit 1
export XDG_CONFIG_HOME=$R/cfg XDG_DATA_HOME=$R/data XDG_CACHE_HOME=$R/cache
exec "$HOME/Applications/Vita3K-x86_64.AppImage" -c "$R/cfg/Vita3K/" --frontend sdl -r FLZV00001 > "$R/out.txt" 2>&1
