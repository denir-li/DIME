/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * hvch.c - 測試用：讓 Palm OS 3.5～4.x 像 Palm OS 5 一樣發 sysNotifyVirtualCharHandlingEvent
 *          test aid: makes Palm OS 3.5-4.x send that notification the way Palm OS 5 does
 *
 * 執行一次裝上，重設後消失。依 SDK 文件：SysHandleEvent 處理虛擬字元之前廣播，handled 變成
 * true 就不再交給系統。搭配 make -C frontends/palmos EXTRA=-DDIME_TEST_NOTIFY 建出的 dime.prc。
 * 加 -DSWAP 時，通知內容用小端序（模擬另一種可能）。只能測 dime 的邏輯，不能代替 OS 5。
 * Run once; a reset removes it.  -DSWAP sends the details in little-endian order.
 * This checks dime's own logic only and does not replace a test on Palm OS 5.
 *
 *   m68k-palmos-gcc -Os -palmos5r3 -Wno-multichar -o hvch hvch.c && build-prc -o hvch.prc -n hvch -c DIMV hvch
 * ========================================================================== */
#include <PalmOS.h>

/* 模擬 Palm OS 5 的虛擬字元通知 / imitates the virtual character notification of Palm OS 5 */
static Boolean Stub(EventPtr e)
{
    UInt32 old = 0;
    FtrGet('DIMV', 0, &old);
    if (e->eType == keyDownEvent && (e->data.keyDown.modifiers & commandKeyMask)) {
        SysNotifyParamType n;
        SysNotifyVirtualCharHandlingType d;
        d.version = 0;
        d.keyDown = e->data.keyDown;
#ifdef SWAP
        d.keyDown.chr = (WChar)(d.keyDown.chr << 8 | d.keyDown.chr >> 8);
        d.keyDown.modifiers = (UInt16)(d.keyDown.modifiers << 8 | d.keyDown.modifiers >> 8);
#endif
        n.notifyType = sysNotifyVirtualCharHandlingEvent;
        n.broadcaster = sysNotifyBroadcasterCode;
        n.notifyDetailsP = &d;
        n.userDataP = 0;
        n.handled = false;
        n.reserved2 = 0;
#ifdef DIRECT
        {   /* 不經過通知管理員，直接呼叫 / call the handler directly */
            UInt32 f = 0;
            if (FtrGet('DIME', 9, &f) == errNone && f) ((Err (*)(SysNotifyParamType *))f)(&n);
        }
#else
        SysNotifyBroadcast(&n);
#endif
        if (n.handled) return true;
    }
    return ((Boolean (*)(EventPtr))old)(e);
}

/* 把 Stub 裝到 SysHandleEvent 上，已裝過就不動 / patch Stub over SysHandleEvent unless already done */
UInt32 PilotMain(UInt16 cmd, void *pbp, UInt16 flags)
{
    UInt32 v = 0;
    MemHandle h;
    (void)pbp; (void)flags;
    if (cmd != sysAppLaunchCmdNormalLaunch) return 0;
    if (FtrGet('DIMV', 0, &v) != errNone && (h = DmGet1Resource('code', 1)) != 0) {
        MemHandleLock(h);
        FtrSet('DIMV', 0, (UInt32)SysGetTrapAddress(sysTrapSysHandleEvent));
        SysSetTrapAddress(sysTrapSysHandleEvent, (void *)Stub);
    }
    return 0;
}
