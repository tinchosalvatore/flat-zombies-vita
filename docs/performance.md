**English** · [Español](es/rendimiento.md)

# Performance

The first version dropped to 6-13 fps with several zombies on screen. The last one measured on a real PS Vita, over 28 minutes of
play without errors, did this:

| Scene | fps |
|---|---|
| ~145 draws per frame | 50-59 |
| 230-330 draws per frame | 22-36 |

The test console had its CPU overclocked for some of the tests, and which ones was not written down, so take these numbers as a
rough guide. Version 1.0 came later: it runs stably on the console, but its frame rate has not been measured there.

## What slowed it down

- **The GPU**, busy 95 to 100% of the time. The scene is drawn at 720x408 and the interface at full resolution; if the GPU goes
  over 92%, the scene drops to 640 or 560 and goes back up later.
- **Sprites**. Each has its own texture, so Unity doesn't batch them: 100 to 300 draws per frame. Work that was identical from one
  to the next is no longer repeated.
- **Physics**, which ran more steps when frames were slow and made them slower still.
- **Synchronization between threads and with the GPU**, which waited longer than needed.

The reasons behind each solution are in [How it works](how-it-works.md#decisions).

## Micro-stutter

| Cause | How long it took | What was done |
|---|---|---|
| The loader's own reports | 20-45 ms every 300 frames | Only made with `medir.txt` |
| Garbage collector | 85-115 ms every 10-50 s | About 75% less garbage when reloading; it collects at the start of a level, when paused or with no zombies alive |
| Shots | Up to 228 ms | Native lookup of damaged sprites (`na_lookup.c`) and a limit of 9 ms per frame for holes and blood. Damage is unchanged |
| New zombies | 30-60 ms each | Up to 32 copies made while loading (`na_spawn.c`) |
| Saving after taking a hit | 50-100 ms | Saves when no zombies are alive, or after 30 s. Dying, finishing and quitting save right away |

## Memory

- Unity asks for a contiguous 10.4 MB block when changing rooms. There was free memory, but it was fragmented, and the game closed.
  There is now a 22 MB reserve with a fixed place for that block (`reimpl/mem.c`).
- Every preference read or saved left Java objects behind, about 1 MB per match. References are now counted
  (`jni_objects.c`). If a new method receives strings and doesn't keep them, add it to `forgets` in `dispatch()`.

## What is left

- In heavy fights, more than half of the main thread goes into drawing. The game alternates shaders between pieces and the
  order can't be changed.
- Audio dropouts when the frame rate falls, not investigated.
- Some zombies fly off a little, perhaps because of the 40 ms physics step.

## How to measure

1. Create an empty `ux0:data/flatzombies/medir.txt` and play.
2. Copy `log.txt` and `muestras.bin` to the PC before opening the game again.
3. `./venv/bin/python tools/tabla.py log.txt` and `./venv/bin/python tools/perfil.py muestras.bin 24`.

To avoid wrong conclusions:

- Always compare versions at the same number of draws per frame.
- The game's fps counter reads low: 48 means 60. The real values are in the `[PERF]` lines.
- In a sample, `us` is how long the **previous** frame took.
- `perfil.py` may point to an old address on the stack: look at the deeper ones too.
- Vita3K doesn't translate code again once it has run: patches to `libunity` go in at startup.
