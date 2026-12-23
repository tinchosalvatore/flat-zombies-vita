# Traspaso: optimización en la consola

Estado al 23/12/2026. Lo general (archivos de prueba, decisiones) está en el README.

## Dónde quedó

- La **quinta versión** está en la tarjeta (`ux0:flatzombies.vpk`, md5 `f1fb4fef…`) y falta probarla en la consola.
  Es la de este commit. Solo se probó en Vita3K.
- `datos/registros/` (fuera de git): `vita1..4.txt` son los registros de cada versión, `vitaN_muestras.bin` las
  muestras de pila y `vitaN.vpk` los paquetes. Lo próximo es `vita5`.
- Objetivo del usuario: 30 fps reales y estables en las peleas; el rendimiento importa más que la imagen.

## Al conectar la consola

1. Es un disco USB (`lsblk`, modelo "PS Vita"; suele ser `/dev/sda`). Datos en `data/flatzombies/`.
2. Copiar `log.txt`, `muestras.bin`, `prefs.txt` y `data/shader_cache/FLZV00001.pack` a `datos/registros/vita5*`,
   comparar con `cmp`, `udisksctl unmount` y **avisar que ya se puede desconectar**. El registro se pisa en cada arranque.
3. `./venv/bin/python tools/tabla.py datos/registros/vita5.txt` y lo mismo con `vita4.txt`.
4. `./venv/bin/python tools/perfil.py datos/registros/vita5_muestras.bin 24`

## Qué preguntarle al registro

| Pregunta | Dónde | Antes (v4) |
|---|---|---|
| ¿Sigue mandando la GPU? | `gpu%`, `fence` | 95-100% en peleas, a 960 y a 720 |
| ¿Rinde la escena chica? | fps con los **mismos dibujos** | 194 dibujos: 28 fps; 220-255: 20-24; ~310: 17 |
| ¿Se dibuja una pasada menos? | `scenes per 100 frames` | esperado: 200 en partida, 100 en menús |
| ¿Se saltean materiales? | `materials per 100 frames` | cuenta nueva; en Vita3K, 4500-5000 |
| ¿Cuánta CPU queda? | `main`, `render` | 32-37 ms y 24-27 ms con 220-255 dibujos |

Si la GPU deja de ser el límite, el siguiente es el hilo principal: con más de 220 dibujos no baja de 33 ms.

## Trampas

- Comparar versiones **siempre a igual cantidad de dibujos**. Los 30 fps que se le atribuyeron a la resolución venían
  de escenas con menos cosas.
- El usuario le hizo **overclock a la CPU** en "la última prueba de ayer"; no se sabe en cuáles registros ni a cuántos MHz.
- El contador de fps del juego marca 1/1,25 de lo real: 48 son 60. `[PERF]` da los reales.
- Vita3K sirve para ver errores y proporciones de CPU, no velocidad.
- `perfil.py` se corta en las llamadas `blx` de ARM a Thumb: la punta que muestra puede ser una dirección vieja de la
  pila y no la función que gasta. Mirar también las direcciones más profundas de la muestra.
- Vita3K no vuelve a traducir código ya ejecutado: los parches a libunity van en el arranque (`so_patch`).
- `probar.sh` corre dos emuladores como máximo. Con seis se acabó la memoria de la PC.
- `ccmb` baja a 20 fps a propósito: el guion elige "Max FPS: 20".

## Pendiente

1. **Rifles**: muchas piezas chicas, un dibujo cada una. Los sprites no se agrupan porque cada uno tiene su textura.
   La mitad que sí cambia de material sigue pagando la aplicación completa (`U+34aa68`, `U+36f034`).
2. **Cortes de audio** al caer los fps: sin investigar. Sospecha, sin comprobar: las pausas del recolector
   (100-140 ms en la consola, columna `gc`).
3. `U+7350e8` → `U+74c1f0`, cerca del 14% de lo que corre al armar el dibujo.
4. Zombis que a veces salen un poco volando: quizá el paso de física de 40 ms. El usuario dijo que en general está bien.

## Reglas

- Uso personal: ni la APK ni sus archivos van a un repositorio o al VPK. No hacer push.
- Un commit por hito, con el visto bueno del usuario.
- Juntar muchos cambios por prueba en la consola, cada uno con su archivo `sin_*.txt` y su línea en el registro.
