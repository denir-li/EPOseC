// SPDX-License-Identifier: GPL-2.0-or-later
// ==========================================================================
// PalmSpd.cpp - PALMSPD.EXE：在 5mx、Revo、MC218 (ER5) 上量 EPOseC 核心的速度
//               measures the EPOseC core on a 5mx, Revo or MC218 (ER5)
//
// 結果顯示在螢幕，也逐行寫進同目錄的 PALMSPD.TXT（寫不進去就寫 C:\PALMSPD.TXT）。
// 同目錄有 PALM.ROM 時，另外開機跑真正的 Palm OS。Esc 中止，跑完按任意鍵結束。
// Results go to the screen and, line by line, to PALMSPD.TXT beside the program (or to C:\).
// With PALM.ROM beside it, real Palm OS is booted as well.  Esc stops; any key exits at the end.
// ==========================================================================
#include <e32std.h>
#include <e32base.h>
#include <e32keys.h>
#include <f32file.h>
#include <w32std.h>
#include <gdi.h>
#include <fbs.h>
#include "spdcore.h"

// 螢幕保留的行數、Palm 畫面的邊長 / lines kept on screen, side of the Palm screen
const TInt KLines = 22;
const TInt KLcd = 160;

// 外殼：視窗、輸出、鍵盤。量測本身在 spdcore.c / the shell: window, output, keyboard; the measuring is in spdcore.c
class CSpd : public CBase {
public:
    ~CSpd();
    void ConstructL();
    void RunL();
    void Line(const TDesC& aText);
    void Lcd(const TUint8* aLcd);
    TBool Poll();
private:
    void Draw();
    void WaitKey();
    TInt LoadRom(TUint8* aTo);
    RFs iFs;
    RFile iOut;
    TBool iHaveOut;
    TFileName iExe;
    RWsSession iWs;
    CWsScreenDevice* iDev;
    CWindowGc* iGc;
    RWindowGroup iWg;
    RBackedUpWindow iWin;
    CFont* iFont;
    CFbsBitmap* iBmp;
    TBool iShowLcd;
    TSize iSize;
    TBuf<100> iText[KLines];
    TInt iCount;
    RChunk iChunk;
    TRequestStatus iKey;
    TBool iWaiting, iStop;
};

static CSpd* TheApp;        // EXE 可以有可寫資料 / an EXE may have writable data

// spdcore.c 需要的四個函式 / the four functions spdcore.c asks for
extern "C" unsigned int spd_ticks(void) { return User::TickCount(); }
extern "C" void spd_line(const char* aText) { TheApp->Line(TPtrC8((const TUint8*)aText)); }
extern "C" void spd_screen(const unsigned char* aLcd) { TheApp->Lcd(aLcd); }
extern "C" int spd_poll(void) { return TheApp->Poll(); }

void CSpd::ConstructL()
{
    User::LeaveIfError(iFs.Connect());
    iExe = RProcess().FileName();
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
    iWin.Activate();
    iBmp = new(ELeave) CFbsBitmap;
    User::LeaveIfError(iBmp->Create(TSize(KLcd, KLcd), EGray16));
    TFontSpec spec(_L("Courier"), 8);
    User::LeaveIfError(iDev->GetNearestFontInPixels(iFont, spec));

    TParse p;
    p.Set(_L("PALMSPD.TXT"), &iExe, NULL);
    TInt err = iOut.Replace(iFs, p.FullName(), EFileWrite);
    if (err != KErrNone) err = iOut.Replace(iFs, _L("C:\\PALMSPD.TXT"), EFileWrite);
    iHaveOut = err == KErrNone;
}

CSpd::~CSpd()
{
    if (iHaveOut) iOut.Close();
    iChunk.Close();
    if (iFont) iDev->ReleaseFont(iFont);
    delete iBmp;
    delete iGc;
    iWin.Close();
    iWg.Close();
    delete iDev;
    iWs.Close();
    iFs.Close();
}

// 重畫最後幾行文字，右邊放 Palm 畫面 / redraws the last lines of text, with the Palm screen on the right
void CSpd::Draw()
{
    iGc->Activate(iWin);
    iGc->SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc->SetBrushColor(KRgbWhite);
    iGc->Clear();
    iGc->SetBrushStyle(CGraphicsContext::ENullBrush);
    iGc->UseFont(iFont);
    TInt h = iFont->HeightInPixels() + 2, max = Min((iSize.iHeight - 4) / h, KLines);
    TInt from = Max(iCount - max, 0);
    for (TInt i = from; i < iCount; i++)
        iGc->DrawText(iText[i % KLines], TPoint(4, (i - from + 1) * h));
    iGc->DiscardFont();
    if (iShowLcd) {
        TPoint at(iSize.iWidth - KLcd - 4, (iSize.iHeight - KLcd) / 2);
        iGc->BitBlt(at, iBmp);
        iGc->DrawRect(TRect(at - TPoint(1, 1), TSize(KLcd + 2, KLcd + 2)));
    }
    iGc->Deactivate();
    iWs.Flush();
}

// 輸出一行到螢幕和檔案 / one line to the screen and the file
void CSpd::Line(const TDesC& aText)
{
    iText[iCount % KLines] = aText.Left(Min(aText.Length(), 100));
    iCount++;
    if (iHaveOut) {
        iOut.Write(aText);
        iOut.Write(_L("\r\n"));
        iOut.Flush();                           // 當機時也留得住前面的結果 / survives a crash
    }
    Draw();
}

void CSpd::Lcd(const TUint8* aLcd)
{
    // EGray16：每 byte 兩點，左邊的在低 4 位元，0 是黑 / left pixel in the low nibble, 0 is black
    TInt pitch = CFbsBitmap::ScanLineLength(KLcd, EGray16);
    TUint8* d = (TUint8*)iBmp->DataAddress();
    for (TInt y = 0; y < KLcd; y++, d += pitch)
        for (TInt x = 0; x < KLcd; x += 2, aLcd += 2)
            d[x >> 1] = (TUint8)((15 - aLcd[0]) | ((15 - aLcd[1]) << 4));
    iShowLcd = ETrue;
    Draw();
}

// 看有沒有按 Esc，不等待 / checks for Esc without waiting
TBool CSpd::Poll()
{
    if (!iWaiting) { iWs.EventReady(&iKey); iWs.Flush(); iWaiting = ETrue; }
    while (iKey != KRequestPending) {
        TWsEvent ev;
        User::WaitForRequest(iKey);
        iWs.GetEvent(ev);
        if (ev.Type() == EEventKey && ev.Key()->iCode == EKeyEscape) iStop = ETrue;
        iWs.EventReady(&iKey);
        iWs.Flush();
    }
    return iStop;
}

void CSpd::WaitKey()
{
    for (;;) {
        TWsEvent ev;
        if (!iWaiting) { iWs.EventReady(&iKey); iWs.Flush(); }
        User::WaitForRequest(iKey);
        iWaiting = EFalse;
        iWs.GetEvent(ev);
        if (ev.Type() == EEventKey) break;
    }
}

// 傳回長度，沒有檔案時 0 / the length, or 0 when there is no file
TInt CSpd::LoadRom(TUint8* aTo)
{
    TParse p;
    p.Set(_L("PALM.ROM"), &iExe, NULL);
    RFile f;
    if (f.Open(iFs, p.FullName(), EFileRead | EFileShareReadersOnly) != KErrNone) return 0;
    TInt size = 0, at = 0;
    f.Size(size);
    if (size > SPD_BUF / 2) size = 0;           // 另外，挪位後也不能超過 2 MB / and it must still fit once moved
    while (at < size) {
        TPtr8 part(aTo + at, 0, Min(size - at, 0x4000));
        if (f.Read(part) != KErrNone || !part.Length()) break;
        at += part.Length();
    }
    f.Close();
    return at == size ? size : 0;
}

// 依序量硬體、合成測試、真正的 Palm OS / hardware, then synthetic tests, then real Palm OS
void CSpd::RunL()
{
    Line(_L("PALMSPD 1  EPOseC speed test   (Esc: stop)"));
    TInt err = iChunk.CreateLocal(SPD_BUF, SPD_BUF);
    if (err != KErrNone) {
        Line(_L("Not enough memory: 4 MB needed. Close some programs."));
        WaitKey();
        return;
    }
    TUint8* buf = iChunk.Base();
    Mem::FillZ(buf, SPD_BUF);
    if (!Poll()) spd_hardware(buf);
    if (!Poll()) spd_synthetic(buf);
    if (!Poll()) {
        TInt rom = LoadRom(buf + SPD_BUF / 2);
        if (rom) spd_palmos(buf, rom);
        else Line(_L("No PALM.ROM (max 2 MB): Palm OS test skipped"));
    }
    Line(_L("Done. Results: PALMSPD.TXT.  Press a key."));
    WaitKey();
}

LOCAL_C void MainL()
{
    TheApp = new(ELeave) CSpd;
    CleanupStack::PushL(TheApp);
    TheApp->ConstructL();
    TheApp->RunL();
    CleanupStack::PopAndDestroy();
}

GLDEF_C TInt E32Main()
{
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, MainL());
    if (err) User::InfoPrint(_L("PALMSPD failed to start"));
    delete cleanup;
    return err;
}
