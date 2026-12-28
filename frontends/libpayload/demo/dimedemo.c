/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* dimedemo.c - 示範 payload：開機後直接在 coreboot 上用 DIME 打字
                demo payload: type Chinese on bare coreboot */
#include <libpayload-config.h>
#include <libpayload.h>
#include <cbfs.h>
#include "dimelp.h"
#ifdef DIME_DTRE
#include "dtre_lp.h"
#endif

/* CBFS 裡有哪些就用哪些 / whatever is present in CBFS */
static const char *const tables[] = { "dime/PHRASE.DTB", "dime/ASSOC.DTB", "dime/CANGJIE.DTB", "dime/SIMPCJ.DTB",
                                      "dime/HANGUL.DTB", "dime/HANJA.DTB", "dime/HIRAGANA.DTB", "dime/SKKDIC.DTB",
                                      "dime/KATAKANA.DTB" };

/* 示範：從 CBFS 載入字表和字型，重複讀一行並印出來 / demo: load tables and a font from CBFS, then read and echo lines */
int main(void)
{
    static char line[512];
    unsigned int i;
    int n = 0, lay = 0, mark = 1;
    static const char *const lays[] = { "大千", "倚天 26 鍵", "許氏" };

    console_init();
#if CONFIG(LP_USB)
    usb_initialize();
#endif
#ifdef DIME_DTRE
    if (dtre_lp_font_cbfs("dtre/DTRE16.DFB") || dtre_lp_on(0))      /* 不行就用 DIME 自己的 / else DIME's own */
#endif
    if (dimelp_font_cbfs("dime/GLYPH.BIN") < 0) printf("dime/GLYPH.BIN not found: no CJK on the screen\n");
    for (i = 0; i < ARRAY_SIZE(tables); i++) {
        if (!cbfs_get_size(tables[i])) continue;
        if (dimelp_attach_cbfs(tables[i]) < 0) printf("cannot use %s\n", tables[i]);
        else n++;
    }
    if (dimelp_on() < 0) { printf("no DIME table in CBFS\n"); halt(); }
    dimelp_mark(mark);
    printf("\nDIME on coreboot / libpayload：%d 個字表\n"
           "  F12 或 Ctrl+Space：中文／英數　　F11：換輸入法\n"
           "  指令：layout（換注音鍵盤）、mark（右端標記）、exit（關閉輸入法）\n\nDIME-READY\n", n);
    for (;;) {
        line[0] = 0;
        if (!dimelp_readline("> ", line, sizeof line)) { printf("(Esc)\n"); continue; }
        if (!strcmp(line, "layout")) { lay = (lay + 1) % 3; dimelp_layout(lay); printf("注音鍵盤：%s\n", lays[lay]); }
        else if (!strcmp(line, "mark")) { mark = (mark + 1) % 3; dimelp_mark(mark); }
        else if (!strcmp(line, "exit")) {
            char *p;
            dimelp_off();
            p = readline("dime off> ");
            printf("[%s]\n", p ? p : "");
            if (p) p[0] = 0;
            dimelp_on();
        }
        else printf("[%s]\n", line);
    }
}
