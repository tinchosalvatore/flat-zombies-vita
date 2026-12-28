[English](../how-it-works.md) · **Español**

# Cómo funciona

El juego no se reescribió ni se recompiló: corren las librerías originales de Android (`libunity.so`, `libil2cpp.so` y
`libxlua.so`, ARM de 32 bits, el mismo tipo de procesador que la Vita). El loader las carga en memoria y les responde
como si fuera un teléfono: Android, Java, OpenGL ES 3.0, sonido, hilos y archivos.

Es la técnica *so-loader*, la misma de otros ports de Android a Vita. Este parte del de
[Ninja Arashi](https://github.com/RONIN0095/Ninja-Arashi-PS-Vita), que usa casi la misma versión de Unity. Su
documentación (en alemán) quedó en [`ninja-arashi/`](../ninja-arashi/) y explica la base: importaciones, shaders y arranque.

## Por qué solo la 2.0.8

El loader engancha funciones del juego por su dirección exacta, y las direcciones cambian en cada
versión. La 2.0.8 (build 599) usa Unity 6000.2.7f2, un parche después de la de Ninja Arashi; la 2.0.9 ya pasó a
Unity 6000.3. Otra versión pide volver a buscar todas las direcciones.

## Qué hay en cada archivo

| Archivo | Qué hace |
|---|---|
| `main.c`, `utils/init.c` | Arranque y bucle principal |
| `na_modules.c`, `patch.c` | Carga de las tres librerías y parches sobre ellas |
| `dynlib.c`, `na_dynlib.c`, `reimpl/` | Las funciones del sistema que piden las librerías |
| `na_java.c`, `jni_objects.c` | La parte de Java: preferencias, idioma, recursos |
| `na_unity.c`, `na_android.c`, `na_egl.c` | Lo que Unity espera de una app de Android |
| `na_gles3.c`, `na_shaders.c` | OpenGL ES 3.0 sobre vitaGL y traducción de shaders |
| `na_apk.c` | Lectura y extracción de `base.apk` |
| `na_game.c`, `na_menu.c`, `na_input.c` | Controles, menús con flechas y pantalla táctil |
| `na_gcpark.c`, `na_suspend.c` | Recolector de basura |
| `na_sync.c`, `na_threads.c` | Hilos y sincronización |
| `na_tune.c`, `na_spawn.c`, `na_lookup.c` | Optimizaciones propias de este juego |
| `na_trophy.c`, `trofeos.def` | Trofeos |
| `na_prof.c`, `na_sample.c`, `na_count.c`, `na_alloc.c` | Medición, apagada salvo con [`medir.txt`](archivos-de-prueba.md) |
| `ku_compat.c` | Reemplazos de kubridge para Vita3K |

Los cambios a vitaGL están como parches en `extras/patches/` y CMake los aplica solo.

## Decisiones

- **Render en un solo hilo** (`gfx-disable-mt-rendering=1`): vitaGL no admite dos hilos dibujando.
- **Recolector de basura con pausa cooperativa** (`na_gcpark.c`): IL2CPP pausa hilos con señales y la
  Vita no tiene. Apagarlo no alcanza, porque al armar los sprites de daño el juego genera unos 50 MB
  de basura por segundo. Las funciones del kernel para pausar hilos no andan en Vita3K. Por eso cada
  hilo se da por pausado mientras espera en una llamada bloqueante. Usa direcciones fijas de la 2.0.8.
- **Texturas en 16 bits** (`na_gles3.c`): el juego trae más de 100 MB de sprites sin comprimir y
  llenaban la memoria. Los de colores planos se guardan en RGBA4444/RGB565 (la mitad), los que tienen
  mucho detalle igual pero con tramado, y los degradados suaves, como la luz, quedan en 32 bits. DXT5
  ocuparía un cuarto, pero casi todos tienen tamaños que no son potencia de dos.
- **Shaders ya compilados** (`tools/juntar_shaders.py`): compilarlos en plena partida la congelaba
  hasta 3 segundos. Se juntan los que compiló Vita3K y se copian a la consola. No van en el VPK.
- **Controles** (`na_game.c`): el juego es solo táctil. El loader busca al jugador por nombre con la API
  de IL2CPP y usa sus propios métodos y botones. Si algo no aparece, queda el táctil.
- **Reflejos del cielo salteados** (`na_gles3.c`): Unity los dibuja en texturas cúbicas al cargar Defense
  y Hospital, vitaGL no lo admite y se colgaba. En un juego 2D no se ven.
- **Dibujo en otro hilo**: Unity arma el cuadro en un núcleo y otro hilo hace las llamadas gráficas.
  Pide 32 MB fijos para pasar las órdenes; se parchea a 4 MB (`patch.c`) porque Office se quedaba sin memoria.
- **Esperas a la GPU por cuadro**: se espera solo el cuadro pedido, con el contador de escenas de vitaGL.
  Antes se esperaba todo el trabajo enviado (`sceGxmFinish`), 34 ms por cuadro en la consola.
- **Menús con las flechas** (`na_menu.c`): se elige entre los controles activos de Unity por su lugar en la
  pantalla y se los toca como con un dedo. No se usa la navegación propia de Unity: depende de cómo
  se armó cada menú y no desplaza las listas.
- **Variables por hilo en un arreglo** (`na_sync.c`): Unity las lee unas 30 veces por objeto dibujado
  (3700 por cuadro en una pelea) y las del SDK recorren una lista enlazada en cada lectura.
- **Futex con una cola por dirección** (`na_sync.c`): cada hilo duerme en su propio semáforo y se despierta
  solo al que corresponde. Antes había un mutex para todos, se despertaba de más, y los hilos ociosos
  gastaban un 5% de un núcleo cada uno.
- **Muestreador de pila** (`na_sample.c`, `tools/perfil.py`): la Vita no deja leer los registros de otro hilo,
  pero sí su pila. Cada 3 ms de un cuadro lento se anotan las direcciones de retorno en
  `muestras.bin`, y la herramienta rearma las llamadas en la PC.
- **Paso de física según la velocidad** (`na_tune.c`): el juego pide un paso cada 20 ms de su tiempo, que
  corre 1,25 veces más rápido. Con cuadros de 80 ms son cinco pasos, que los alargan más. Cuando va lento
  el paso sube a 30 o 40 ms. Se descartó frenar el tiempo, porque se vería en cámara lenta.
- **Colisionadores al día una vez por paso** (`na_tune.c`): el juego usa *Auto Sync Transforms*, que los
  actualiza en cada rayo. Unity lo trae apagado desde 2018.
- **Una sola tabla de propiedades para los sprites** (`na_tune.c`): Unity arma y destruye la misma tabla
  constante por cada sprite, y acá hay de 100 a 300 dibujos por cuadro porque cada uno trae su textura. Se
  descartó sacar la copia a pantalla completa de `BrightnessCamera`: multiplica los colores por 1,57.
- **Escena chica, interfaz entera** (`na_gles3.c`): la GPU era el límite. El juego dibuja la escena en una textura, la copia
  con la interfaz a otra y esa a la pantalla. La primera pasa a 720x408 y la segunda se saltea. Achicar la pantalla
  misma, que fue lo primero, rompía los menús y con los mismos dibujos daba los mismos fps: las dos texturas seguían enteras.
- **El material no se repite** (`na_tune.c`): Unity lo aplicaba en cada sprite, porque cada uno tiene su textura. Cerca de
  la mitad de las veces era el mismo que el anterior. Solo se saltea si los dos definen las mismas propiedades.
- **Error #142** (`patch.c`): el juego le da 10 s a la primera escena y la Vita tarda más. El límite pasa a 600 s; otros
  errores de carga se siguen mostrando.
- **Mismo VPK para Vita3K y consola** (`ku_compat.c`): usa las funciones de kubridge y, si faltan,
  las equivalentes que sí tiene el emulador.
- **Direcciones fijas para las tres librerías** (`na_modules.c`): el loader comprueba que no se pisen.

## Trofeos por dentro

El juego no trae trofeos: los 49 son del port y la lista está en `source/trofeos.def`. Las muertes totales, la plata y los
niveles salen de la partida guardada, así que lo jugado antes cuenta. Las muertes por tipo de arma y las compras se cuentan
aparte, en `ux0:data/flatzombies/trofeos.txt`. Si falta NoTrpDrm, lo ganado se entrega cuando esté.
