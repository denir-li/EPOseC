**English** | [正體中文](README.zh-TW.md)

# PALMSPD.EXE: speed test, and building the EPOC programs

For the emulator itself, see [EPOSEC.md](EPOSEC.md).

## Running the speed test

For ER5 machines with an ARM710T: Series 5mx, Revo and MC218. **Do not run it on a Series 5 or Osaris**; their CPU has no halfword loads and the program will crash.

1. Copy `PALMSPD.EXE` to a directory on the CF card, for example `D:\Palm\`.
2. Optional: put a Palm Vx 3.5.3 ROM beside it as `PALM.ROM` to time real Palm OS as well. The Vx 4.1 and TRG images are too large for this test.
3. Close other programs, as about 4.5 MB of free memory is needed, and start it. It takes about a minute; `Esc` stops it.
4. The results are in `PALMSPD.TXT` in the same directory.

The first four lines measure the CPU clock and the memory. They serve to calibrate the timing model. On the other lines, `model` is what the model predicted.

## Building

You need the [ER5 C++ SDK for Linux](https://github.com/static-void/psion_cpp_sdk_linux). From the top of the project:

```sh
make build/test.rom build/Cyclone.s src/install68k.h
source /path/to/start_epoc_sdk.sh
epoc/build.sh       # writes EPOSEC.EXE and PALMSPD.EXE to build/epoc/
```

On Ubuntu, building the SDK needs `gcc-multilib`, and installing that (or `gcc-13-multilib`) removes the m68k and ARM cross compilers. Build the SDK first, then install `gcc-m68k-linux-gnu gcc-arm-linux-gnueabi libc6-i386` again.

## Testing on a PC

| Program | What it does |
|---|---|
| `bench/sim_eposec.c` | Runs `EPOSEC.EXE` with scripted pen and key events |
| `bench/sim_e32.c` | Runs `PALMSPD.EXE` and estimates its timing |
| `make build/fetest` | Tests the portable part of the front end, without EPOC |

The first two load the real `.EXE` and replace the EPOC calls with stand-ins. That proves the program logic and the CPU core, not the behavior of EPOC itself. The top of each file explains how to use it.
