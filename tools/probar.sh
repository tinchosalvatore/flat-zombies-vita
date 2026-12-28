#!/bin/bash
# Corre peleas automáticas en Vita3K, sin ventana, con el último build.
# Uso: tools/probar.sh <segundos> <id[:modo]>...   ids: cco cch ccp ccq ccr cck ...
#      (datos/pruebas/botones_<id>.txt y toques/<id>.txt)
# Modos: capturas (por defecto), real (sin capturas), estres (GC forzado), final (como lo juega
#        el usuario: sin medir.txt, con capturas y sin fps en el resumen), y con +archivo
#        se crean esos archivos de prueba vacíos: cco:real+muestras.txt+traza.txt
#
# Una vez dejó la PC sin memoria: seis emuladores a la vez, con las copias en /tmp, que es RAM.
# Por eso: copias en disco (datos/inst), de a DOS, y cada uno con un tope que
# impone el sistema. Si se pasa muere ese emulador, no la sesión.
P=$(cd "$(dirname "$0")/.." && pwd); B=$P/datos/vita3k; I=$P/datos/inst; D=$P/datos/flatzombies
JUNTOS=2; TOPE=2500M; LIBRE_MB=4000
T=$1; shift
[ -d "$B/pref" ] && [ -n "$1" ] || { echo "uso: $0 <segundos> <id[:modo]>..."; exit 1; }
exec 9> "$P/datos/.probar.lock"; flock -n 9 || { echo "ya hay una prueba corriendo"; exit 1; }

correr() {
    local id=${1%%:*} modo=capturas; [[ $1 == *:* ]] && modo=${1#*:}
    local R=$I/$id G=$I/$id/pref/ux0/data/flatzombies x
    [[ $id =~ ^[a-z0-9_]+$ ]] || { echo "id raro: $id"; return 1; }
    rm -rf "${I:?}/${id:?}"; mkdir -p "$R/pref/ux0/data/shader_cache" "$G/files"
    cp -a --reflink=auto "$B/cfg" "$B/data" "$R/"
    for x in "$B"/pref/*; do [ "$(basename "$x")" = ux0 ] || cp -a --reflink=auto "$x" "$R/pref/"; done
    for x in "$B"/pref/ux0/*; do [ "$(basename "$x")" = data ] || cp -a --reflink=auto "$x" "$R/pref/ux0/"; done
    grep -rl "$B" "$R/cfg" | xargs -r sed -i "s#$B#$R#g"
    [[ $modo == capturas* || $modo == final* ]] && sed -i "s/^disable-surface-sync: true/disable-surface-sync: false/" "$R/cfg/Vita3K/config.yml"
    cp "$P/build/eboot.bin" "$R/pref/ux0/app/FLZV00001/eboot.bin"
    if [ -f "$P/datos/trofeos/TROPHY.TRP" ]; then
        mkdir -p "$R/pref/ux0/app/FLZV00001/sce_sys/trophy/FLZV00001_00"
        cp "$P/datos/trofeos/TROPHY.TRP" "$R/pref/ux0/app/FLZV00001/sce_sys/trophy/FLZV00001_00/"
    fi
    for x in lib base.apk assets; do ln -s "$D/$x" "$G/$x"; done
    cp "$D/crc_ok.txt" "$G/"; cp -a "$D/files/il2cpp" "$G/files/"
    cp "$P/datos/shader_cache/FLZV00001.pack" "$R/pref/ux0/data/shader_cache/"
    printf translator-2 > "$G/shader_cache_version.txt" # igual que en source/main.c
    cp "$P/datos/pruebas/botones_$id.txt" "$G/botones.txt" 2>/dev/null
    cp "$P/datos/pruebas/toques/$id.txt" "$G/toques.txt" 2>/dev/null
    [ -d "$P/datos/pruebas/extra_$id" ] && cp "$P/datos/pruebas/extra_$id"/* "$G/"
    [[ $modo == final* ]] || touch "$G/medir.txt"
    case $modo in capturas*|final*) touch "$G/capturas.txt";; estres*) touch "$G/gc_estres.txt";; esac
    [[ $modo == *+* ]] && for x in $(tr + " " <<< "${modo#*+}"); do touch "$G/$x"; done
    systemd-run --user --scope --quiet -p MemoryMax=$TOPE -p MemorySwapMax=0 -p CPUWeight=20 \
        env SDL_VIDEODRIVER=offscreen SDL_VIDEO_DRIVER=offscreen SDL_AUDIODRIVER=dummy SDL_AUDIO_DRIVER=dummy \
        XDG_CONFIG_HOME="$R/cfg" XDG_DATA_HOME="$R/data" XDG_CACHE_HOME="$R/cache" \
        timeout -k 3 "$T" "$HOME/Applications/Vita3K-x86_64.AppImage" -c "$R/cfg/Vita3K/" --frontend sdl -r FLZV00001 \
        > "$R/out.txt" 2>&1 9>&-
    local r=$?
    [ $r = 124 ] || echo "$id: el emulador terminó antes de tiempo (código $r)"
}

for a in "$@"; do
    while [ "$(jobs -rp | wc -l)" -ge $JUNTOS ]; do wait -n; done
    libre=$(awk '/MemAvailable/{print int($2/1024)}' /proc/meminfo)
    [ "$libre" -ge $LIBRE_MB ] || { echo "solo $libre MB libres: no lanzo $a ni lo que sigue"; break; }
    correr "$a" & sleep 3
done
wait
for a in "$@"; do
    L=$I/${a%%:*}/pref/ux0/data/flatzombies/log.txt; [ -f "$L" ] || { echo "== $a: sin registro"; continue; }
    echo "== $a: $(grep -acE 'FATAL|\[error\]|[Uu]ncaught|NullReference|1 s without' "$L") problemas; fps $(grep -a 'PERF\] frame' "$L" | awk '{print $6}' | tr '\n' ' ')$(grep -a 'forced coll' "$L" | tail -1 | cut -c13-110)"
done
