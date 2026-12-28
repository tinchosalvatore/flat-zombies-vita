**English** · [Español](es/como-funciona.md)

# How it works

The game was neither rewritten nor recompiled: the original Android libraries are what runs (`libunity.so`, `libil2cpp.so` and
`libxlua.so`, 32-bit ARM, the same kind of processor as the Vita's). The loader puts them in memory and answers them
as if it were a phone: Android, Java, OpenGL ES 3.0, sound, threads and files.

This is the *so-loader* technique, used by other Android ports to the Vita. This one starts from the port of
[Ninja Arashi](https://github.com/RONIN0095/Ninja-Arashi-PS-Vita), which uses almost the same version of Unity. Its
documentation (in German) is kept in [`ninja-arashi/`](ninja-arashi/) and explains the groundwork: imports, shaders and startup.

## Why only 2.0.8

The loader hooks the game's functions by their exact address, and addresses change in every version. 2.0.8 (build 599)
uses Unity 6000.2.7f2, one patch after Ninja Arashi's; 2.0.9 already moved to Unity 6000.3. Any other version means finding
all the addresses again.

## What is in each file

| File | What it does |
|---|---|
| `main.c`, `utils/init.c` | Startup and main loop |
| `na_modules.c`, `patch.c` | Loading the three libraries, and the patches to them |
| `dynlib.c`, `na_dynlib.c`, `reimpl/` | The system functions the libraries ask for |
| `na_java.c`, `jni_objects.c` | The Java side: preferences, language, resources |
| `na_unity.c`, `na_android.c`, `na_egl.c` | What Unity expects from an Android app |
| `na_gles3.c`, `na_shaders.c` | OpenGL ES 3.0 on top of vitaGL, and shader translation |
| `na_apk.c` | Reading and extracting `base.apk` |
| `na_game.c`, `na_menu.c`, `na_input.c` | Controls, D-pad menus and touch screen |
| `na_gcpark.c`, `na_suspend.c` | Garbage collector |
| `na_sync.c`, `na_threads.c` | Threads and synchronization |
| `na_tune.c`, `na_spawn.c`, `na_lookup.c` | Optimizations specific to this game |
| `na_trophy.c`, `trofeos.def` | Trophies |
| `na_prof.c`, `na_sample.c`, `na_count.c`, `na_alloc.c` | Measuring, off unless [`medir.txt`](test-files.md) exists |
| `ku_compat.c` | Replacements for kubridge on Vita3K |

The changes to vitaGL are patches in `extras/patches/`, which CMake applies by itself.

## Decisions

- **Rendering without Unity's own multithreading** (`gfx-disable-mt-rendering=1`): vitaGL doesn't support two threads drawing.
- **Garbage collector with cooperative pauses** (`na_gcpark.c`): IL2CPP pauses threads with signals, and the Vita has none.
  Turning it off is not enough, because the game makes about 50 MB of garbage per second while building the damage sprites. The
  kernel functions for pausing threads don't work on Vita3K. So each thread counts as paused while it waits in a blocking
  call. It uses fixed addresses from 2.0.8.
- **16-bit textures** (`na_gles3.c`): the game has over 100 MB of uncompressed sprites, which filled up the memory. Flat-colored
  ones are stored as RGBA4444/RGB565 (half the size), very detailed ones too but with dithering, and smooth gradients, such as
  light, stay at 32 bits. DXT5 would take a quarter, but almost none of them have power-of-two sizes.
- **Precompiled shaders** (`tools/juntar_shaders.py`): compiling them mid-game froze it for up to 3 seconds. The ones already
  compiled are merged and copied to the console. They are not in the VPK.
- **Controls** (`na_game.c`): the game is touch only. The loader finds the player by name with the IL2CPP API and uses its own
  methods and buttons. If something isn't found, touch still works.
- **Sky reflections skipped** (`na_gles3.c`): Unity draws them into cube textures when loading Defense and Hospital, which vitaGL
  doesn't support, and it hung. They can't be seen in a 2D game.
- **Drawing on another thread**: Unity prepares the frame on one core and another thread makes the graphics calls. It asks for a
  fixed 32 MB to pass the commands; this is patched to 4 MB (`patch.c`) because Office ran out of memory.
- **Waiting for the GPU per frame**: it waits only for the frame requested, using vitaGL's scene counter. Before, it waited for all
  the work sent (`sceGxmFinish`), 34 ms per frame on the console.
- **D-pad menus** (`na_menu.c`): it picks among Unity's active controls by their place on the screen and taps them as a finger
  would. Unity's own navigation is not used: it depends on how each menu was built and doesn't scroll lists.
- **Thread-local variables in an array** (`na_sync.c`): Unity reads them about 30 times per object drawn (3700 per frame in a
  fight), and the SDK's version walks a linked list on every read.
- **Futex with one queue per address** (`na_sync.c`): each thread sleeps on its own semaphore and only the right one is woken.
  Before, there was one mutex for all, too many wake-ups, and each idle thread used 5% of a core.
- **Stack sampler** (`na_sample.c`, `tools/perfil.py`): the Vita doesn't let you read another thread's registers, but it does let
  you read its stack. Every 3 ms of a slow frame, the return addresses are written to `muestras.bin`, and the tool rebuilds the
  calls on the PC.
- **Physics step that follows the speed** (`na_tune.c`): the game asks for a step every 20 ms of its own time, which runs 1.25
  times faster. With 80 ms frames that is five steps, which make them even longer. When it runs slowly, the step goes up to 30 or
  40 ms. Slowing down time was ruled out, because it would look like slow motion.
- **Colliders updated once per step** (`na_tune.c`): the game uses *Auto Sync Transforms*, which updates them on every raycast.
  Unity has had it off by default since 2018.
- **A single property table for sprites** (`na_tune.c`): Unity builds and destroys the same constant table for every sprite, and
  there are 100 to 300 draws per frame here because each has its own texture. Removing `BrightnessCamera`'s full-screen copy was
  ruled out: it multiplies colors by 1.57.
- **Small scene, full-size interface** (`na_gles3.c`): the GPU was the limit. The game draws the scene into a texture, copies it with
  the interface into another, and that one to the screen. The first becomes 720x408 and the second is skipped. Shrinking the
  screen itself, the first attempt, broke the menus and gave the same fps for the same draws: both textures were still full size.
- **Materials are not applied twice** (`na_tune.c`): Unity applied one for every sprite, because each has its own texture. About half
  the time it was the same as the previous one. It is only skipped if both define the same properties.
- **Error #142** (`patch.c`): the game gives the first scene 10 s and the Vita takes longer. The limit becomes 600 s; other
  loading errors are still shown.
- **One VPK for Vita3K and the console** (`ku_compat.c`): it uses kubridge's functions and, if they are missing, the
  equivalents the emulator does have.
- **Fixed addresses for the three libraries** (`na_modules.c`): the loader checks that they don't overlap.

## Inside the trophies

The game has no trophies of its own: all 49 belong to the port, and the list is in `source/trofeos.def`. Total kills, money and
levels come from the save, so earlier play counts. Kills by weapon type and purchases are counted separately, in
`ux0:data/flatzombies/trofeos.txt`. Without NoTrpDrm, whatever is earned is awarded once it is there.
