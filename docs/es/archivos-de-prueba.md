[English](../test-files.md) · **Español**

# Archivos de prueba

Para jugar no hace falta nada de esto. Son interruptores para medir, comparar y buscar errores: se crea
el archivo en `ux0:data/flatzombies/` y el loader lo lee al arrancar. Van vacíos, salvo aclaración, y para volver a
lo normal alcanza con borrarlos.

Para informar un error alcanza con `medir.txt`: se crea, se repite el problema y se manda `log.txt`.

Combinaciones de botones mientras se juega:

| Combinación | Efecto |
|---|---|
| L + R + Arriba | Cambia la resolución de la escena. |
| L + R + Select, 3 segundos | Cierra el juego a propósito y deja un volcado (`.psp2dmp`) con el estado de cada hilo. |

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
