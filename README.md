<p align="right"><b>English</b> · <a href="README.es.md">Español</a></p>

<p align="center">
  <img src="docs/img/portada.jpg" alt="Flat Zombies: Cleanup &amp; Defense" width="720">
</p>

<h1 align="center">Flat Zombies for PS Vita</h1>

<p align="center">
  Unofficial port of <b>Flat Zombies: Cleanup &amp; Defense</b> 2.0.8, the Android game by
  <a href="https://pavoldev.github.io/games">PaVolDev</a>, with buttons, sticks and trophies.
</p>

<p align="center">
  <a href="../../releases/latest"><b>Download</b></a> ·
  <a href="#installation">Installation</a> ·
  <a href="#controls">Controls</a> ·
  <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="#support-the-port">Support</a>
</p>

| | |
|---|---|
| ![Main menu](docs/img/menu.jpg) | ![Fight on the bridge](docs/img/puente.jpg) |
| ![Fight in the park](docs/img/parque.jpg) | ![Dark office](docs/img/oficina.jpg) |

## Features

- The game's modes, playable without touching the screen.
- Menus you can navigate with the D-pad. Touch still works just like on a phone.
- 49 trophies made for this port, platinum included (optional).
- Resolution that adjusts itself to keep the game smooth.

There is no internet connection: mods and anything else the game downloads from its server are not available.

## What you need

- A PS Vita with custom firmware. If yours doesn't have it yet, follow [vita.hacks.guide](https://vita.hacks.guide/).
- [VitaShell](https://github.com/TheOfficialFloW/VitaShell/releases/latest), to install and copy files.
- About 500 MB free on `ux0:`.
- **The game's APK, version 2.0.8**: [free download from PaVolDev's official Drive](https://drive.google.com/file/d/1uW-xzeQYZHtKzUOyAK27md3SIQiBrYqx/view).
  It has to be this one: other versions don't work.

## Installation

### 1. Prepare the console (only once)

If you have played other Android ports, you probably have both of these already.

**kubridge**
1. Download `kubridge.skprx` from [its page](https://github.com/bythos14/kubridge/releases/latest) and copy it to `ur0:tai/`.
2. Open `ur0:tai/config.txt` and add the second line below `*KERNEL`:

   ```
   *KERNEL
   ur0:tai/kubridge.skprx
   ```
3. Restart the console.

**libshacccg.suprx**
1. Install and open [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases/latest). It puts the file in place for you.

### 2. Install the port

1. Download `flatzombies.vpk` and `shaders.zip` from [Releases](../../releases/latest).
2. Copy the VPK to the console and install it with VitaShell.
3. Extract `shaders.zip` to `ux0:`, keeping its folders. This is optional, but it stops the game from freezing for a few
   seconds the first time each effect appears.

### 3. Copy the game files

An APK is a ZIP: on your PC, make a copy, change its extension to `.zip` and open it. The three `.so` files you need are in
the `lib/armeabi-v7a/` folder.

This is how it should look on the console:

```
ux0:data/flatzombies/
├── base.apk          ← the whole APK, with this name
└── lib/
    ├── libil2cpp.so
    ├── libunity.so
    └── libxlua.so
```

### 4. Play

Open the bubble. **The first start takes longer**, because the game extracts its data.

<details>
<summary><b>Optional: enable trophies</b></summary>

1. Download `NoTrpDrm.suprx` from [its page](https://github.com/Rinnegatamante/NoTrpDrm/releases/latest) and copy it to `ur0:tai/`.
2. In `ur0:tai/config.txt`, add the second line below `*main`:

   ```
   *main
   ur0:tai/NoTrpDrm.suprx
   ```
3. Restart the console.

The game plays the same without the plugin, and whatever you earn is awarded once you install it.

> [!WARNING]
> **Don't sync them with PSN.** These are local trophies that Sony knows nothing about. Nobody has checked what happens if you
> try, and it could get your account sanctioned. It's best to turn off automatic trophy syncing.

</details>

## Controls

| Button | In game | In menus |
|---|---|---|
| **Right stick** | Aim | Free cursor |
| **R** | Shoot | |
| **D-pad** or **left stick** | Walk | Move between options |
| **✕** | Use (doors) | Select |
| **◯** | Kick (also **L**) | Back |
| **□** | Reload | |
| **△** | Switch weapon | |
| **Start** | Pause | Back |
| **Select** | Show or hide the touch buttons | Back |

**L + R + Up** changes the resolution by hand.

## Status

The game plays well, with the odd micro-stutter. On a real PS Vita it runs at about 50-60 fps in normal fights and
drops to 22-36 when the screen fills up with zombies. Version 1.0 has been tested on a real console and is stable.
The menu music is muted.

## Troubleshooting

| What happens | What to do |
|---|---|
| `kubridge.skprx is not installed` | Check the line in `config.txt`, below `*KERNEL`, and restart. |
| `libshacccg.suprx is not installed` | Open ShaRKBR33D again and let it finish. |
| `Missing game file` | The file named in the message is missing. Compare your folders with step 3. |
| `Wrong game version?` | The APK is not 2.0.8. |
| It freezes when something new appears | `shaders.zip` has not been copied (step 2). |
| Trophies don't show up | Check NoTrpDrm in `config.txt`, below `*main`. |

Still not working? Open an [issue](../../issues) saying what you were doing and attach `ux0:data/flatzombies/log.txt`. Copy it before
opening the game again, because every start overwrites it.

**Where is my save?** In `ux0:data/flatzombies/prefs.txt`; trophy progress is in `trofeos.txt`. Back up both before deleting the
folder.

## For the curious

- [How it works](docs/how-it-works.md): how an Android game runs on the Vita, and why it was done this way.
- [Building](docs/building.md): making the VPK from source.
- [Performance](docs/performance.md): what slowed it down and what was done about it.
- [Test files](docs/test-files.md): switches for measuring and finding bugs.

## Support the port

<p align="center">
  <a href="https://paypal.me/tinchosalvatore"><img src="docs/img/support.png" alt="Support the port" width="720"></a>
</p>

<p align="center">
  <a href="https://paypal.me/tinchosalvatore"><img src="docs/img/paypal.png" alt="PayPal" height="44"></a>
  &nbsp;
  <a href="https://github.com/sponsors/tinchosalvatore"><img src="docs/img/sponsors.png" alt="GitHub Sponsors" height="44"></a>
</p>

The port is free and always will be. If you enjoy it, you can support the work behind it with PayPal, or with GitHub Sponsors if
you have a GitHub account.

The game itself is PaVolDev's work: you can support them on [their donations page](https://pavoldev.github.io/donations).

## Credits

- **[PaVolDev](https://pavoldev.github.io/games)**, creator of Flat Zombies. If you like the game,
  [support them](https://pavoldev.github.io/donations).
- **tinchosalvatore**, PS Vita port.
- **[RONIN0095](https://github.com/RONIN0095/Ninja-Arashi-PS-Vita)**, for the Ninja Arashi port this one is based on.
- **Volodymyr Atamanenko** ([soloader-boilerplate](https://github.com/v-atamanenko/soloader-boilerplate), FalsoJNI),
  **Rinnegatamante** ([vitaGL](https://github.com/Rinnegatamante/vitaGL), so_util, ShaRKBR33D, NoTrpDrm),
  **Andy Nguyen** (so_util, kubridge) and **bythos14** (kubridge).

The port's code is under the [MIT license](LICENSE); the libraries in `lib/` keep their own. Flat Zombies, its art and its files
belong to PaVolDev and are not covered by that license. PlayStation and PS Vita are trademarks of Sony, which is not
affiliated with this project.
