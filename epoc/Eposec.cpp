// SPDX-License-Identifier: GPL-2.0-or-later
// ==========================================================================
// Eposec.cpp - EPOSEC.EXE：在 5mx、Revo、MC218 (ER5) 上執行 Palm OS
//            runs Palm OS on a 5mx, Revo or MC218 (ER5)
//
// 同目錄：PALM.ROM (必要)、PALM.RAM (自動建立，Palm 的記憶體與狀態)。
// 筆：點畫面與手寫區。鍵：1-4 = Palm 四個按鍵，上下鍵 = 捲動，空白 = 電源，
// INSTALL 目錄裡的 PRC／PDB 在啟動和切回時自動安裝，裝好存檔後移到 INSTALL\DONE。
// Ctrl+M = 下次啟動的 Palm 記憶體 (2、4、8 MB)，存在 EPOSEC.INI，換大小時資料會搬過去。
// Ctrl+R = 軟重置，Esc = 存檔離開。切到別的程式時也會存檔。
// Beside the program: PALM.ROM (needed) and PALM.RAM (made for you: Palm memory and state).
// PRC and PDB files in INSTALL are installed at start and on return, then moved to INSTALL\DONE.
// Ctrl+M = Palm memory for the next start (2, 4 or 8 MB), kept in EPOSEC.INI; data moves along.
// Pen on the screen and Graffiti area; 1-4 = the Palm buttons, arrows scroll, Space = power,
// Ctrl+R = soft reset, Esc = save and leave.  Switching to another program saves as well.
// ==========================================================================
#include <e32std.h>
#include <e32base.h>
#include <e32keys.h>
#include <e32hal.h>
#include <f32file.h>
#include <w32std.h>
#include <gdi.h>
#include <fbs.h>
#include "fe.h"
extern "C" {
#include "palm.h"
}

const TInt KMaxFiles = 200;         // 一次最多幾個檔案 / files per batch
const TInt KStep = 20;              // 每圈模擬的毫秒 / emulated ms per turn
// 一次讀寫檔案的大小 / size of one file read or write
const TInt KChunk = 0x8000;
_LIT(KRom, "PALM.ROM");
_LIT(KRam, "PALM.RAM");
// 存檔時先寫 PALM.NEW，成功才換名；PALM.BAK 是無法使用而留下的舊檔
// Saving writes PALM.NEW first and renames it on success; PALM.BAK is an unusable old file that was kept.
_LIT(KNew, "PALM.NEW");
_LIT(KBak, "PALM.BAK");
_LIT(KOld, "PALM.OLD");              // 換大小前的 PALM.RAM / PALM.RAM from before a change of size
_LIT(KMove, "PALM.DBS");             // 搬移時的暫存檔 / temporary, while moving
_LIT(KIni, "EPOSEC.INI");
_LIT(KInstall, "INSTALL\\");
_LIT(KDone, "DONE\\");
const TInt KMaxInstall = FE_RAMMAX;
const TInt KSpare = 0x40000;         // 留給 EPOC 的餘裕 / left over for EPOC

// 快照緩衝區；讀檔頭、匯出時也借用。放在靜態區，因為 EPOC 的堆疊預設只有 8 KB
// Snapshot buffer, also borrowed for reading headers and for the export. Static, because the default
// EPOC stack is only 8 KB.
static TUint32 TheSnap[FE_EXT / 4];

// 整個程式只有一個物件。沒有用主動排程器（CActiveScheduler）：模擬需要一直跑，自己寫迴圈比較直接
// The whole program is one object. It has no active scheduler: emulation runs all the time, so a plain
// loop is simpler.
class CPalm : public CBase {
public:
    ~CPalm();
    void ConstructL();
    void Run();
private:
    // 啟動、設定與換記憶體大小 / start-up, the setting, and changing the memory size
    TInt Need(TInt aRam);
    TInt Start(TInt aRam);
    TBool Load();
    TInt SavedSize();
    void ReadIni();
    void WriteIni();
    void NextSize();
    TBool Boot();
    TBool Move(TInt aFrom, TInt aTo);
    TBool Export();
    TBool Import();
    static int Sink(void* aSelf, int aKind, const unsigned char* aData, unsigned int aLength);
    TBool Flush();
    void Tell(const TDesC& aText, TInt aMillis);
    TBool Save();
    void Render();
    static void Tick(void* aSelf);
    // 安裝 INSTALL 目錄裡的檔案 / installing what is in the INSTALL directory
    void InstallAll();
    TInt InstallOne(const TDesC& aFile, TInt aSize);
    void Say(const TDesC& aText, const TDesC& aFile);
    // 視窗伺服器事件與等待 / window server events and waiting
    void Events();
    void Handle();
    void Wait(TInt aMillis);
    void Name(const TDesC& aLeaf, TFileName& aFull);
    TBool ReadAll(RFile& aFile, TUint8* aTo, TInt aLength);
    TBool WriteAll(RFile& aFile, const TUint8* aFrom, TInt aLength);
    TUint HostDay();
    void SetClock();
    // iExe 是 EXE 的完整路徑，用來找同目錄的檔案；iFrom、iTo、iMsg 放成員而不放堆疊，以節省堆疊
    // iExe is the full path of the EXE, used to find the files beside it; iFrom, iTo and iMsg are members to
    // save stack space.
    RFs iFs;
    TFileName iExe, iFrom, iTo;
    TBuf<120> iMsg;
    TUint8 iDone[KMaxFiles];
    RWsSession iWs;
    CWsScreenDevice* iDev;
    CWindowGc* iGc;
    RWindowGroup iWg;
    RBackedUpWindow iWin;
    CFbsBitmap* iBmp;
    TSize iSize;
    // Palm 的 RAM 和 ROM 放在同一塊，RAM 在前 / one chunk for Palm RAM and ROM, RAM first
    RChunk iChunk;
    RTimer iTimer;
    // 視窗伺服器有事件時會完成的要求 / the request that completes when the window server has an event
    TRequestStatus iEvent;
    TUint8* iRam;
    TInt iRamSize;                              // 目前的 / in use
    TInt iWant;                                 // EPOSEC.INI 的設定，0 = 沒有 / the setting, 0 = none
    TInt iRomSize, iRomCap;
    FeState iState;                             // 載入的 PALM.RAM 標頭 / header of the loaded PALM.RAM
    RFile iOut;                                 // 匯出用 / for the export
    // 檔案位置、目前這個資料庫的起點、緩衝區已用的量、資料庫個數
    // File position, start of the current database, bytes buffered, number of databases.
    TInt iOutPos, iOutStart, iOutUsed, iOutCount;
    TBool iOutBad;
    TUint iKeys;
    // iChanged：上次存檔後有變動；iScan：要掃描 INSTALL / iChanged: changed since the last save; iScan: look into INSTALL
    TBool iPen, iQuit, iRunning, iAsleep, iChanged, iScan;
};

// 把檔名補成 EXE 所在目錄的完整路徑 / completes a file name with the directory of the EXE
void CPalm::Name(const TDesC& aLeaf, TFileName& aFull)
{
    TParse p;
    p.Set(aLeaf, &iExe, NULL);
    aFull = p.FullName();
}

// 開啟檔案伺服器、視窗伺服器，建立蓋滿螢幕的 16 灰階視窗
// Opens the file and window servers and creates a full-screen window with 16 greys.
void CPalm::ConstructL()
{
    User::LeaveIfError(iFs.Connect());
    iExe = RProcess().FileName();
    User::LeaveIfError(iTimer.CreateLocal());
    User::LeaveIfError(iWs.Connect());
    iDev = new(ELeave) CWsScreenDevice(iWs);
    User::LeaveIfError(iDev->Construct());
    User::LeaveIfError(iDev->CreateContext(iGc));
    iWg = RWindowGroup(iWs);
    User::LeaveIfError(iWg.Construct(1));
    iWin = RBackedUpWindow(iWs);
    User::LeaveIfError(iWin.Construct(iWg, EGray16, 2));
    iSize = iDev->SizeInPixels();
    iWin.SetPosition(TPoint(0, 0));
    User::LeaveIfError(iWin.SetSizeErr(iSize));
    iWin.PointerFilter(EPointerFilterDrag, 0);      // 要收到拖曳事件 / we want drag events
    iWin.Activate();
    iBmp = new(ELeave) CFbsBitmap;
}

CPalm::~CPalm()
{
    iTimer.Close();
    iChunk.Close();
    delete iBmp;
    delete iGc;
    iWin.Close();
    iWg.Close();
    delete iDev;
    iWs.Close();
    iFs.Close();
}

// 讀滿指定長度才算成功 / succeeds only when the full length was read
TBool CPalm::ReadAll(RFile& aFile, TUint8* aTo, TInt aLength)
{
    TInt at = 0;
    while (at < aLength) {
        TPtr8 part(aTo + at, 0, Min(aLength - at, KChunk));
        if (aFile.Read(part) != KErrNone || !part.Length()) return EFalse;
        at += part.Length();
    }
    return ETrue;
}

TBool CPalm::WriteAll(RFile& aFile, const TUint8* aFrom, TInt aLength)
{
    TInt at = 0;
    while (at < aLength) {
        TPtrC8 part(aFrom + at, Min(aLength - at, KChunk));
        if (aFile.Write(part) != KErrNone) return EFalse;
        at += part.Length();
    }
    return ETrue;
}

// 以天為單位的日期，只用來算經過幾天，起點是哪天不重要
// Today as a day number. Only differences are used, so the starting point does not matter.
TUint CPalm::HostDay()
{
    TTime now;
    now.HomeTime();
    TTime base(TDateTime(1997, EJanuary, 0, 0, 0, 0, 0));
    return now.DaysFrom(base).Int();
}

void CPalm::SetClock()
{
    TTime now;
    now.HomeTime();
    TDateTime t = now.DateTime();
    fe_clock(t.Hour() * 3600 + t.Minute() * 60 + t.Second());
}

// 顯示訊息並停一下，讓使用者來得及看 / shows a message and pauses so that it can be read
void CPalm::Tell(const TDesC& aText, TInt aMillis)
{
    User::InfoPrint(aText);
    User::After(aMillis * 1000);
}

// 模擬 aRam 大小的 Palm 要多少記憶體 / memory needed to emulate a Palm with aRam bytes
TInt CPalm::Need(TInt aRam) { return aRam + iRomCap; }

// 配置記憶體、載入 ROM，成為剛開機的機器 / allocate, load the ROM: a freshly booting machine
TInt CPalm::Start(TInt aRam)
{
    TFileName name;
    Name(KRom, name);
    iRunning = EFalse;
    iChunk.Close();
    RFile f;
    TInt err = f.Open(iFs, name, EFileRead | EFileShareReadersOnly);
    if (err != KErrNone) return KErrNotFound;
    iRomSize = 0;
    f.Size(iRomSize);
    // 檔頭和檔尾決定緩衝區大小 / head and tail decide the size of the buffer
    TUint8* tmp = (TUint8*)TheSnap;
    TUint blank = FE_TAIL;
    TInt at, half = FE_EXT;
    err = KErrCorrupt;
    if (iRomSize >= 0x10000 && iRomSize <= FE_ROMMAX) {
        for (at = iRomSize - FE_TAIL; at < iRomSize; at += half) {
            TInt pos = at;
            f.Seek(ESeekStart, pos);
            if (!ReadAll(f, tmp, half) || !fe_blank(tmp, half)) blank = 0;
        }
        at = 0;
        f.Seek(ESeekStart, at);
        if (ReadAll(f, tmp, FE_HEAD)) {
            iRomCap = fe_rombuf(tmp, iRomSize, blank);
            err = iRomCap > FE_ROMMAX ? KErrCorrupt : iChunk.CreateLocal(Need(aRam), Need(aRam));
            if (err == KErrNone) {
                iRam = iChunk.Base();
                at = 0;
                f.Seek(ESeekStart, at);
                if (!ReadAll(f, iRam + aRam, iRomSize) || fe_init(iRam, aRam, iRam + aRam, iRomSize, iRomCap, iSize.iWidth)) err = KErrCorrupt;
            } else err = KErrNoMemory;
        }
    }
    f.Close();
    if (err == KErrNone) {
        iRamSize = aRam;
        SetClock();
    }
    return err;
}

// PALM.RAM 裡的 Palm 記憶體大小，沒有或看不懂時 0 / size of the Palm memory in PALM.RAM, or 0
TInt CPalm::SavedSize()
{
    TFileName name;
    Name(KRam, name);
    RFile f;
    TInt size = 0;
    if (f.Open(iFs, name, EFileRead) != KErrNone) return 0;
    FeState s;
    if (ReadAll(f, (TUint8*)&s, sizeof(s))) size = fe_state_size(&s);
    f.Close();
    return size;
}

void CPalm::ReadIni()
{
    TFileName name;
    Name(KIni, name);
    iWant = 0;
    RFile f;
    if (f.Open(iFs, name, EFileRead | EFileShareReadersOnly) != KErrNone) return;
    TUint8 text[64];
    TPtr8 p(text, 0, sizeof(text));
    if (f.Read(p) == KErrNone) {
        for (TInt i = 0; i + 4 < p.Length(); i++) {     // "RAM=n"
            if ((text[i] | 32) != 'r' || (text[i + 1] | 32) != 'a' || (text[i + 2] | 32) != 'm' || text[i + 3] != '=') continue;
            TInt n = text[i + 4] - '0';
            if ((n == 2 || n == 4 || n == 8) && (i + 5 == p.Length() || text[i + 5] < '0' || text[i + 5] > '9')) iWant = n << 20;
            break;
        }
    }
    f.Close();
}

void CPalm::WriteIni()
{
    TFileName name;
    Name(KIni, name);
    RFile f;
    if (f.Replace(iFs, name, EFileWrite) != KErrNone) return;
    TUint8 text[8] = { 'R', 'A', 'M', '=', 0, 13, 10, 0 };
    text[4] = (TUint8)('0' + (iWant >> 20));
    WriteAll(f, text, 7);
    f.Close();
}

// Ctrl+M：2 -> 4 -> 8 -> 2，下次啟動生效 / takes effect at the next start
void CPalm::NextSize()
{
    TInt now = iWant ? iWant : iRamSize;
    iWant = now >= FE_RAMMAX ? FE_RAMMIN : now << 1;
    WriteIni();
    TMemoryInfoV1Buf info;
    TInt room = KMaxTInt;
    if (UserHal::MemoryInfo(info) == KErrNone) room = info().iFreeRamInBytes + Need(iRamSize);
    iMsg.Copy(_L("Palm memory: "));
    iMsg.AppendNum(iWant >> 20);
    if (iWant == iRamSize) iMsg.Append(_L(" MB (as now)"));
    else if (room < Need(iWant) + KSpare) iMsg.Append(_L(" MB next time, but EPOC is short of memory"));
    else iMsg.Append(_L(" MB from the next start"));
    User::InfoPrint(iMsg);
}

// 啟動：決定大小，需要時搬移資料 / start up: settle the size and move the data when it changes
TBool CPalm::Boot()
{
    ReadIni();
    TInt have = SavedSize();
    TInt size = have ? have : iWant ? iWant : FE_RAMMIN;
    TInt err = Start(size);
    while (err == KErrNoMemory && !have && size > FE_RAMMIN) {      // 沒有舊資料，可以用小一點的 / nothing to lose yet
        size >>= 1;
        Tell(_L("Not enough memory, trying a smaller Palm"), 1500);
        err = Start(size);
    }
    if (err != KErrNone) {
        User::InfoPrint(err == KErrNotFound ? _L("PALM.ROM not found beside EPOSEC.EXE")
                        : err == KErrNoMemory ? _L("Not enough memory: close some programs")
                        : _L("PALM.ROM is not a usable Palm ROM"));
        return EFalse;
    }
    TInt w, h;
    fe_screen(&w, &h);
    if (iBmp->Create(TSize(w, h), EGray16) != KErrNone) return EFalse;
    TBool loaded = Load();
    if (!iWant || iWant == iRamSize) return ETrue;
    if (!loaded) {                                  // 沒有可搬的資料 / nothing to move
        if (have && Start(iWant) != KErrNone) return Start(size) == KErrNone;
        return ETrue;
    }
    if (Move(have, iWant)) return ETrue;
    // 搬不成：PALM.RAM 沒動過，用原來的大小繼續 / it failed: PALM.RAM is untouched, go on with the old size
    iWant = have;
    WriteIni();
    if (Start(have) != KErrNone) { Tell(_L("Cannot restart: run EPOSEC again"), 3000); return EFalse; }
    Load();
    return ETrue;
}

// 換記憶體大小：Palm OS 會把大小不同的儲存區清掉，所以先匯出每個資料庫，再裝進新的機器
// Palm OS wipes a store of another size, so every database is exported and installed in the new machine
TBool CPalm::Move(TInt aFrom, TInt aTo)
{
    TInt big = Max(aFrom, aTo);
    iChunk.Close();                                 // 先確認放得下，免得白跑 / make sure it will fit first
    TInt err = iChunk.CreateLocal(Need(big) + KSpare, Need(big) + KSpare);
    iChunk.Close();
    if (err != KErrNone) { Tell(_L("Not enough memory for the new Palm size"), 3000); return EFalse; }
    if (Start(aFrom) != KErrNone || !Load()) return EFalse;
    TFileName move, name, old;
    Name(KMove, move);
    Name(KRam, name);
    Name(KOld, old);
    User::InfoPrint(_L("New memory size: copying Palm data out..."));
    TBool ok = Export();
    if (!ok) Tell(_L("Could not copy all data: size not changed"), 3000);
    if (ok) {
        ok = Start(aTo) == KErrNone;
        if (ok) {
            User::InfoPrint(_L("Copying Palm data in..."));
            ok = Import();
        }
        if (!ok) Tell(_L("Data does not fit: size not changed"), 3000);
    }
    iFs.Delete(move);
    if (!ok) return EFalse;
    fe_reset();                                     // 讓搬來的設定生效 / so the settings take effect
    fe_state_apply(&iState, NULL, HostDay());       // 日期 / the date
    // 舊檔改名留著；新檔寫不成就換回來 / keep the old file, and put it back if the new one cannot be written
    if (iFs.Replace(name, old) != KErrNone) return EFalse;
    iRunning = iChanged = ETrue;
    if (!Save()) {
        iFs.Replace(old, name);
        return EFalse;
    }
    User::InfoPrint(_L("Done. Old memory kept as PALM.OLD"));
    return ETrue;
}

// 把匯出緩衝區寫進檔案 / writes the export buffer to the file
TBool CPalm::Flush()
{
    if (iOutUsed && !WriteAll(iOut, (TUint8*)TheSnap, iOutUsed)) iOutBad = ETrue;
    iOutUsed = 0;
    return !iOutBad;
}

// 檔案格式：每個資料庫前面是 4 bytes 長度，最後是 0 / each database after its 4-byte length, then 0
// fe_export 每次送來一段資料，或通知一個資料庫結束。長度事先不知道，所以先佔位，結束時再回頭填
// fe_export passes a piece of data or the end of a database. The length is not known beforehand, so a
// placeholder is written and filled in at the end.
int CPalm::Sink(void* aSelf, int aKind, const unsigned char* aData, unsigned int aLength)
{
    CPalm* self = (CPalm*)aSelf;
    if (aKind == 0) {
        if (self->iOutUsed + (TInt)aLength > FE_EXT && !self->Flush()) return 1;
        Mem::Copy((TUint8*)TheSnap + self->iOutUsed, aData, aLength);
        self->iOutUsed += aLength;
        self->iOutPos += aLength;
        return 0;
    }
    if (aLength) self->iOutBad = ETrue;             // Palm OS 匯出失敗 / Palm OS could not export it
    if (!self->Flush()) return 1;
    TInt len = self->iOutPos - self->iOutStart - 4, at = self->iOutStart;
    self->iOut.Seek(ESeekStart, at);
    if (!self->WriteAll(self->iOut, (TUint8*)&len, 4)) self->iOutBad = ETrue;
    self->iOutStart = at = self->iOutPos;
    self->iOut.Seek(ESeekStart, at);
    len = 0;
    if (!self->WriteAll(self->iOut, (TUint8*)&len, 4)) self->iOutBad = ETrue;
    self->iOutPos += 4;
    self->iOutCount++;
    return self->iOutBad;
}

// 全部資料庫寫進 PALM.DBS / writes every database to PALM.DBS
TBool CPalm::Export()
{
    TFileName name;
    Name(KMove, name);
    if (iOut.Replace(iFs, name, EFileWrite) != KErrNone) return EFalse;
    TInt zero = 0;
    iOutStart = 0;
    iOutPos = 4;
    iOutUsed = iOutCount = 0;
    iOutBad = !WriteAll(iOut, (TUint8*)&zero, 4);
    TBool ok = !iOutBad && fe_export(Sink, this, Tick, this) == 0 && !iOutBad && iOutCount && iOut.Flush() == KErrNone;
    iOut.Close();
    return ok;
}

// 把 PALM.DBS 的資料庫逐一裝進新機器；有任何一個裝不下就算失敗
// Installs the databases in PALM.DBS one by one; a single one that does not fit counts as failure.
TBool CPalm::Import()
{
    TFileName name;
    Name(KMove, name);
    RFile f;
    if (f.Open(iFs, name, EFileRead) != KErrNone) return EFalse;
    TBool ok = ETrue;
    TInt count = 0;
    while (ok) {
        TInt len = 0;
        if (!ReadAll(f, (TUint8*)&len, 4) || len < 0 || len > FE_RAMMAX) { ok = EFalse; break; }
        if (!len) break;
        RChunk mem;
        if (mem.CreateLocal(len + 0x1000, len + 0x1000) != KErrNone) { ok = EFalse; break; }
        ok = ReadAll(f, mem.Base(), len);
        if (ok && !fe_import_skip(mem.Base())) {
            iMsg.Copy(_L("Copying in "));
            iMsg.AppendNum(++count);
            iMsg.Append(_L(" of "));
            iMsg.AppendNum(iOutCount);
            User::InfoPrint(iMsg);
            TInt r = fe_install(mem.Base(), len, Tick, this);
            // 使用中的是新機器自己建的系統資料庫 / the ones in use are system databases of the new machine
            if (r != INST_OK && r != INST_NEEDRESET && r != INST_INUSE) ok = EFalse;
        }
        mem.Close();
    }
    f.Close();
    return ok;
}

// 載入 PALM.RAM；大小必須與目前相同 / load PALM.RAM, which must be of the current size
TBool CPalm::Load()
{
    TFileName name, bak;
    Name(KRam, name);
    RFile f;
    TInt err = f.Open(iFs, name, EFileRead);
    TBool loaded = EFalse, resumed = EFalse;
    if (err == KErrNone) {
        if (ReadAll(f, (TUint8*)&iState, sizeof(iState)) && (TInt)fe_state_check(&iState) == iRamSize) {
            loaded = ReadAll(f, iRam, iRamSize);
            if (loaded) {
                TBool snap = ReadAll(f, (TUint8*)TheSnap, FE_EXT);
                resumed = fe_state_apply(&iState, snap ? TheSnap : NULL, HostDay());
            } else Mem::FillZ(iRam, iRamSize);      // 讀到一半 / a partial read
        }
        f.Close();
    }
    if (!loaded && err != KErrNotFound) {           // 別的 ROM 的或壞掉的檔案先留下 / keep what we cannot use
        Name(KBak, bak);
        iFs.Replace(name, bak);
        User::InfoPrint(_L("PALM.RAM does not fit, kept as PALM.BAK"));
    } else if (!resumed)
        User::InfoPrint(_L("Booting Palm OS..."));
    return loaded;
}

// 先寫新檔再換名，寫到一半出事時舊檔還在 / write a new file and rename, so a failure keeps the old one
TBool CPalm::Save()
{
    if (!iRunning || !iChanged) return ETrue;
    User::InfoPrint(_L("Saving PALM.RAM..."));
    iKeys = 0;
    iPen = EFalse;
    fe_settle();
    FeState s;
    fe_state_fill(&s, HostDay());
    fe_snapshot(TheSnap);
    TFileName tmp, name;
    Name(KNew, tmp);
    Name(KRam, name);
    RFile f;
    TBool ok = f.Replace(iFs, tmp, EFileWrite) == KErrNone;
    if (ok) {
        ok = WriteAll(f, (const TUint8*)&s, sizeof(s)) && WriteAll(f, iRam, iRamSize)
             && WriteAll(f, (const TUint8*)TheSnap, FE_EXT) && f.Flush() == KErrNone;
        f.Close();
    }
    if (ok) ok = iFs.Replace(tmp, name) == KErrNone;
    if (ok) {
        iChanged = EFalse;
        User::InfoPrint(_L("Saved"));
    } else {
        iFs.Delete(tmp);
        User::InfoPrint(_L("SAVE FAILED: check disk space"));
        User::After(3000000);
    }
    return ok;
}

// 訊息加檔名，太長就截斷 / message plus file name, cut to fit
void CPalm::Say(const TDesC& aText, const TDesC& aFile)
{
    iMsg.Copy(aText);
    iMsg.Append(aFile.Left(Min(aFile.Length(), iMsg.MaxLength() - iMsg.Length())));
    User::InfoPrint(iMsg);
}

// 安裝期間更新畫面用的回呼 / callback that keeps the screen alive while installing
void CPalm::Tick(void* aSelf) { ((CPalm*)aSelf)->Render(); }

// 傳回 INST_*，或 -100 讀不到檔案、-101 記憶體不足。多配置一些，因為安裝時檔案可能要加長 2 bytes
// Returns INST_*, or -100 when the file cannot be read, -101 when out of memory. A little extra is
// allocated because installing may lengthen the file by 2 bytes.
TInt CPalm::InstallOne(const TDesC& aFile, TInt aSize)
{
    RFile f;
    if (f.Open(iFs, aFile, EFileRead | EFileShareReadersOnly) != KErrNone) return -100;
    RChunk mem;
    TInt res = -101;
    if (mem.CreateLocal(aSize + 0x1000, aSize + 0x1000) == KErrNone) {
        res = -100;
        if (ReadAll(f, mem.Base(), aSize)) res = fe_install(mem.Base(), aSize, Tick, this);
        mem.Close();
    }
    f.Close();
    return res;
}

// 裝不成的檔案留在原處；裝好的要等 PALM.RAM 存檔成功才移走，當機也不會漏裝
// Failed files stay where they are; installed ones move only after PALM.RAM is safely saved
void CPalm::InstallAll()
{
    TInt slash = iExe.LocateReverse('\\') + 1;
    if (slash + KInstall().Length() + 5 > KMaxFileName) return;
    iFrom.Copy(iExe.Left(slash));
    iFrom.Append(KInstall);
    TInt base = iFrom.Length();
    CDir* list = NULL;
    if (iFs.GetDir(iFrom, KEntryAttNormal, ESortByName, list) != KErrNone || !list) return;
    TInt n = Min(list->Count(), KMaxFiles), good = 0, reset = 0, i;
    for (i = 0; i < n; i++) {
        const TEntry& e = (*list)[i];
        iDone[i] = EFalse;
        TPtrC ext = e.iName.Right(Min(4, e.iName.Length()));
        if (ext.CompareF(_L(".PRC")) && ext.CompareF(_L(".PDB")) && ext.CompareF(_L(".PQA"))) continue;
        if (base + e.iName.Length() + KDone().Length() > KMaxFileName) continue;
        if (e.iSize > KMaxInstall) { Say(_L("Too large: "), e.iName); User::After(2000000); continue; }
        Say(_L("Installing "), e.iName);
        iFrom.SetLength(base);
        iFrom.Append(e.iName);
        TInt r = InstallOne(iFrom, e.iSize);
        iChanged = ETrue;
        if (r == INST_OK || r == INST_NEEDRESET) {
            iDone[i] = ETrue;
            good++;
            if (r == INST_NEEDRESET) reset++;
            continue;
        }
        if (r == INST_BADFILE) Say(_L("Not a Palm file: "), e.iName);
        else if (r == INST_NOSPACE) Say(_L("Palm memory full: "), e.iName);
        else if (r == INST_INUSE) Say(_L("In use, leave it first: "), e.iName);
        else if (r == -101) Say(_L("Not enough EPOC memory: "), e.iName);
        else Say(_L("Install failed: "), e.iName);
        User::After(2000000);
    }
    if (good) {
        fe_install_done(Tick, this);
        if (Save()) {
            iFrom.SetLength(base);
            iTo.Copy(iFrom);
            iTo.Append(KDone);
            iFs.MkDirAll(iTo);
            TInt done = iTo.Length();
            for (i = 0; i < n; i++) if (iDone[i]) {
                iFrom.SetLength(base);
                iFrom.Append((*list)[i].iName);
                iTo.SetLength(done);
                iTo.Append((*list)[i].iName);
                iFs.Replace(iFrom, iTo);
            }
            User::InfoPrint(reset ? _L("Installed. Press Ctrl+R to finish") : _L("Installed"));
        }
    }
    delete list;
}

// 只更新有變的矩形。16 灰階是每 byte 兩點，所以左右邊界要對齊偶數
// Updates only the rectangle that changed. With two pixels per byte, its sides are aligned to even x.
void CPalm::Render()
{
    TInt x0, y0, x1, y1, w, h;
    if (!fe_render(&x0, &y0, &x1, &y1)) return;
    const TUint8* s = fe_screen(&w, &h);
    x0 &= ~1;
    x1 = (x1 + 1) & ~1;
    TInt pitch = CFbsBitmap::ScanLineLength(w, EGray16);
    TBitmapUtil lock(iBmp);                        // 存取期間鎖住點陣圖堆積 / lock the bitmap heap
    lock.Begin(TPoint(0, 0));
    TUint8* d = (TUint8*)iBmp->DataAddress();
    for (TInt y = y0; y < y1; y++) {
        const TUint8* from = s + y * w;
        TUint8* to = d + y * pitch;
        for (TInt x = x0; x < x1; x += 2)           // 左邊的點在低 4 位元，0 是黑 / left pixel low, 0 is black
            to[x >> 1] = (TUint8)((15 - from[x]) | ((15 - from[x + 1]) << 4));
    }
    lock.End();
    iGc->Activate(iWin);
    iGc->BitBlt(TPoint(x0, y0), iBmp, TRect(x0, y0, x1, y1));
    iGc->Deactivate();
    iWs.Flush();
}

// 處理一個已完成的事件，再要下一個 / handle one completed event and ask for the next
void CPalm::Handle()
{
    TWsEvent ev;
    iWs.GetEvent(ev);
    // 用事件本身的時間，而不是處理時的時間，筆畫的節奏才正確
    // Use the time stamp of the event, not the time of handling, to keep the rhythm of a stroke.
    TUint t = ev.Time().Int64().Low() / 1000;
    TInt type = ev.Type();
    if (type == EEventPointer) {
        TPointerEvent& p = *ev.Pointer();
        if (p.iType == TPointerEvent::EButton1Down) iPen = ETrue;
        if (iPen && (p.iType == TPointerEvent::EButton1Down || p.iType == TPointerEvent::EDrag
                     || p.iType == TPointerEvent::EButton1Up)) {
            if (p.iType == TPointerEvent::EButton1Up) iPen = EFalse;
            fe_pen(iPen, p.iPosition.iX, p.iPosition.iY, t);
            iChanged = ETrue;
        }
    } else if (type == EEventKeyDown || type == EEventKeyUp) {
        TInt scan = ev.Key()->iScanCode;
        TUint bit = 0;
        if (scan >= '1' && scan <= '4') bit = 1 << (scan - '1');
        else if (scan == EStdKeyUpArrow) bit = 0x10;
        else if (scan == EStdKeyDownArrow) bit = 0x20;
        else if (scan == EStdKeySpace) bit = 0x40;
        // 記下目前按住的全部按鍵，因為 Palm 的按鍵可以同時按 / track all keys held, as Palm buttons can be combined
        if (bit) {
            if (type == EEventKeyDown) iKeys |= bit; else iKeys &= ~bit;
            fe_keys(iKeys, t);
            iChanged = ETrue;
        }
        if (scan == 'M' && type == EEventKeyDown && (ev.Key()->iModifiers & EModifierCtrl)) NextSize();
        // 放開時才離開，免得放開鍵的事件跑到下一個程式 / on release, so that the key-up does not reach the next program
        if (scan == EStdKeyEscape && type == EEventKeyUp) iQuit = ETrue;
    } else if (type == EEventKey) {
        if (ev.Key()->iCode == 18) { fe_reset(); iKeys = 0; iPen = EFalse; iChanged = ETrue; }   // Ctrl+R
    } else if (type == EEventFocusLost)
        Save();
    else if (type == EEventFocusGained)
        iScan = ETrue;
    iWs.EventReady(&iEvent);
    iWs.Flush();
}

// 處理目前已到達的所有事件，不等待 / handles every event that has arrived, without waiting
void CPalm::Events()
{
    iWs.GetFocusWindowGroup();                      // 一次往返，讓排著的事件送到 / a round trip lets queued events arrive
    while (iEvent != KRequestPending && !iQuit) {
        User::WaitForRequest(iEvent);
        Handle();
        iWs.GetFocusWindowGroup();
    }
}

// 模擬超前實際時間時睡覺，有事件就醒 / sleep while ahead of real time, wake on an event
void CPalm::Wait(TInt aMillis)
{
    TRequestStatus timer;
    iTimer.After(timer, TTimeIntervalMicroSeconds32(aMillis * 1000));
    User::WaitForRequest(iEvent, timer);
    if (timer == KRequestPending) {                 // 剛才收掉的是事件的訊號 / that signal was the event's
        iTimer.Cancel();
        User::WaitForRequest(timer);
        Handle();
    }
}

// 主迴圈：跑 20 ms 模擬時間、更新畫面、處理事件，並和實際時間比較。真機比 Palm 慢時就一直跑；
// Palm 閒置而超前時就睡一下，省電也讓其他程式有機會執行
// Main loop: emulate 20 ms, refresh, handle events, then compare with real time. When the host is the
// slower one it never waits; when the Palm idles and gets ahead it sleeps, which saves power and lets
// other programs run.
void CPalm::Run()
{
    if (!Boot()) { User::After(4000000); return; }
    SetClock();
    iRunning = ETrue;
    iChanged = ETrue;
    iScan = ETrue;
    iWs.EventReady(&iEvent);
    iWs.Flush();
    TUint base = User::TickCount();
    TInt emu = 0;
    while (!iQuit) {
        fe_step(KStep);
        emu += KStep;
        Render();
        Events();
        if (iScan && !iQuit) { iScan = EFalse; iKeys = 0; iPen = EFalse; InstallAll(); }
        TBool asleep = fe_asleep();
        if (asleep && !iAsleep) User::InfoPrint(_L("Palm is off: Space or 1-4"));
        iAsleep = asleep;
        TUint now = User::TickCount();
        TInt real = (TInt)(now - base) * 125 / 8;   // 每秒 64 次 / 64 ticks a second
        if (real - emu > 100 || emu - real > 1000 || emu > 60000) {     // 落後就不追 / do not catch up
            base = now;
            emu = 0;
        } else if (emu - real > 30 && !fe_busy() && !iQuit)
            Wait(Min(emu - real, 200));
    }
    Save();
}

// EPOC 的慣例：會離開（leave）的程式碼要在清除堆疊與 TRAPD 裡執行
// EPOC convention: code that may leave runs with a cleanup stack and inside TRAPD.
LOCAL_C void MainL()
{
    CPalm* app = new(ELeave) CPalm;
    CleanupStack::PushL(app);
    app->ConstructL();
    app->Run();
    CleanupStack::PopAndDestroy();
}

GLDEF_C TInt E32Main()
{
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, MainL());
    if (err) User::InfoPrint(_L("EPOSEC failed to start"));
    delete cleanup;
    return err;
}
