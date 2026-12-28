[English](../performance.md) · **Español**

# Rendimiento

La primera versión caía a 6-13 fps con varios zombis. La última medida en una PS Vita real, en 28 minutos de juego sin errores,
anduvo así:

| Escena | fps |
|---|---|
| ~145 dibujos por cuadro | 50-59 |
| 230-330 dibujos por cuadro | 22-36 |

La consola de prueba tuvo overclock de CPU en parte de las pruebas, y no quedó anotado en cuáles: son números orientativos. La
versión 1.0, posterior, anda estable en la consola, pero ahí no se midieron sus fps.

## Qué lo frenaba

- **La GPU**, ocupada entre el 95 y el 100% del tiempo. La escena se dibuja a 720x408 y la interfaz a resolución completa; si
  la GPU pasa del 92%, la escena baja a 640 o 560 y después vuelve a subir.
- **Los sprites**. Cada uno tiene su textura, así que Unity no los agrupa: son de 100 a 300 dibujos por cuadro. Se evitó repetir
  el trabajo que era igual entre uno y otro.
- **La física**, que con cuadros lentos daba más pasos y los hacía más lentos todavía.
- **La sincronización entre hilos y con la GPU**, que esperaba de más.

El porqué de cada solución está en [Cómo funciona](como-funciona.md#decisiones).

## Microcortes

| Causa | Cuánto duraba | Qué se hizo |
|---|---|---|
| Informes del propio loader | 20-45 ms cada 300 cuadros | Solo se hacen con `medir.txt` |
| Recolector de basura | 85-115 ms cada 10-50 s | Cerca de 75% menos basura al recargar; se recolecta al empezar el nivel, en pausa o sin zombis vivos |
| Disparos | Hasta 228 ms | Búsqueda nativa de sprites dañados (`na_lookup.c`) y tope de 9 ms por cuadro para agujeros y sangre. El daño no cambia |
| Zombis nuevos | 30-60 ms cada uno | Hasta 32 copias hechas durante la carga (`na_spawn.c`) |
| Guardar al recibir un golpe | 50-100 ms | Se guarda sin zombis vivos o a los 30 s. Morir, terminar y salir guardan al instante |

## Memoria

- Unity pide un bloque seguido de 10,4 MB al cambiar de habitación. Había memoria libre, pero partida, y el juego se cerraba. Ahora
  hay una reserva de 22 MB con un lugar fijo para él (`reimpl/mem.c`).
- Cada preferencia leída o guardada dejaba objetos de Java sin liberar, cerca de 1 MB por partida. Ahora se cuentan las
  referencias (`jni_objects.c`). Si un método nuevo recibe cadenas y no las guarda, hay que sumarlo a `forgets` en `dispatch()`.

## Lo que queda

- Más de la mitad del hilo principal, en las peleas fuertes, se va en dibujar. El juego alterna shaders entre piezas y el
  orden no se puede cambiar.
- Cortes de audio cuando caen los fps, sin investigar.
- Algún zombi sale un poco volando, quizá por el paso de física de 40 ms.

## Cómo medir

1. Crear `ux0:data/flatzombies/medir.txt` vacío y jugar.
2. Copiar `log.txt` y `muestras.bin` a la PC antes de volver a abrir el juego.
3. `./venv/bin/python tools/tabla.py log.txt` y `./venv/bin/python tools/perfil.py muestras.bin 24`.

Para no sacar conclusiones equivocadas:

- Comparar versiones siempre con la misma cantidad de dibujos por cuadro.
- El contador de fps del juego marca de menos: 48 son 60. Los reales están en las líneas `[PERF]`.
- En una muestra, `us` es lo que duró el cuadro **anterior**.
- `perfil.py` puede señalar una dirección vieja de la pila: mirar también las más profundas.
- Vita3K no vuelve a traducir código ya ejecutado: los parches a `libunity` van en el arranque.
