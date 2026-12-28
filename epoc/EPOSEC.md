**English** | [正體中文](EPOSEC.zh-TW.md)

# EPOSEC.EXE: Palm OS on the 5mx

For ER5 machines with an ARM710T: Series 5mx, Revo and MC218. **Do not run it on a Series 5 or Osaris; it will crash.** It has not yet been tried on real hardware.

## Getting started

1. Copy `EPOSEC.EXE` to a directory on the CF card, for example `D:\Palm\`.
2. Copy your Palm ROM image to the same directory and name it `PALM.ROM`. Palm Vx 3.5.3, Palm Vx 4.1 and TRG 3.5 work; HandEra 330 does not.
3. Close other programs if memory is short (see [Memory size](#memory-size)), then start `EPOSEC.EXE`.
4. The first start asks for touch calibration and some settings, as on a new Palm.

## Controls

| Action | How |
|---|---|
| Screen, Graffiti area, APP, MENU, CALC, FIND | Stylus |
| The four Palm buttons | `1` `2` `3` `4` |
| Scroll | `↑` `↓` |
| Power, also wakes the Palm | `Space` |
| Soft reset; data is kept | `Ctrl+R` |
| Choose the memory size | `Ctrl+M` |
| Save and leave | `Esc` |

## Installing programs

1. Make a directory called `INSTALL` beside `EPOSEC.EXE` and put `.PRC`, `.PDB` or `.PQA` files in it.
2. They are installed when EPOseC starts, and whenever you switch back to it.
3. Once installed and saved, a file moves to `INSTALL\DONE`. If a file cannot be installed, the reason is shown; it stays where it is and is tried again next time.

Good to know:

- **A database with the same name is replaced**, as with HotSync. If it is in use, nothing happens; leave that program first.
- Installing briefly needs EPOC memory the size of the file.
- With the Vx 4.1 and TRG ROMs, new programs appear under *Unfiled* or *All*.
- Some programs need a soft reset afterwards; EPOseC tells you when.

## Memory size

`Ctrl+M` cycles through 2, 4 and 8 MB of Palm memory. The change **takes effect at the next start**. The setting is kept in `EPOSEC.INI`, which you can also edit: `RAM=2`, `RAM=4` or `RAM=8`. The default is 2 MB.

| Palm memory | Free EPOC memory, Vx ROMs | Free EPOC memory, TRG ROM | `PALM.RAM` |
|---|---|---|---|
| 2 MB | about 4.5 MB | about 6.5 MB | 2 MB |
| 4 MB | about 6.5 MB | about 8.5 MB | 4 MB |
| 8 MB | about 10.5 MB | about 12.5 MB | 8 MB |

When the size changes:

- Your programs and data move along, which takes a while. The old memory is kept as `PALM.OLD`; delete it once you are happy with the result.
- If EPOC memory or disk space runs out, or the data does not fit into a smaller Palm, the old size and all data stay as they were.
- The disk must hold the old and the new memory plus the data itself.
- You calibrate and set up again. Unsaved preferences, custom Graffiti shortcuts, and the network settings of the Vx 4.1 and TRG ROMs are not moved.

Saving takes longer with more memory, so stay with 2 MB unless you need more.

## Saving

- `PALM.RAM` holds the memory and the state of the machine. The next start continues where you left off.
- It is written when you press `Esc` or switch to another program. **A crash, killing the program or pulling the batteries loses everything since then.**
- Every save needs room for a second copy of `PALM.RAM`.
- Deleting `PALM.RAM` is a hard reset.
- If you change the ROM, the old file is kept as `PALM.BAK`.
- After a soft reset, Palm OS asks for touch calibration again. The data is kept.

## Limitations

- By the model, it runs at about a third to a half of the speed of a Palm Vx.
- The screen is shown pixel for pixel, so it is smaller than on a Palm.
- There is no sound, infrared, serial port or HotSync.
- Programs for Palm OS 5, color or high resolution do not run.
