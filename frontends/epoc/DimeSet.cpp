// SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
// ==========================================================================
// DimeSet.cpp - 把 dime 設成系統的 FEP / select dime as the system FEP (ER5)
//
// ER5 把目前的 FEP 檔名存在系統設定（CDictionaryFileStore::SystemL）的串流
// 0x10001482 裡。這個小程式直接寫入：
// ER5 keeps the FEP's file name in stream 0x10001482 of the system settings; this program writes it:
//   DIMESET.EXE          設成 DIME.FEP / install
//   DIMESET.EXE off      清空（不用 FEP）/ uninstall
// 寫完後發出「FEP 已更換」的廣播，已經開著的程式會馬上重新載入。
// 這一步不能省：內建程式開機時就預先載入了，點圖示只是切到前景，不會再讀設定。
// It then sends the "FEP changed" broadcast, so running
// programs reload at once. This matters: the built-in programs are started at boot
// and tapping their icon only brings them forward, without reading the setting again.
// ==========================================================================
#include <e32base.h>
#include <f32file.h>
#include <s32file.h>
#include <brdcst.h>

const TInt KFepNameStreamUid8 = 0x10001482;     // 窄字元版 / narrow builds
const TInt KFepChangedUid = 0x10001566;         // CCoeFepTracker::EBroadcastUid：FEP 已更換 / FEP changed

// 寫入設定並廣播 / write the setting and broadcast it
LOCAL_C void SetL()
{
    TCommand cmd = RProcess().CommandLine();
    cmd.LowerCase();
    RFs fs;
    User::LeaveIfError(fs.Connect());
    CleanupClosePushL(fs);
    CDictionaryStore* store = CDictionaryFileStore::SystemLC(fs);
    RDictionaryWriteStream stream;
    stream.AssignLC(*store, TUid::Uid(KFepNameStreamUid8));
    if (cmd.Find(_L("off")) >= 0) stream << KNullDesC;
    else stream << _L("DIME.FEP");
    stream.CommitL();
    CleanupStack::PopAndDestroy();              // stream
    store->CommitL();
    CleanupStack::PopAndDestroy(2);             // 釋放 store 和 fs / store and fs
    CBrdBroadcastServerSession* brd = CBrdBroadcastServerSession::NewLC(1);
    brd->SendBroadcast(TUid::Uid(KFepChangedUid), TUid::Uid(EBrdGlobalDomainUid));
    CleanupStack::PopAndDestroy();              // brd
    User::InfoPrint(cmd.Find(_L("off")) >= 0 ? _L("FEP off") : _L("dime installed"));
}

GLDEF_C TInt E32Main()
{
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, SetL());
    delete cleanup;
    return err;
}
