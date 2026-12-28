/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* glytest.c - ep_glyph_info / ep_glyph_find / ep_layout 的 host 測試：印出指定字的點陣（十六進位），
   給 tests/glycheck.py 和 Python 的讀取結果比對。 
   Host test of these functions: prints the bitmaps asked for in hex, for tests/glycheck.py to compare with its own
   reader in Python.  glytest FILE U+XXXX... ; glytest --layout W NW WW PW TEXT（PW = 96 位元組字寬表的十六進位，或 - / width table in hex, or -）*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "epglue.h"

/* 印出字檔的格式和指定字的點陣 / print a glyph file's format and the bitmaps asked for */
int main(int argc, char **argv)
{
    static unsigned char buf[1 << 21];
    ep_glyinfo g;
    size_t n;
    int i;
    FILE *f;
    if (argc > 6 && !strcmp(argv[1], "--layout")) {     /* 版面：每個字一個 UTF-32 碼位參數 / layout, one code point per argument */
        dime_char32 cells[256];
        dime_u8 pw[96];
        int rs[16], nc = 0, rows, prop = strcmp(argv[5], "-") != 0;
        for (i = 0; prop && i < 96; i++) { char hx[3]; hx[0] = argv[5][2 * i]; hx[1] = argv[5][2 * i + 1]; hx[2] = 0; pw[i] = (dime_u8)strtoul(hx, 0, 16); }
        for (i = 6; i < argc && nc < 256; i++) cells[nc++] = (dime_char32)strtoul(argv[i], 0, 16);
        rows = ep_layout(cells, nc, atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), prop ? pw : NULL, rs, 16);
        for (i = 0; i < rows; i++) printf("%d ", rs[i]);
        printf("\n");
        return 0;
    }
    if (argc < 2 || !(f = fopen(argv[1], "rb"))) return 1;
    n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    if (ep_glyph_info(buf, n < EP_GLYHDR ? (int)n : EP_GLYHDR, &g) < 0) { printf("BAD\n"); return 1; }
    printf("INFO %lu %u %u %u %u %u %u", (unsigned long)g.count, g.w, g.h, g.rowbytes, g.nw, g.ascii, g.prop);
    if (g.prop) { printf(" "); for (i = 0; i < 96; i++) printf("%02X", g.pw[i]); }
    printf("\n");
    for (i = 2; i < argc; i++) {
        long k = ep_glyph_find(buf + g.index, g.count, (dime_char32)strtoul(argv[i], 0, 16));
        unsigned j;
        printf("G %s ", argv[i]);
        if (k < 0) {
            dime_u8 diy[128];
            if (g.size <= sizeof diy && ep_glyph_diy(&g, (dime_char32)strtoul(argv[i], 0, 16), diy)) {
                printf("DIY ");
                for (j = 0; j < g.size; j++) printf("%02X", diy[j]);
            } else printf("-");
        }
        else for (j = 0; j < g.size; j++) printf("%02X", buf[g.glyphs + (unsigned long)k * g.size + j]);
        printf("\n");
    }
    return 0;
}
