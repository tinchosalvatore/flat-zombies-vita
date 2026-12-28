# Traspaso: optimización en la consola

Estado al 27/12/2026. Lo general (archivos de prueba, decisiones) está en el README.

## Dónde quedó

- **V1** (`datos/registros/v1.vpk`, md5 ecbf898f…): última ronda de optimización. Probada en Vita3K (todos los modos, recolector
  forzado, 14 partidas seguidas: 0 problemas), **sin probar en la consola**: al terminar ya no estaba conectada. En la tarjeta sigue la séptima.
- **V1 final** (`datos/registros/v1b.vpk`, md5 dc065545…): la anterior más portadas, crédito en el menú, trofeos (`na_trophy.c`)
  y lugar para 4096 preferencias. Con 512, lo que el juego guardaba de más se perdía sin aviso: la partida de la consola ya
  estaba en el tope (`vita6` y `vita7_prefs.txt`). También probada solo en Vita3K.
- La séptima se jugó 28 minutos en la consola: sin errores, 50-59 fps con ~145 dibujos (la sexta, 35-40) y 22-36 con 230-330.
  El usuario: "a veces tenés micro cortes, no se notan mucho". Es `datos/registros/vita7.vpk`, por si hay que volver.
- `datos/registros/` (fuera de git): `vita1..7.txt` son los registros, `vitaN_muestras.bin` las muestras y `vitaN.vpk` los paquetes.

## Qué eran los microcortes de la séptima, y qué se hizo en la V1

| Causa | En la consola | Qué se hizo |
|---|---|---|
| Los propios informes del loader | 20-45 ms cada 300 cuadros, y `mallinfo()` cada 10 s con el candado de memoria | Solo con `medir.txt`; tampoco hay cronómetros ni muestras |
| Recolector | 85-115 ms cada 10-50 s | ~75% menos basura al recargar (`AnimatorRangeClip`), y se recolecta al empezar el nivel, en pausa, al morir o sin zombis vivos |
| Disparos (`ShotBullet`) | hasta 228 ms; ~20 de más de 42 ms en 28 minutos | La mitad eran búsquedas en la lista de ~1100 sprites dañados: ahora nativas (`na_lookup.c`) |
| Crear zombis sin copia lista | ~30-60 ms cada uno | Hasta 32 copias en vez de 16, mientras queden 28 MB de heap (antes, 40: tras varios niveles no hacía ninguna) |
| Guardar al recibir un golpe | ~50-100 ms | Se guarda cuando no quedan zombis vivos, o a los 30 s. Morir, terminar y salir guardan al instante |

Descartado: dejar prendidos los colisionadores entre perdigones (~10% de esos tiros, y un miembro cortado podría volver a recibir balas) y
`U+74bc78` (6% del hilo principal, sin una causa única). El recolector incremental de Unity no se puede encender: el juego no lo trae.

Para volver a medir en la consola: crear `ux0:data/flatzombies/medir.txt` (vacío) y jugar. Sin él, el registro solo trae el arranque y avisos.

## Al conectar la consola

1. Es un disco USB (`lsblk`, modelo "PS Vita"; suele ser `/dev/sda`). Datos en `data/flatzombies/`.
2. Copiar `log.txt`, `muestras.bin`, `prefs.txt` y `data/shader_cache/FLZV00001.pack` a `datos/registros/v1*`,
   comparar con `cmp`, `udisksctl unmount` y **avisar que ya se puede desconectar**. El registro se pisa en cada arranque.
3. `./venv/bin/python tools/tabla.py datos/registros/v1.txt` y lo mismo con `vita7.txt`.
4. `./venv/bin/python tools/perfil.py datos/registros/v1_muestras.bin 24`

## Qué mostró la sexta versión en la consola

- Corridors: 28-32 fps con 220-270 dibujos. Rooms: 34-41 fps con ~145 dibujos, y ahí **limita la GPU** (95-99%).
- **Tirones de 100-250 ms en plena pelea, uno cada pocos segundos.** Se ven 11 en las muestras, con tres causas:
  - `ZombieInHome.RagdollDisable` (al apagar el muñeco de un muerto): pide `Animator.parameters` hasta seis veces por
    parámetro, y cada pedido arma la lista entera. En Vita3K, 644 pedidos en un cuadro.
  - `WeaponCartridge.ShotBullet`: cada perdigón y cada cuerpo que cruza suma agujeros (33%) y sangre (26%).
  - `ManagerZombies.CreateEntity`: copiar un zombi nuevo.
- **Error a los 735 s**: Unity pide un bloque seguido de 10,4 MB al cambiar de habitación. Había 30 MB libres, pero partidos.
- En Rooms el control no caminaba ni pateaba hasta tocar la pantalla: el juego llena `Player.moverCache` recién con el
  primer toque, y el loader lo leía vacío.

## Qué cambió en la séptima

- Memoria (`mem.c`): reserva de 22 MB, con un lugar fijo de 11 MB para ese bloque; las puntas que Unity devuelve
  vuelven al heap (unos 6 MB); si el heap no alcanza, se pide al sistema.
- Tirones (`na_tune.c`): la lista de parámetros se arma una vez por cuadro; agujeros y sangre, hasta 9 ms por cuadro
  (el daño no cambia).
- Zombis nuevos (`na_spawn.c`): hasta 16 copias (32 en la V1) por nivel, apagadas, hechas en la carga, más 8 para las zonas de Office
  (`TriggerZombie`). El sorteo del juego se hace al copiar, con las mismas probabilidades
  (si `randomEntity` está apagado es sin reposición: `left_of()` descuenta las copias ya hechas). Se reponen de a una desde
  `Player.Update`. Cada copia suma unos 0,15 MB y ~0,1 ms a cada recolección: con 72, las pausas subían un 32%.
- Sangre (`na_spawn.c`): `BloodBase.GetCopy` creaba gotas teniendo otras apagadas; ahora usa esas, y crea una por cuadro
  como mucho. Lo que prepara `EffectHitMaterial.ListUpdate` en la carga no se toca: necesita una gota por casilla.
- Recolector: el montón de C# empieza en 16 MB (con `GC_FREE_SPACE_DIVISOR=2` llegaba a 24 sin ganar nada). Y una carrera al despertar un hilo
  (`na_gc_signal` leía `parked` dos veces) cerraba el juego al arrancar, "sp not set!".
- Fuga de memoria (`jni_objects.c`): cada preferencia leída o guardada (monedas, muertes) dejaba unas veinte cadenas y
  arreglos de Java y dos objetos, ~1 MB por partida. Ahora se cuentan las referencias locales y globales y se liberan. Si un método
  nuevo recibe cadenas y no las guarda, sumarlo a `forgets` en `dispatch()`; si no, se retienen (`[JO] … kept`).
- Resolución automática (`na_gles3.c`): 720 → 640 → 560 con la GPU al 92% o más, y vuelve a subir si sobra.
- Controles (`na_game.c`, `na_input.c`): se usa `Player.get_mover`; la mira baja casi hasta los pies.

## Qué preguntarle al registro (v7)

| Pregunta | Dónde | Antes (v6) |
|---|---|---|
| ¿Quedan tirones en pelea? | `[HITCH]` de 100-300 ms sin texturas ni lecturas | uno cada ~3 s en corridors |
| ¿Cuánto cuesta un zombi nuevo? | `[SPAWN] made before … used … made in the fight` (este último, los que no tenían copia) | 100-190 ms, por las muestras |
| ¿Cuántos golpes quedan sin agujero ni sangre? | `[TUNE] holes and blood …, left out` | no existía |
| ¿Hay fugas? | `[JO] local strings`: `kept` y `objects` casi quietos | ~1 MB por partida |
| ¿Alcanza la memoria? | `[MEM] place for the big block`, `never touched`, `taken from the system` | 6,7 MB al fallar |
| ¿Sirve bajar la resolución? | `[GL] scene … (by itself)`, `[GPU] busy` | 95-99% en rooms |
| ¿Por qué no andan los controles? | `[GAME] controls:` | no existía |

## Trampas

- Comparar versiones **siempre a igual cantidad de dibujos**. Los 30 fps que se le atribuyeron a la resolución venían
  de escenas con menos cosas.
- El usuario le hizo **overclock a la CPU** en "la última prueba de ayer"; no se sabe en cuáles registros ni a cuántos MHz.
- El contador de fps del juego marca 1/1,25 de lo real: 48 son 60. `[PERF]` da los reales.
- Vita3K sirve para ver errores y proporciones de CPU, no velocidad.
- `perfil.py` se corta en las llamadas `blx` de ARM a Thumb: la punta que muestra puede ser una dirección vieja de la
  pila y no la función que gasta. Mirar también las direcciones más profundas de la muestra.
- `perfil.py` ya atraviesa el código de C# y muestra los nombres (sección `il2cpp`, usa `datos/flatzombies/base.apk`).
- Vita3K no vuelve a traducir código ya ejecutado: los parches a libunity van en el arranque (`so_patch`).
- `probar.sh` corre dos emuladores como máximo. Con seis se acabó la memoria de la PC.
- `ccmb` baja a 20 fps a propósito: el guion elige "Max FPS: 20".

- `us` en una muestra es lo que duró el cuadro **anterior**: para ver un tirón hay que mirar las del cuadro previo.

## Pendiente

1. **Dibujo** (más de la mitad del hilo principal en peleas fuertes). Aplicar el material (`U+773dcc` → `U+34aa68`) son
   unos 4,4 ms por cuadro. Lo que queda cambia de shader de verdad: el juego alterna piezas con agujeros
   (`Custom/HoleInBodyMobile`) con sprites comunes, y el orden no se puede cambiar. Los sprites no se agrupan porque
   cada uno tiene su textura.
   **Disparos**: `Player.LateUpdate` sube de 1,5-1,9 a 4,3 ms. `WeaponCartridge.ShotBullet` prende y apaga los
   colisionadores de todos los zombis en cada disparo (`ZombieInHome.OnSwitchTriggers`, ~1/4 de la etapa) y `OnBulletHit`
   se lleva otro ~29%. Saltear zombis lejos de la línea de tiro ayudaría poco: casi todos están en ella.
2. **Cortes de audio** al caer los fps: sin investigar. Sospecha, sin comprobar: las pausas del recolector
   (100-140 ms en la consola, columna `gc`).
3. `U+7350e8` → `U+74c1f0`, cerca del 14% de lo que corre al armar el dibujo.
4. Zombis que a veces salen un poco volando: quizá el paso de física de 40 ms. El usuario dijo que en general está bien.

## Reglas

- Uso personal: ni la APK ni sus archivos van al repositorio. El VPK local sí lleva portadas e íconos hechos con arte del juego.
  No hacer push: el repositorio lo crea el usuario.
- Un commit por hito, con el visto bueno del usuario.
- Juntar muchos cambios por prueba en la consola, cada uno con su archivo `sin_*.txt` y su línea en el registro.
