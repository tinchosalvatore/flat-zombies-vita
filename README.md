# Flat Zombies para PS Vita (loader)

Loader para correr en PS Vita la versión Android de *Flat Zombies: Cleanup & Defense* 2.0.8
(Unity 6000.2.7f2, IL2CPP). Uso personal. **Este repositorio y el VPK no traen el juego**: los
datos salen de tu propia APK.

## Estado

En Vita3K se juega con táctil y con botones: Office, Corridors, Hospital, Rooms, Defense y
City Park. En una PS Vita real la primera versión arrancó, con sonido, y se terminó un nivel, pero
caía a 6-13 fps con varios zombies. El dibujo en otro hilo y las esperas por cuadro de la GPU, hechos
después para eso, solo se probaron en Vita3K. Para abrirlo en la PC: `tools/jugar.sh`.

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

`tools/para_consola.sh` arma `datos/consola/data/`, que se copia sobre `ux0:data/`: datos del juego,
shaders ya compilados y el VPK para instalar. El registro queda en
`ux0:data/flatzombies/log.txt`.

## Archivos de prueba

Archivos (vacíos, salvo aclaración) que se crean en `ux0:data/flatzombies/`:

| Archivo | Efecto |
|---|---|
| `sin_shaders.txt` | Arranca sin `libshacccg.suprx`. No dibuja nada. |
| `sin_gc.txt` | Apaga el recolector de basura y saltea los sprites de daño. |
| `gc_estres.txt` | Fuerza una recolección completa cada 5 cuadros. |
| `color32.txt` | Deja las texturas en 32 bits (se queda sin memoria al empezar una partida). |
| `sin_hilo_render.txt` | Unity dibuja desde el hilo principal, como en la primera versión (para comparar). |
| `capturas.txt` | Guarda una captura TGA cada 150 cuadros. En Vita3K requiere `disable-surface-sync: false`. |
| `toques.txt` | No va vacío: toques automáticos, una línea `<cuadro> <x> <y> <duración>` por toque. |
| `botones.txt` | No va vacío: botones automáticos, `<cuadro> <botones en hexa> <stick derecho Y> <duración>`. |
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
- **Mismo VPK para Vita3K y consola** (`ku_compat.c`): usa las funciones de kubridge y, si faltan,
  las equivalentes que sí tiene el emulador.
- **Direcciones fijas para las tres librerías** (`na_modules.c`): el loader comprueba que no se pisen.

`tools/simbolos.py` traduce las direcciones `I+...` del registro a nombres de métodos C#.

## Créditos

Basado en el port de Ninja Arashi para PS Vita (documentación original en `docs/ninja-arashi/`), que
a su vez usa soloader-boilerplate de Volodymyr Atamanenko, so_util, FalsoJNI, vitaGL y kubridge.
Licencia MIT, ver `LICENSE`.
