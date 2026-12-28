[English](README.md) | **正體中文**

# PALMSPD.EXE：測速程式，以及 EPOC 程式的建置

模擬器本體的說明在 [EPOSEC.zh-TW.md](EPOSEC.zh-TW.md)。

## 執行測速程式

給 ARM710T 的 ER5 機器：Series 5mx、Revo、MC218。**請不要在 Series 5 或 Osaris 上執行**，它們的 CPU 沒有 halfword 載入指令，程式會當掉。

1. 把 `PALMSPD.EXE` 放進 CF 卡的一個目錄，例如 `D:\Palm\`。
2. 可選：把 Palm Vx 3.5.3 的 ROM 改名 `PALM.ROM` 放在一起，會另外測真正的 Palm OS。Vx 4.1 和 TRG 的檔案太大，這個測試不能用。
3. 關掉其他程式（約需 4.5 MB 可用記憶體）再執行。大約一分鐘跑完，按 `Esc` 可以中止。
4. 結果在同目錄的 `PALMSPD.TXT`。

前四行量的是 CPU 時脈和記憶體，用來校正速度模型。其他各行的 `model` 是模型的預測值。

## 建置

需要 [Linux 版 ER5 C++ SDK](https://github.com/static-void/psion_cpp_sdk_linux)。在專案最上層執行：

```sh
make build/test.rom build/Cyclone.s src/install68k.h
source /path/to/start_epoc_sdk.sh
epoc/build.sh       # 在 build/epoc/ 產生 EPOSEC.EXE 和 PALMSPD.EXE
```

在 Ubuntu 上，建置 SDK 需要 `gcc-multilib`，但安裝它（或 `gcc-13-multilib`）會移除 m68k 和 ARM 的交叉編譯器。請先建好 SDK，再重新安裝 `gcc-m68k-linux-gnu gcc-arm-linux-gnueabi libc6-i386`。

## 在電腦上測試

| 程式 | 用途 |
|---|---|
| `bench/sim_eposec.c` | 照腳本送觸控與按鍵，執行 `EPOSEC.EXE` |
| `bench/sim_e32.c` | 執行 `PALMSPD.EXE` 並估計時間 |
| `make build/fetest` | 不經過 EPOC，測試前端的可攜部分 |

前兩個會載入真正的 `.EXE`，並以替身代替 EPOC 函式。這能證明程式邏輯和 CPU 核心正確，但不能證明 EPOC 的實際行為。用法寫在各檔案的開頭。
