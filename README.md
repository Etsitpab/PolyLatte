# PolyLatte

A PlayStation emulator for the Wii U. Its GPU renderer draws games at up to
4x their native resolution, on the TV and the GamePad at the same time.

PolyLatte is the Wii U port of
[WiiStation](https://github.com/xjsxjs197/WiiSXRX_2022) by xjsxjs197, which
is itself based on WiiSX-RX, PCSX-Reloaded and PCSX-ReARMed.

## Screenshots

Each pair is the same frame, drawn by the original software renderer
(left, PlayStation resolution) and by the Wii U GPU at 4x (right).

### Crash Bandicoot 2

![Crash Bandicoot 2, CPU vs GPU 4x](screenshots/crash2_side.png)
![Crash Bandicoot 2, detail](screenshots/crash2_zoom.png)

![Crash Bandicoot 2, 40 frames, CPU vs GPU 4x](screenshots/crash2_clip.gif)

### Spyro the Dragon

![Spyro the Dragon, CPU vs GPU 4x](screenshots/spyro_side.png)
![Spyro the Dragon, detail](screenshots/spyro_zoom.png)

### Final Fantasy VII

![Final Fantasy VII, CPU vs GPU 4x](screenshots/ff7_side.png)
![Final Fantasy VII, detail](screenshots/ff7_zoom.png)

### Tekken 3

![Tekken 3, CPU vs GPU 4x](screenshots/tekken3_side.png)
![Tekken 3, detail](screenshots/tekken3_zoom.png)

## Features

- **GPU renderer at up to 4x:** games are drawn by the Wii U GPU at up to
  4x their resolution on each axis. Very large screens drop to 2x on that
  axis so the game keeps its speed. The original software renderer is
  one menu switch away.
- **TV and GamePad together:** the game shows on both screens.
- **In-game menu:** press **HOME** or **Select + Start**.
  The game pauses while the menu is open. Four pages:
  - **Game:** resume, save and load states (several slots), swap disc,
    reset, choose another game, exit to the Wii U menu.
  - **Video:** renderer (CPU / GPU), integer scaling, FPS counter,
    frame limit.
  - **Controls:** a button preset per player, *PlayStation style*
    (buttons where a PlayStation pad has them) or *Wii U style*
    (A confirms, B goes back).
  - **System:** BIOS, menu screen, what to show at launch (the game list
    or the last game), version, credits.

  ![The Video page of the menu on the TV (left) and the GamePad (right)](screenshots/menu_tv_gamepad.png)

- **Controllers:** GamePad, Wii U Pro Controller, Wii Remote with a
  Classic Controller; two players.
- **Memory cards** saved on the SD card. A built-in HLE BIOS boots games
  without a BIOS file; a real one is used when present.

## Install

1. Install [Aroma](https://aroma.foryour.cafe) on your Wii U.
2. Download `PolyLatte-<version>.zip` from the Releases page and unzip
   it at the root of the SD card (it holds `wiiu/apps/PolyLatte.wuhb`).
3. Put your games in `sd:/polylatte/games/` (see below).
4. Start **PolyLatte** from the Wii U menu.

## Games

Each game in `sd:/polylatte/games/` is either a single file or a folder:

    sd:/polylatte/games/
        Spyro the Dragon.pbp
        Tekken 3.cue
        Tekken 3.bin
        Final Fantasy VII/
            Final Fantasy VII.m3u
            Final Fantasy VII (Disc 1).cue
            Final Fantasy VII (Disc 1).bin
            Final Fantasy VII (Disc 2).cue
            ...

- **Formats:** `.cue` with its `.bin` tracks, `.bin`, `.iso`, `.img`, `.pbp`,
  `.chd`, and `.m3u` playlists.
- **Folders:** a folder holds one game. PolyLatte boots its `.m3u` first,
  then its `.cue`, then any other image.
- **Multi-disc games:** list the discs in an `.m3u`, one file name per
  line, in disc order. Change disc in game with **Game > Swap disc**.
- **Choosing a game:** PolyLatte starts on the list of your games. To
  start the last game played instead, set **System > At launch** to
  *Last game*. In game, pick another with **Game > Game select**.
- Memory cards are saved in `sd:/polylatte/saves/`, save states in
  `sd:/polylatte/states/`.

## Compatibility

Measured on a Wii U with the GPU renderer at 4x, in a gameplay scene of
each game. All of these run at full speed there:

Final Fantasy VII, Mega Man X4, Silent Hill, Gran Turismo, Crash
Bandicoot 2 and 3, Spyro the Dragon, Castlevania: Symphony of the Night,
Resident Evil, Soul Blade, Twisted Metal 2, Metal Gear Solid, Tomb Raider.

Known issues:

- Some games still slow down in places: Rayman, Bloody Roar and Syphon
  Filter 2 (about 80 % of full speed), and 2D scenes in Final Fantasy VII.
- Sound can stutter in a few games even at full speed.
- A few picture defects remain, for example the rightmost pixel column in
  Silent Hill and tearing while scrolling in Castlevania: SotN.

If a game crashes, the app writes `sd:/polylatte/crash.txt`; please attach
it to an issue.

## Build

You need devkitPro with `wut`, `devkitPPC`, `ppc-freetype`, `ppc-libpng`,
`wiiu-sdl2_mixer` and `wuhbtool`, plus `cmake`.

    deps/sdl2-wiiu/build.sh             # SDL 2.32.10 + the Wii U patches
    make -C Gamecube -f Makefile_WiiU   # -> Gamecube/WiiSXRX_WiiU.wuhb

## Credits

PolyLatte is the Wii U port of WiiStation. It stands on the work of
many people; thank you all.

### Emulator

| Project | People | Licence |
|---|---|---|
| [WiiStation / WiiSXRX_2022](https://github.com/xjsxjs197/WiiSXRX_2022) | xjsxjs197, saulfabreg (Wii VC Project), Jokippo, DDinghoya, Sönke Joppien, fanXbox, cassiojsl | GPL |
| WiiSX-RX | NiuuS | GPL |
| WiiSX / CubeSX | emu_kidid, tehpola, sepp256; later matguitarist, Daxtsu, Mystro256, FIX94 | GPL |
| PCSX, PCSX-df, PCSX-Reloaded, PCSX-ReARMed | the PCSX teams; Wei Mingzhi; notaz | GPL |
| P.E.Op.S. Soft GPU, DFXVideo, DFSound | Pete Bernert and the P.E.Op.S. team | GPL (`PeopsSoftGPU/license.txt`) |
| [Lightrec](https://github.com/pcercuei/lightrec) (dynamic recompiler) | Paul Cercueil | LGPL-2.1+ (`deps/lightrec/COPYING`) |
| [GNU lightning](https://www.gnu.org/software/lightning/) | Paulo Cesar Pereira de Andrade and the GNU lightning authors | LGPL-3.0+ (`deps/lightning-wiiu/src/COPYING.LESSER`) |
| [libchdr](https://github.com/rtissera/libchdr) (CHD images) | Romain Tisserand and contributors | BSD-3-Clause (`deps/libchdr/LICENSE.txt`) |
| zlib, LZMA SDK, Zstandard (used by libchdr) | Jean-loup Gailly and Mark Adler; Igor Pavlov; Meta Platforms | zlib, public domain, BSD (`deps/libchdr/deps/*/`) |

### Wii U

| Project | People | Licence |
|---|---|---|
| [SDL 2](https://libsdl.org) | Sam Lantinga and the SDL contributors | zlib |
| SDL 2 Wii U port (`deps/sdl2-wiiu/0001-wiiu-port.patch`) | GaryOderNichts, Ash Logan (quarktheawesome), Roberto Van Eeden (rw-r-r-0644), Daniel K. O. | zlib |
| [wut](https://github.com/devkitPro/wut), devkitPPC, wuhbtool | devkitPro, WinterMute, fincs, Ash Logan and contributors | zlib / GPL (build tools) |
| [Aroma](https://aroma.foryour.cafe) (homebrew environment, not bundled) | Maschell and contributors | — |
| [CafeGLSL](https://github.com/Exzap/CafeGLSL) (shader compiler, build time) | Exzap; based on Mesa | see its repository (not bundled) |

### Look

| Asset | People | Licence |
|---|---|---|
| [Quicksand](https://github.com/andrew-paglinawan/QuicksandFamily) font (menu text) | Andrew Paglinawan and the Quicksand Project Authors | SIL OFL 1.1 (`third_party/wiiu-common/ui/fonts/OFL.txt`) |
| DejaVu Sans (menu key symbols) | Bitstream, Tavmjong Bah, the DejaVu fonts team | Bitstream Vera / public domain (`third_party/wiiu-common/ui/fonts/DejaVu-LICENSE.txt`) |

### PolyLatte

Wii U port, GX2 renderer, menu, icon: Etsitpab.

## Licence

GPL-3.0 (`LICENSE`). Bundled components keep their own licences, listed under
Credits.

PlayStation is a trademark of Sony Interactive Entertainment and Wii U a
trademark of Nintendo. This project is not affiliated with either. Use your
own game discs.
