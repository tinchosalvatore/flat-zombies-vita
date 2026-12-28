**English** · [Español](es/archivos-de-prueba.md)

# Test files

You don't need any of this to play. These are switches for measuring, comparing and finding bugs: create the file in
`ux0:data/flatzombies/` and the loader reads it on startup. They are empty unless noted, and deleting them brings everything back
to normal. The names are in Spanish and must be written exactly like this.

To report a bug, `medir.txt` is enough: create it, repeat the problem and send `log.txt`.

Button combinations while playing:

| Combination | Effect |
|---|---|
| L + R + Up | Changes the scene's resolution. |
| L + R + Select, 3 seconds | Closes the game on purpose and leaves a dump (`.psp2dmp`) with the state of every thread. |

| File | Effect |
|---|---|
| `medir.txt` | **Turns measuring on**: reports every 300 frames, hitches, stack samples and timers. Without it there is none of that (each report held the game up for about 30 ms). Almost everything below that mentions the log or counting needs it. |
| `sin_shaders.txt` | Starts without `libshacccg.suprx`. Draws nothing. |
| `sin_gc.txt` | Turns off the garbage collector and skips the damage sprites. |
| `gc_estres.txt` | Forces a full collection every 5 frames. |
| `color32.txt` | Keeps textures at 32 bits (runs out of memory when a match starts). |
| `sin_hilo_render.txt` | Unity draws from the main thread, as in the first version (for comparison). |
| `capturas.txt` | Saves a TGA screenshot every 150 frames. On Vita3K it needs `disable-surface-sync: false`. |
| `toques.txt` | Not empty: automatic touches, one `<frame> <x> <y> <duration>` line each. |
| `botones.txt` | Not empty: automatic buttons, `<frame> <buttons in hex> <right stick Y> <duration>`. |
| `contar.txt` | Counts the game's calls to imported functions per frame, by thread (`[COUNT]`). |
| `muestras.txt` | The stack sampler records every frame, not only those over 35 ms. |
| `medir_gl.txt` | Times the graphics calls in 1 of every 4 reports (`[GLCALL]`). Slows down those stretches. |
| `sin_paso_fisica.txt` | Physics goes back to fixed 20 ms steps. |
| `paso_fisica.txt` | Not empty: fixed physics step, in ms (for example `40`). |
| `sin_sync_fisica.txt` | Goes back to updating the colliders on every query. |
| `sin_eventos.txt` | Goes back to copying the animation events every frame. |
| `sin_prioridad.txt` | The main and drawing threads keep the same priority as the rest. |
| `sin_sprites.txt` | Goes back to building each sprite's property table every frame. |
| `sin_pase.txt` | Goes back to applying the material on every sprite, even if it is the same as the previous one. |
| `sin_valores.txt` | Goes back to applying the whole material on every zombie piece, even if only its values change. |
| `alternar_valores.txt` | Turns the above off in every other screenshot, to compare them with the game paused. |
| `medir_materiales.txt` | Counts why each material is applied and how its copies differ (`[MAT]`). |
| `sin_parametros.txt` | Goes back to building the animator's parameter list on every query (a hitch for each zombie killed). |
| `sin_tope_golpes.txt` | Without the 9 ms per frame limit for a shot's holes and blood. |
| `sin_copias.txt` | Zombies are created mid-fight again, instead of while loading (`[SPAWN]`). |
| `sin_gotas.txt` | Blood drops are created as in the original game, several per frame. |
| `sin_monton.txt` | The C# heap starts out empty again (about 400 collections before the menu). |
| `sin_locales.txt` | Java strings and arrays are never freed (~1 MB per match). |
| `monton.txt` | Test: each memory report leaves `monton_<n>.txt` with the blocks of each size. |
| `copias.txt` | Test: how many zombie copies to keep ready, from 1 to 32. |
| `sin_auto_resolucion.txt` | The resolution doesn't go up or down by itself with the GPU load. |
| `gpu_forzada.txt` | Test of the above: pretends the GPU is at its limit until frame 1500 and free afterwards. |
| `sin_busqueda.txt` | The game does its own lookups in the list of damaged sprites (a hitch per shot). |
| `sin_filtro_eventos.txt` | The weapon's reload events are walked as in the game (a lot of garbage for the collector). |
| `sin_guardado.txt` | The game is saved at the moment of every hit taken, as in the original. |
| `sin_gc_calma.txt` | Doesn't collect garbage at the start of a level, when paused or when no zombies are left alive. |
| `gc_calma_ya.txt` | Test of the above: does it with almost no garbage and every 2 s, and saves 2 s after a hit. |
| `comparar.txt` | Test: compares each sprite lookup with the game's own (`[LOOKUP] … differ`). |
| `asignaciones.txt` | Test: how much memory each C# method asks for (`[ALLOC]`). Goes with `medir.txt`. |
| `inmortal.txt` | For scripted tests: the player takes no damage. |
| `limpiar.txt` | Test: every zombie in the scene dies once per second, to reach the end of levels. |
| `sin_trofeos.txt` | No trophies and no trophy counters. |
| `sin_reserva.txt` | Without the 22 MB memory reserve, and with vitaGL's 32 MB vertex buffer. |
| `resolucion.txt` | Not empty: `960`, `720` (the default) or `640`, fixed width of the scene (it can also be changed while playing, with L + R + Up). Turns off the automatic adjustment (720, 640 or 560). |
| `sin_directo.txt` | Goes back to using the second texture and the final copy to the screen. |
| `traza.txt` | Not empty: number of the frame whose draws are all logged. |
| `clases.txt` | Not empty: game classes, one per line; their fields and methods go to the log. |
