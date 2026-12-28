// SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
// ==========================================================================
// DimeJoin.cpp - 把分段傳進來的檔案接回去 / join files that were transferred in parts (ER3/4/5)
//
// 序列埠傳大檔容易中斷，所以在電腦上切成 NAME.000、NAME.001……分段傳。這個程式在自己所在的
// 目錄找 *.000，把同名的各段依序接成 NAME，接好後刪掉分段，最後用 InfoPrint 顯示接了幾個檔。
// Large files are split on the PC into NAME.000, NAME.001, ... for the serial link. This program looks
// for *.000 in its own directory, concatenates the parts into NAME, deletes the parts and reports.
// 也會處理同一磁碟的 \System\Fep\（System 畫面看不到那個隱藏目錄，所以可以從根目錄執行）。
// It also handles \System\Fep\ on the same drive (hidden in the System screen, so it can run from the root).
//   split -b 262144 -d -a 3 PHRASE.DTB PHRASE.DTB.     （電腦上切檔 / split on the PC）
// ==========================================================================
#include <e32base.h>
#include <f32file.h>

LOCAL_C void AppendPart(TDes& aName, TInt aPart) // 「.NNN」；在 ER3 上用 AppendNumFixedWidth 會 KERN-EXEC 3 / AppendNumFixedWidth crashed (KERN-EXEC 3) on ER3
{
    aName.Append('.');
    aName.Append(TChar('0' + aPart / 100 % 10));
    aName.Append(TChar('0' + aPart / 10 % 10));
    aName.Append(TChar('0' + aPart % 10));
}

// 把 aBase 的各段依序接成一個檔，接好才刪分段 / join the parts of aBase in order, deleting them only when done
LOCAL_C TInt JoinL(RFs& aFs, const TDesC& aDir, const TDesC& aBase)
{
    TFileName out(aDir);
    out.Append(aBase);
    RFile dst;
    User::LeaveIfError(dst.Replace(aFs, out, EFileWrite));
    CleanupClosePushL(dst);
    HBufC8* buf = HBufC8::NewLC(16384);
    TPtr8 p = buf->Des();
    TInt part = 0;
    for (;; part++) {
        TFileName in(out);
        AppendPart(in, part);
        RFile src;
        if (src.Open(aFs, in, EFileRead) != KErrNone) break;
        for (;;) {
            src.Read(p);
            if (!p.Length()) break;
            User::LeaveIfError(dst.Write(p));
        }
        src.Close();
    }
    CleanupStack::PopAndDestroy();              // buf
    CleanupStack::PopAndDestroy();              // dst
    for (TInt k = 0; k < part; k++) {           // 接好才刪分段 / delete the parts only after joining
        TFileName in(out);
        AppendPart(in, k);
        aFs.Delete(in);
    }
    return part;
}

// 掃描兩個目錄的 *.000 / look for *.000 in both directories
LOCAL_C void MainL()
{
    RFs fs;
    User::LeaveIfError(fs.Connect());
    CleanupClosePushL(fs);
    TParse parse;
    parse.Set(RProcess().FileName(), NULL, NULL);
    TFileName dirs[2];
    dirs[0] = parse.DriveAndPath();
    dirs[1] = parse.Drive();
    dirs[1].Append(_L("\\System\\Fep\\"));
    TInt files = 0;
    for (TInt d = 0; d < 2; d++) {
        if (d == 1 && dirs[1].CompareF(dirs[0]) == 0) break;
        TFileName pat(dirs[d]);
        pat.Append(_L("*.000"));
        CDir* list = NULL;
        if (fs.GetDir(pat, KEntryAttNormal, ESortByName, list) != KErrNone) continue;
        CleanupStack::PushL(list);
        for (TInt i = 0; i < list->Count(); i++) {
            TPtrC name = (*list)[i].iName;
            if (JoinL(fs, dirs[d], name.Left(name.Length() - 4)) > 0) files++;
        }
        CleanupStack::PopAndDestroy();      // list
    }
    CleanupStack::PopAndDestroy();              // fs
    TBuf<32> msg(_L("joined "));
    msg.AppendNum(files);
    User::InfoPrint(msg);
}

GLDEF_C TInt E32Main()
{
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, MainL());
    if (err != KErrNone) {
        TBuf<32> msg(_L("join error "));
        msg.AppendNum(err);
        User::InfoPrint(msg);
    }
    delete cleanup;
    return err;
}
