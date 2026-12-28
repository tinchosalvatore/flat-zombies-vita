# Flat Zombies para PS Vita (loader)

Loader para correr en PS Vita la versión Android de *Flat Zombies: Cleanup & Defense* 2.0.8
(Unity 6000.2.7f2, IL2CPP). Uso personal. **Este repositorio y el VPK no traen el juego**: los
datos salen de tu propia APK.

Juego original de PaVolDev; port a PS Vita de tinchosalvatore.

## Estado

En Vita3K se juega con táctil y con botones: Office, Corridors, Hospital, Rooms, Defense y
City Park. En una PS Vita real la primera versión arrancó, con sonido, y se terminó un nivel, pero
caía a 6-13 fps
con varios zombies. La tercera (`na_sync.c`, `na_tune.c`) dibuja el doble por el mismo costo: 335 dibujos con
36 ms de CPU del hilo principal, contra 168 antes (sin física en ambos). Va a 14-23 fps en las peleas más cargadas. La cuarta
(propiedades de los sprites, seno y coseno rápidos) mostró que la GPU estaba ocupada el 95-100% del tiempo: 28 fps con
194 dibujos, 20-24 con 220-255. La quinta (escena a 720x408, una pasada menos, materiales repetidos, sin error #142)
solo se probó en Vita3K. Para abrirlo
en la PC: `tools/jugar.sh`; peleas automáticas: `tools/probar.sh`.

## Controles

| Botón | En la partida | En los menús |
|---|---|---|
| Stick derecho | Apuntar | Cursor libre, para lo que no se alcance con las flechas |
| R | Disparar | |
| Cruceta o stick izquierdo | Caminar | Ir de un control a otro (marco amarillo) |
| L o Círculo | Patada | Círculo: volver |
| Cuadrado | Recargar | |
| Triángulo | Cambiar de arma | |
| Cruz | Usar (puertas) | Apretar el elegido |
| Start | Pausa | Volver |
| Select | Mostrar u ocultar los botones de la pantalla (queda guardado) | Volver |

La pantalla táctil funciona siempre, igual que en el celular. El botón de usar no se oculta, porque avisa
que hay una puerta cerca. La música del menú está silenciada.

## Qué hace falta

- VitaSDK en `~/vitasdk` y los submódulos (`git submodule update --init`).
- La APK 2.0.8 (build 599, armeabi-v7a). `preparar_datos.py` comprueba su SHA256.
- `libshacccg.suprx` en `ur0:data/`, en la consola y en Vita3K.
- En la consola: `kubridge.skprx` cargado desde `tai/config.txt`.

## Compilar

```sh
export VITASDK=$HOME/vitasdk PATH=$HOME/vitasdk/bin:$PWD/venv/bin:$PATH
cmake -S . -B build -G 'Unix Makefiles' -DCMAKE_BUILD_TYPE=Release
cmake --build build -j12          # build/flatzombies.vpk
./venv/bin/python tools/preparar_datos.py apks/fz_2.0.8_dev.apk datos/
```

Las portadas de la burbuja y la LiveArea salen del arte de tu APK, y se arman antes de correr `cmake`:

```sh
./venv/bin/python tools/portadas.py apks/fz_2.0.8_dev.apk datos/portadas
```

Sin ese paso el VPK lleva fondos lisos. Con él lleva imágenes del juego: es para uso propio.

Lo mismo con los trofeos, que también usan ese arte para sus íconos:

```sh
./venv/bin/python tools/trofeos.py apks/fz_2.0.8_dev.apk datos/trofeos
```

`tools/para_consola.sh` arma `datos/consola/data/`, que se copia sobre `ux0:data/`: datos del juego,
shaders ya compilados y el VPK para instalar. El registro queda en
`ux0:data/flatzombies/log.txt`.

## Trofeos

El juego no trae trofeos: los 49 son del port y la lista está en `source/trofeos.def`. En la consola hace falta el
plugin [NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm) en la sección `*main` de `config.txt`; sin él se juega
igual y lo ganado se entrega cuando esté. Las muertes totales, la plata y los niveles salen de la partida guardada, así que
lo jugado antes cuenta. Las muertes por tipo de arma y las compras se cuentan desde que se instala esta versión, en
`ux0:data/flatzombies/trofeos.txt`. Con `sin_trofeos.txt` no se usa nada de esto.

## Archivos de prueba

Archivos (vacíos, salvo aclaración) que se crean en `ux0:data/flatzombies/`:

| Archivo | Efecto |
|---|---|
| `medir.txt` | **Enciende la medición**: informes cada 300 cuadros, tirones, muestras de pila y cronómetros. Sin él no hay nada de eso (cada informe frenaba el juego unos 30 ms). Casi todo lo que sigue y dice "registro" o "cuenta" lo necesita. |
| `sin_shaders.txt` | Arranca sin `libshacccg.suprx`. No dibuja nada. |
| `sin_gc.txt` | Apaga el recolector de basura y saltea los sprites de daño. |
| `gc_estres.txt` | Fuerza una recolección completa cada 5 cuadros. |
| `color32.txt` | Deja las texturas en 32 bits (se queda sin memoria al empezar una partida). |
| `sin_hilo_render.txt` | Unity dibuja desde el hilo principal, como en la primera versión (para comparar). |
| `capturas.txt` | Guarda una captura TGA cada 150 cuadros. En Vita3K requiere `disable-surface-sync: false`. |
| `toques.txt` | No va vacío: toques automáticos, una línea `<cuadro> <x> <y> <duración>` por toque. |
| `botones.txt` | No va vacío: botones automáticos, `<cuadro> <botones en hexa> <stick derecho Y> <duración>`. |
| `contar.txt` | Cuenta por cuadro las llamadas del juego a las funciones importadas, por hilo (`[COUNT]`). |
| `muestras.txt` | El muestreador de pila anota todos los cuadros, no solo los de más de 35 ms. |
| `medir_gl.txt` | Mide las llamadas gráficas en 1 de cada 4 informes (`[GLCALL]`). Frena esos tramos. |
| `sin_paso_fisica.txt` | La física vuelve a pasos fijos de 20 ms. |
| `paso_fisica.txt` | No va vacío: paso de física fijo, en ms (por ejemplo `40`). |
| `sin_sync_fisica.txt` | Vuelve a actualizar los colisionadores en cada consulta. |
| `sin_eventos.txt` | Vuelve a copiar los eventos de las animaciones en cada cuadro. |
| `sin_prioridad.txt` | Los hilos principal y de dibujo quedan con la prioridad de los demás. |
| `sin_sprites.txt` | Vuelve a armar la tabla de propiedades de cada sprite en cada cuadro. |
| `sin_pase.txt` | Vuelve a aplicar el material en cada sprite, aunque sea el mismo que el anterior. |
| `sin_valores.txt` | Vuelve a aplicar el material entero en cada pieza de zombi, aunque solo cambien sus valores. |
| `alternar_valores.txt` | Apaga lo anterior en una de cada dos capturas, para compararlas con el juego en pausa. |
| `medir_materiales.txt` | Cuenta por qué se aplica cada material y en qué difieren sus copias (`[MAT]`). |
| `sin_parametros.txt` | Vuelve a armar la lista de parámetros del animador en cada consulta (tirón por cada zombi muerto). |
| `sin_tope_golpes.txt` | Sin el tope de 9 ms por cuadro para los agujeros y la sangre de un disparo. |
| `sin_copias.txt` | Los zombis se vuelven a crear en plena pelea y no durante la carga (`[SPAWN]`). |
| `sin_gotas.txt` | Las gotas de sangre se crean como en el juego original, varias por cuadro. |
| `sin_monton.txt` | El montón de C# vuelve a empezar vacío (unas 400 recolecciones antes del menú). |
| `sin_locales.txt` | Las cadenas y arreglos de Java no se liberan nunca (~1 MB por partida). |
| `monton.txt` | Prueba: cada informe de memoria deja `monton_<n>.txt` con los bloques de cada tamaño. |
| `copias.txt` | Prueba: cuántas copias de zombis tener listas, de 1 a 32. |
| `sin_auto_resolucion.txt` | La resolución no baja ni sube sola según la carga de la GPU. |
| `gpu_forzada.txt` | Prueba de lo anterior: finge la GPU al límite hasta el cuadro 1500 y libre después. |
| `sin_busqueda.txt` | Las búsquedas en la lista de sprites dañados las hace el juego (tirón por disparo). |
| `sin_filtro_eventos.txt` | Los eventos de recarga del arma se recorren como en el juego (mucha basura para el recolector). |
| `sin_guardado.txt` | La partida se guarda en el momento de cada golpe recibido, como en el juego. |
| `sin_gc_calma.txt` | No recolecta basura al empezar el nivel, en pausa ni cuando no queda ningún zombi vivo. |
| `gc_calma_ya.txt` | Prueba de lo anterior: lo hace con casi nada de basura y cada 2 s, y guarda a los 2 s de un golpe. |
| `comparar.txt` | Prueba: compara cada búsqueda de sprites con la del juego (`[LOOKUP] … differ`). |
| `asignaciones.txt` | Prueba: cuánta memoria pide cada método de C# (`[ALLOC]`). Va con `medir.txt`. |
| `inmortal.txt` | Para pruebas con guion: el jugador no recibe daño. |
| `limpiar.txt` | Prueba: todos los zombis de la escena mueren una vez por segundo, para llegar al final de los niveles. |
| `sin_trofeos.txt` | Sin trofeos ni sus contadores. |
| `sin_reserva.txt` | Sin la reserva de memoria de 22 MB y con el buffer de vértices de 32 MB de vitaGL. |
| `resolucion.txt` | No va vacío: `960`, `720` (lo normal) o `640`, ancho fijo de la escena (también se cambia jugando, con L + R + Arriba). Apaga el ajuste automático (720, 640 o 560). |
| `sin_directo.txt` | Vuelve a usar la segunda textura y la copia final a la pantalla. |
| `traza.txt` | No va vacío: número de cuadro del que se registran todos los dibujos. |
| `clases.txt` | No va vacío: clases del juego, una por línea; sus campos y métodos van al registro. |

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

`tools/simbolos.py` traduce las direcciones `I+...` del registro a nombres de métodos C#.

## Créditos

Basado en el port de Ninja Arashi para PS Vita (documentación original en `docs/ninja-arashi/`), que
a su vez usa soloader-boilerplate de Volodymyr Atamanenko, so_util, FalsoJNI, vitaGL y kubridge.
Licencia MIT, ver `LICENSE`.
