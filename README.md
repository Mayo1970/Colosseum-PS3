# Colosseum-PS3

A native port of Pokémon Colosseum to the PlayStation 3, built on the
[dougchansan/pkmn-colosseum](https://github.com/dougchansan/pkmn-colosseum) decompilation. It runs as homebrew on a PS3
with CFW or HEN, and uses the open-source [PSL1GHT](https://github.com/ps3dev/PSL1GHT) SDK.

This repository has only the files that the PS3 build needs. To rebuild the GameCube game's files, use the
decompilation's own repository.

## Features

- 480p, 720p or 1080p, in 4:3 or 16:9.
- 30 or 60 FPS. Battles and the field run at 30 on the GameCube; at 60, the port adds a picture between each two of the
  game's.
- MLAA on the SPUs, 2x MSAA or FXAA, and up to 16x anisotropic filtering.
- The game's detailed battle models of people and Pokémon in place of many field models, and Rui's Japanese or
  worldwide outfit.
- Import of legal Generation 3 Pokémon from `.pk3`, `.ck3` and `.xk3` files.
- A PSP with GBAdhoc as the Game Boy Advance, over the local network.
- PlayStation buttons, a PS3 controller, a PSP and a PS3 in the menus and messages. The **Button layout** option brings
  the originals back.

## Install

**You need your own disc of the US version, `GC6E01`.** The package does not contain it. The port reads `.iso`, `.gcm`
and `.ciso` images, and an extracted disc (`sys/` and `files/`).

1. Install `colosseum-1.0.pkg`, or the `colosseum.pkg` that you [compile](#compile-the-port), with the Package Manager
   on the XMB.
2. Copy your disc image, or the folder of the extracted disc, to `/dev_hdd0/game/PKMC00001/USRDIR/games/`, or to
   `/dev_usbXXX/games/` on a USB drive. Subfolders are fine.
3. Start **Pokemon Colosseum** from the Game column.

| Path in `/dev_hdd0/game/PKMC00001/USRDIR/` | Content |
|---|---|
| `games/` | Disc images. |
| `card/` | Saves, as GCI files. |
| `pkm/` | Pokémon files to import. |
| `options.txt` | The settings of the Extra Options menu. |
| `disc.txt` | Optional: a game ID or a path, to choose the disc. |

## Controls

| DualShock 3 | GameCube |
|---|---|
| Left stick, right stick, directional pad | Control stick, C-stick, directional pad |
| Cross, Square, Circle, Triangle | A, B, X, Y |
| L2, R2, R1 | L, R, Z |
| Start | Start |
| Select | Extra Options menu |

A GameCube controller works through the Wii U adapter. There, hold **Z** and press **Start** for the menu.

## Extra Options

The menu's first row, **Preset**, sets every option in this table. **Button layout** and **Rui's outfit** belong to no
preset.

| | Vanilla | Quality | Performance |
|---|---|---|---|
| Resolution | 480p | 1080p | 720p |
| FPS | 30 | 30 | 60 |
| Widescreen | Off | On | On |
| Menus and text | Original | 2x smooth | Original |
| Antialiasing | Off | MLAA now | FXAA |
| Anisotropic | Off | 16x | 16x |
| Models | Original | Detailed | Detailed |

Vanilla is the default. Use Performance for 60 FPS: at 1080p, battles need too much of the RSX's time and stay at 30.

### Import a Pokémon

The imported Pokémon **replaces the one in Box 1, slot 1**.

1. Put `.pk3`, `.ck3` or `.xk3` files in `USRDIR/pkm/`.
2. Load your save. If the Box screen is open, close it.
3. Choose **Import a Pokemon** in the Extra Options menu, then a file.
4. Save the game to keep the Pokémon.

The port checks the file with PKHeX's Generation 3 rules and refuses an illegal Pokémon, an egg, or a Shadow Pokémon
that is not purified.

### Connect a PSP

You need a GBAdhoc build with GameCube link support, which GBAdhoc 5.1.0 does not have.

1. Connect the PSP and the PS3 to the same network.
2. Turn off any second controller: the PSP is always Player 2.
3. Start the connection in the game, then boot the GBA game in GBAdhoc. Colosseum looks for it for 60 seconds; Square
   cancels.
4. If the link breaks, boot the GBA game again before you retry.

A battle against Pokémon Emerald works on real consoles. Trades have not been tested on them.

## Compile the port

The build runs in Docker and does not need the disc. Run these commands from the root of this repository, on Windows in
Git Bash. The last one writes `colosseum.pkg` there.

```sh
docker pull mayo2853/ps3dev-latest:latest
docker tag mayo2853/ps3dev-latest:latest ps3dev-latest:latest
ps3/build.sh -j8 build/colosseum.pkg
MSYS_NO_PATHCONV=1 docker run --rm -v pkmn-ps3:/w:ro ps3dev-latest:latest cat /w/ps3/build/colosseum.pkg > colosseum.pkg
```

This is the release build, which sends no log. For the debug build:

1. Set `PS3_LOG_IP` in [`ps3/os/udplog_cell.c`](ps3/os/udplog_cell.c) to the address of your PC.
2. Add `DEBUG=1` to the `build.sh` line, then run it and the line after it again. Install the new `colosseum.pkg`: it
   sends its log to UDP port 18194.
3. On the PC, run `python ps3/tools/debug/udplisten.py udp.log` before you start the game.

### Folders

| Path | Content |
|---|---|
| `ps3/` | The port, its build and its tools. `ps3/sources.txt` lists the game sources that it compiles. |
| `src/`, `include/` | The decompiled game. The port changes some functions at build time, with `ps3/fixes.txt`. |
| `config/GC6E01/` | The names and addresses of the original game's functions and data. |

[`ps3/STATUS.md`](ps3/STATUS.md) has the history of the tests, the known faults and the details of each part.

## Credits

- [dougchansan/pkmn-colosseum](https://github.com/dougchansan/pkmn-colosseum): the decompilation, by
  [dougchansan](https://github.com/dougchansan), [Count-Sheep](https://github.com/Count-Sheep),
  [wastelandgunner](https://github.com/wastelandgunner), [metaisfacil](https://github.com/metaisfacil) and
  [pixelpush-io](https://github.com/pixelpush-io). Its page lists the tools that it was made with.
- [Melee-PS3](https://github.com/Mayo1970/melee-ps3): the port that this one started from, with its GX to RSX renderer,
  sound mixer and system layer.
- [Dolphin](https://github.com/dolphin-emu/dolphin): the shader generation comes from its code. The GX registers, the
  texture formats and the sound mixer follow it.
- [Duskdega](https://github.com/Gadega/duskdega) by Gadega: the in-between pictures for 60 FPS, and the setup of
  tiled memory and ZCULL.
- [F-Zero GX PS3](https://github.com/TheMrIron2/fzgx-ps3) by TheMrIron2: 1080p, widescreen, MLAA, 2x MSAA, the 2x
  menus, the RSX speed work and the video memory allocator.
- [PKHeX](https://github.com/kwsch/PKHeX) by Kaphotics and its contributors: the legality rules and tables of the import.
- [GBAdhoc](https://github.com/ShoshinFauteux/GBAdhoc) by ShoshinFauteux, on
  [gpSP](https://github.com/davidgfnet/gpsp): the Game Boy Advance emulator on the PSP.
- [doldecomp/melee](https://github.com/doldecomp/melee): the Dolphin SDK headers and C sources in `ps3/dolphin/`, and
  the reference for the decompilation's HSD code.
- [AxioDL/musyx](https://github.com/AxioDL/musyx): parts of the MusyX sound code in `src/musyx/runtime/`.
- [TeamOrre/xd-decomp](https://github.com/TeamOrre/xd-decomp), [trevor403/xd-asm](https://github.com/trevor403/xd-asm)
  and [StarsMmd/Colo-XD-PBR-symbol-maps](https://github.com/StarsMmd/Colo-XD-PBR-symbol-maps): names and evidence from
  Pokémon XD, for the decompilation.
- [doldecomp/ttyd](https://github.com/doldecomp/ttyd), [doldecomp/gnt4](https://github.com/doldecomp/gnt4) and
  [doldecomp/kar](https://github.com/doldecomp/kar): references for parts of the decompilation's HSD and MusyX code.
- [PSL1GHT](https://github.com/ps3dev/PSL1GHT) and [ps3toolchain](https://github.com/ps3dev/ps3toolchain): the PS3 SDK
  and compiler.
- [newlib](https://sourceware.org/newlib/): the C library. `ps3/sdk/trig.c` follows its sine and cosine.
- Alexander Reshetov for MLAA, and Timothy Lottes (NVIDIA) for FXAA.
- Tokyoship, S. Solberg J., Grumbel and the Liberation Fonts, for the pictures and the lettering in the menus. Sources
  and licenses are in [`ps3/CREDITS.md`](ps3/CREDITS.md).

## License

**The project as a whole, and each package built from it, is under the GPLv3** ([`LICENSE`](LICENSE)). Some parts also have
their own license, which stays valid for that part alone. [`NOTICE`](NOTICE) has the full scope of each one.

| Part | License |
|---|---|
| The port's code in `ps3/`, with its parts from Dolphin, Duskdega and F-Zero GX PS3 | GPL-2.0-or-later ([`ps3/LICENSE`](ps3/LICENSE)) |
| The import's legality check from PKHeX: `ps3/game/legal*`, `ps3/tools/legal_data/` | GPLv3 ([`LICENSE`](LICENSE)) |
| The Dolphin SDK files in `ps3/dolphin/`, from doldecomp/melee | None stated. This project does not relicense them. |
| The pictures in the menus | See [`ps3/CREDITS.md`](ps3/CREDITS.md) |
| The decompilation: `src/`, `include/`, `config/`, and `compile_battle_scripts.py` and `battle_script_format.py` in `ps3/tools/` | MIT ([`src/LICENSE.MIT`](src/LICENSE.MIT)) |
| The parts of `src/musyx/runtime/` from AxioDL | MIT ([`src/musyx/LICENSE.AxioDL-musyx`](src/musyx/LICENSE.AxioDL-musyx)) |

Pokémon Colosseum and its original content are © their rights holders, and no license here covers them. This project is
not affiliated with them or with Sony.
