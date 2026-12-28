**English** | [正體中文](README.zh-TW.md)

# EPOseC

**POSE for EPOC**: a Palm OS emulator for EPOC32 PDAs (Psion Series 5mx, Revo, MC218), with a Linux build for development.

EPOseC emulates a Palm with a 68EZ328 "DragonBall" processor, in the class of the Palm Vx, and boots the original Palm OS from a ROM image. It installs `.PRC` and `.PDB` files, takes Graffiti strokes, and resumes where you left off.

> **Status:** it works in tests on a PC, where the actual `.EXE` runs against stand-ins for the EPOC calls. It has **not yet been tried on real hardware**.

![Palm OS 4.1 on the 640×240 screen of a Series 5mx](docs/screenshots/5mx.png)

*Palm OS 4.1 as laid out on the 640×240 screen of a Series 5mx, with the Graffiti area below*

| Launcher | Graffiti | Calculator | An installed game |
|:---:|:---:|:---:|:---:|
| ![Launcher of Palm OS 3.5.3](docs/screenshots/launcher.png) | ![The word Psion entered in Address Book](docs/screenshots/graffiti.png) | ![Calculator showing 106124](docs/screenshots/calculator.png) | ![PilotMines, a minesweeper game](docs/screenshots/pilotmines.png) |
| Palm OS 3.5.3 with PilotMines installed | "Psion", written with five strokes | 1234 × 86 | PilotMines, installed from a `.PRC` |

These pictures come from the emulator running on a PC, not from a real PDA. PilotMines is a third-party program and is not included.

## Why

I first imagined this program in the early 2000s and wrote an introduction for it long before any code existed. Translated from Chinese:

> There is no question that Palm OS has a wealth of software, and EPOC clearly cannot match it in numbers. The programs built into EPOC are excellent, of course. But if there were a program that could run Palm OS software, the way WINE on Linux runs Windows software, EPOC would gain more than ten thousand titles at a stroke! It would also help Palm OS users move to a new platform. EPOseC was developed for exactly these reasons.
>
> — Denir Li ([page archived in January 2005](https://web.archive.org/web/20050127104214/http://denir.hp.infoseek.co.jp/Whatido.htm), in Chinese)

## Features

- Boots Palm OS 3.5 and 4.1 ROMs
- Installs `.PRC`, `.PDB` and `.PQA` files from a directory, using Palm OS's own code
- 2, 4 or 8 MB of Palm memory; your data moves along when you change the size
- Saves the memory and the machine state, and resumes from there
- Replays pen strokes in emulated time, so Graffiti still works when the emulator is slower than a Palm

## Using it on a PDA

You need an ER5 machine with an ARM710T: Series 5mx, Revo or MC218. The Series 5 and the Oregon Scientific Osaris will not do; their CPU lacks instructions that EPOseC uses.

You also need a Palm ROM image of your own. **No ROM or Palm software is included.**

- [EPOSEC.EXE](epoc/EPOSEC.md): the emulator — installing, keys, memory size, saving
- [PALMSPD.EXE](epoc/README.md): the speed test, and how to build both programs

## ROM images

| ROM | Result |
|---|---|
| Palm Vx, 3.5.3 (GBKOS) | Works |
| Palm Vx, 4.1 | Works |
| TRG, 3.5 | Works. Date Book and Graffiti were not checked, and its hardware keys may be mapped differently |
| HandEra 330 | Not supported: it has a 68VZ328 and a 240×320 screen |

"Works" means that calibration, the launcher, Date Book, Calculator and Graffiti behave, with identical screens on both CPU cores.

## Building on Linux

Packages: `gcc g++ gcc-m68k-linux-gnu gcc-arm-linux-gnueabi qemu-user python3`. Converting screenshots to PNG needs `pillow`, and the timing model needs `unicorn`, both from pip.

```sh
make            # Linux program and test ROM
make check      # run the test ROM on both CPU cores and compare them
make bench      # estimate the speed on an ARM710T
```

The Linux program follows a script and writes screenshots:

```sh
build/eposec build/test.rom tests/ui.txt
build/eposec PalmVx353.rom tests/palmos353.txt 2048     # the last number is RAM in KB
build/eposec PalmVx41.rom  tests/palmos41.txt  2048     # also for the TRG ROM
sh bench/run_os.sh PalmVx353.rom tests/vx353_bench.txt  # timing with a real ROM
python3 tools/pgm2png.py build/p*.pgm
```

`src/main_linux.c` lists the script commands at the top. To install a program, use `install FILE` and then `refresh`.

## How it works

One machine model is shared by two 68k cores. [Musashi](https://github.com/kstenerud/Musashi), in C, is the reference on Linux; [Cyclone](https://github.com/notaz/cyclone68000), in ARM assembly, runs on the PDA.

| File | Purpose |
|---|---|
| `src/palm.c` | Machine model: interrupts, timer, clock, keys, touch chip, LCD |
| `src/mem.h`, `src/cyclone_mem.S` | Memory access, in C and in ARMv4 assembly |
| `src/hle.h`, `src/hle.c` | Native dispatch of Palm OS system calls |
| `src/install.c`, `src/install68k.S` | Installing and exporting databases |
| `src/cpu_musashi.c`, `src/cpu_cyclone.c` | Glue for the two cores |
| `src/layout.c` | Screen layouts and touch coordinates |
| `epoc/` | EPOC programs: `Eposec.cpp` is the shell, `fe.c` its portable part |
| `rom/` | Our own test ROM, free of Palm code |
| `bench/` | Timing model, and stand-ins that run the EPOC programs on a PC |
| `tools/`, `tests/` | Helper programs and scripts |

Two things make it faster:

- **Memory access and program counter changes** are handled in assembly.
- **System calls** are dispatched natively. This is used only when a hash shows that the ROM contains the known dispatcher; otherwise the 68k code runs as usual. `hle 0` in a script turns it off.

Installing depends on the native dispatcher. It works with the three ROMs above.

## Speed

These are **estimates from a model**, for a 36.864 MHz ARM710T compared with a 16.58 MHz Palm. They leave out write-buffer stalls and the overhead of EPOC itself.

| Workload | Cyclone | Musashi |
|---|---|---|
| Sorting, strings, CRC | 81–85% | 16–17% |
| Text, scrolling | 59–66% | 11–13% |
| System calls | 60–62% | 14–15% |
| **Real Palm OS 3.5.3** | **33–54%** | about 13%, before the speed-ups |

When comparing versions with `run_os.sh`, look at the milliseconds. Natively dispatched calls no longer count as 68k work, so the percentage comes out slightly low.

## Limitations

- No sound, infrared or HotSync. The serial port only reports that it is ready to send.
- Storage memory is not write-protected as on a real Palm.
- Programs for Palm OS 5, color or high resolution do not run.
- After a soft reset, Palm OS asks for touch calibration again. The data is kept.

## License

Copyright (c) 2026 Denir Li

EPOseC is licensed under **GPL-2.0-or-later** (see [LICENSE](LICENSE)). The GPL sources of POSE and CloudpilotEmu were consulted while writing it.

Third-party code in `third_party/`:

- **Cyclone**: GPLv2 or the MAME license; used here under GPLv2. One change.
- **Musashi**: an MIT-style license. It includes softfloat, which has its own license and is not needed for a 68000. Two changes.

The changes are marked `eposec` in the source.

Palm OS, Palm and Graffiti are trademarks of their respective owners. This project is not affiliated with them.

### AI-Assisted Development Notice

Portions of the code and documentation in this project were generated or assisted by AI tools (Vibe Coding), and subsequently reviewed, integrated, and modified by the author.
