[English](README.md) | **正體中文**

# EPOseC

**POSE for EPOC**：在 EPOC32 PDA（Psion Series 5mx、Revo、MC218）上執行 Palm OS 的模擬器，另有開發用的 Linux 版。

EPOseC 模擬一台使用 68EZ328「DragonBall」處理器的 Palm，等級相當於 Palm Vx，用 ROM 映像檔開機執行原版的 Palm OS。可以安裝 `.PRC` 和 `.PDB`、用 Graffiti 手寫，下次啟動會接續上次的畫面。

> **目前狀態**：已在電腦上測試可用，方法是執行真正的 `.EXE`，並以替身函式代替 EPOC 系統。**還沒有在實機上試過**。

![Palm OS 4.1 在 Series 5mx 的 640×240 畫面上](docs/screenshots/5mx.png)

*Palm OS 4.1 在 Series 5mx 640×240 螢幕上的配置，下方是手寫區*

| 主畫面 | Graffiti 手寫 | 計算機 | 安裝的遊戲 |
|:---:|:---:|:---:|:---:|
| ![Palm OS 3.5.3 的主畫面](docs/screenshots/launcher.png) | ![在通訊錄寫下 Psion](docs/screenshots/graffiti.png) | ![計算機顯示 106124](docs/screenshots/calculator.png) | ![踩地雷遊戲 PilotMines](docs/screenshots/pilotmines.png) |
| Palm OS 3.5.3，已裝好 PilotMines | 用五筆寫出「Psion」 | 1234 × 86 | 從 `.PRC` 安裝的 PilotMines |

以上畫面由模擬器在電腦上執行時擷取，不是在實機上拍攝。PilotMines 是第三方程式，本專案並未附上。

## 緣起

早在 2000 年代初期，我就想像過這個程式，還在沒有任何程式碼的時候先寫了簡介：

> 在 Palm OS 上的軟體資源豐富是無庸置疑的。EPOC 的軟體數量和 Palm OS 相比，顯然是不太能比較。當然 EPOC 內建的軟體已經非常棒了。但如果能有個程式能像 Linux 上的 WINE 可跑 Windows 的軟體一樣，能執行 Palm OS 的程式，那 EPOC 馬上就可以加入上萬個軟體生力軍 !! 這也能夠方便那些 Palm OS 的使用者順利轉移其操作平台。EPOseC 就是基於上述的理由而發展出來的軟體。
>
> —— Denir Li（[2005 年 1 月的網頁存檔](https://web.archive.org/web/20050127104214/http://denir.hp.infoseek.co.jp/Whatido.htm)）

## 功能

- 可用 Palm OS 3.5 和 4.1 的 ROM 開機
- 把 `.PRC`、`.PDB`、`.PQA` 放進目錄就會安裝，由 Palm OS 自己的程式碼完成
- Palm 記憶體可選 2、4、8 MB，換大小時資料會一起搬過去
- 保存記憶體與機器狀態，下次直接接續
- 筆畫依模擬時間重播，所以模擬器比真機慢時，Graffiti 仍然認得出來

## 在 PDA 上使用

需要 ARM710T 的 ER5 機器：Series 5mx、Revo 或 MC218。Series 5 和 Oregon Scientific Osaris 不能用，它們的 CPU 少了 EPOseC 需要的指令。

另外要自備 Palm 的 ROM 映像檔。**本專案不提供任何 ROM 或 Palm 軟體。**

- [EPOSEC.EXE](epoc/EPOSEC.zh-TW.md)：模擬器本體，說明安裝、按鍵、記憶體大小與存檔
- [PALMSPD.EXE](epoc/README.zh-TW.md)：測速程式，以及兩個程式的建置方法

## ROM 支援情況

| ROM | 結果 |
|---|---|
| Palm Vx，3.5.3（GBKOS） | 可用 |
| Palm Vx，4.1 | 可用 |
| TRG，3.5 | 可用。行事曆和 Graffiti 未測，硬體鍵的對應可能不同 |
| HandEra 330 | 不支援：它用 68VZ328 和 240×320 螢幕 |

「可用」表示觸控校正、主畫面、行事曆、計算機、Graffiti 都正常，而且兩個 CPU 核心的畫面完全相同。

## 在 Linux 上建置

需要的套件：`gcc g++ gcc-m68k-linux-gnu gcc-arm-linux-gnueabi qemu-user python3`。截圖轉 PNG 要 `pillow`，速度模型要 `unicorn`，兩者都用 pip 安裝。

```sh
make            # Linux 版程式與測試 ROM
make check      # 用兩個 CPU 核心執行測試 ROM 並比對
make bench      # 估計在 ARM710T 上的速度
```

Linux 版照腳本執行，並存下畫面：

```sh
build/eposec build/test.rom tests/ui.txt
build/eposec PalmVx353.rom tests/palmos353.txt 2048     # 最後的數字是 RAM，單位 KB
build/eposec PalmVx41.rom  tests/palmos41.txt  2048     # TRG 的 ROM 也用這個
sh bench/run_os.sh PalmVx353.rom tests/vx353_bench.txt  # 用真正的 ROM 估計時間
python3 tools/pgm2png.py build/p*.pgm
```

腳本指令列在 `src/main_linux.c` 的開頭。要安裝程式時，先用 `install 檔案`，再用 `refresh`。

## 運作方式

兩個 68k 核心共用同一份機器模型。[Musashi](https://github.com/kstenerud/Musashi) 以 C 寫成，是 Linux 上的對照基準；[Cyclone](https://github.com/notaz/cyclone68000) 以 ARM 組合語言寫成，在 PDA 上執行。

| 檔案 | 用途 |
|---|---|
| `src/palm.c` | 機器模型：中斷、計時器、時鐘、按鍵、觸控晶片、LCD |
| `src/mem.h`、`src/cyclone_mem.S` | 記憶體存取，分別是 C 與 ARMv4 組合語言版 |
| `src/hle.h`、`src/hle.c` | 原生分派 Palm OS 系統呼叫 |
| `src/install.c`、`src/install68k.S` | 安裝與匯出資料庫 |
| `src/cpu_musashi.c`、`src/cpu_cyclone.c` | 兩個核心的接合層 |
| `src/layout.c` | 畫面配置與觸控座標 |
| `epoc/` | EPOC 程式：`Eposec.cpp` 是外殼，`fe.c` 是其中可攜的部分 |
| `rom/` | 自製的測試 ROM，不含 Palm 的程式碼 |
| `bench/` | 速度模型，以及讓 EPOC 程式能在電腦上執行的替身 |
| `tools/`、`tests/` | 輔助工具與腳本 |

加速的方法有兩個：

- **記憶體存取與程式計數器的換算**改用組合語言。
- **系統呼叫**改為原生分派。只有雜湊確認 ROM 內是已知的分派程式時才啟用，否則照常執行 68k 程式碼。腳本指令 `hle 0` 可以關閉。

安裝功能要靠原生分派才能運作，上表可用的三顆 ROM 都沒問題。

## 速度

以下是**模型的估計值**，以 36.864 MHz 的 ARM710T 與 16.58 MHz 的 Palm 相比，沒有計入寫入緩衝的停頓和 EPOC 本身的負擔。

| 工作量 | Cyclone | Musashi |
|---|---|---|
| 排序、字串、CRC | 81–85% | 16–17% |
| 文字、捲動 | 59–66% | 11–13% |
| 系統呼叫 | 60–62% | 14–15% |
| **真正的 Palm OS 3.5.3** | **33–54%** | 約 13%（加速前） |

用 `run_os.sh` 比較不同版本時請看毫秒數。原生分派省下的部分不再計入 68k 的工作量，所以百分比會略低。

## 已知限制

- 沒有聲音、紅外線和 HotSync。序列埠只會回報可以傳送。
- 儲存區沒有真機的寫入保護。
- 需要 Palm OS 5、彩色或高解析度的程式不能跑。
- 軟重置後，Palm OS 會再要求一次觸控校正，資料不受影響。

## 授權

Copyright (c) 2026 Denir Li

EPOseC 採用 **GPL-2.0-or-later**（見 [LICENSE](LICENSE)）。撰寫時參考了 POSE 和 CloudpilotEmu 的 GPL 原始碼。

`third_party/` 裡的第三方程式碼：

- **Cyclone**：GPLv2 或 MAME 授權二選一，這裡採用 GPLv2。改了一處。
- **Musashi**：MIT 類的授權。其中的 softfloat 另有授權，68000 用不到。改了兩處。

改動的地方在原始碼中以 `eposec` 標示。

Palm OS、Palm、Graffiti 是其各自所有者的商標，本專案與他們沒有關係。

### AI 輔助開發聲明

本專案的部分程式碼與文件由 AI 工具產生或協助完成（Vibe Coding），再由作者審閱、整合與修改。
