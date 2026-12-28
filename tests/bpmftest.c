/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ==========================================================================
 * bpmftest.c - 注音鍵盤排列（DIME_EV_BPMFKEY）測試：倚天 26 鍵、許氏、大千。
 *            每個案例用排列打一次，再用注音符號（DIME_EV_SYMBOL）打一次，
 *            兩邊的音節與組字中的注音必須完全相同。
 *            Bopomofo layout test: every key sequence must give the same
 *            syllables as typing the expected Bopomofo directly.
 *
 * 用法 / usage: bpmftest PHRASE.DTB
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dime.h"
#include "dime_int.h"

static unsigned char *tab; static unsigned long tsz;
/* 核心的 read 回呼 / the core's read callback */
static int rd(void *u, dime_u16 t, dime_u32 off, dime_u16 len, void *dst)
{
    (void)u; (void)t;
    if (off + len > tsz) return -1;
    memcpy(dst, tab + off, len);
    return 0;
}

/* layout, 按鍵（空白 = 一聲，'<' = Backspace）, 預期注音（空白 = 一聲）, 說明 */
typedef struct tc { dime_u8 lay; const char *keys, *bpmf, *note; } tc;
static const tc cases[] = {
    /* 倚天 26 鍵 / ETen 26 */
    { DIME_BPMF_ETEN26, "m ",    "ㄢ ",      "安：ㄇ單獨結束改成ㄢ" },
    { DIME_BPMF_ETEN26, "mk",    "ㄢˋ",      "按" },
    { DIME_BPMF_ETEN26, "ma ",   "ㄇㄚ ",    "媽" },
    { DIME_BPMF_ETEN26, "jk",    "ㄖˋ",      "日：k 在音節中是四聲" },
    { DIME_BPMF_ETEN26, "ge ",   "ㄐㄧ ",    "雞：g 接ㄧ變ㄐ" },
    { DIME_BPMF_ETEN26, "g ",    "ㄓ ",      "知：g 單獨是ㄓ" },
    { DIME_BPMF_ETEN26, "gk",    "ㄓˋ",      "志" },
    { DIME_BPMF_ETEN26, "vr ",   "ㄍㄜ ",    "歌：v 不接ㄧㄩ是ㄍ" },
    { DIME_BPMF_ETEN26, "vuk",   "ㄑㄩˋ",    "去：v 接ㄩ變ㄑ" },
    { DIME_BPMF_ETEN26, "cem ",  "ㄒㄧㄢ ",  "先" },
    { DIME_BPMF_ETEN26, "cx ",   "ㄕㄨ ",    "書" },
    { DIME_BPMF_ETEN26, "hf",    "ㄦˊ",      "兒：ㄏ單獨結束改成ㄦ" },
    { DIME_BPMF_ETEN26, "ht ",   "ㄏㄤ ",    "夯：t 在聲母後是ㄤ" },
    { DIME_BPMF_ETEN26, "dt ",   "ㄉㄤ ",    "當" },
    { DIME_BPMF_ETEN26, "bq ",   "ㄅㄟ ",    "杯：q 在聲母後是ㄟ" },
    { DIME_BPMF_ETEN26, "ewk",   "ㄧㄝˋ",    "夜：w 在介音後是ㄝ" },
    { DIME_BPMF_ETEN26, "q ",    "ㄗ ",      "資：ㄗ單獨仍是ㄗ（規則 4）" },
    { DIME_BPMF_ETEN26, "pj",    "ㄡˇ",      "偶：ㄆ單獨結束改成ㄡ" },
    { DIME_BPMF_ETEN26, "lxl ",  "ㄌㄨㄥ ",  "隆的一聲（測ㄥ）" },
    { DIME_BPMF_ETEN26, "dd",    "ㄉ˙",      "d 第二次是輕聲（ㄉ˙ 沒這個音，只測規則）" },
    { DIME_BPMF_ETEN26, "gx<e ", "ㄐㄧ ",    "Backspace 拿掉ㄨ再接ㄧ，ㄓ變回ㄐ" },
    { DIME_BPMF_ETEN26, "cem cx ","ㄒㄧㄢ ㄕㄨ ","兩個音節（每個音節用聲調或空白結束）" },
    /* 許氏 / Hsu */
    { DIME_BPMF_HSU,    "m ",    "ㄢ ",      "安" },
    { DIME_BPMF_HSU,    "jj",    "ㄓˋ",      "志：第二個 j 是四聲" },
    { DIME_BPMF_HSU,    "je ",   "ㄐㄧ ",    "雞" },
    { DIME_BPMF_HSU,    "jej",   "ㄐㄧˋ",    "記" },
    { DIME_BPMF_HSU,    "vuj",   "ㄑㄩˋ",    "去" },
    { DIME_BPMF_HSU,    "c ",    "ㄕ ",      "詩" },
    { DIME_BPMF_HSU,    "cem ",  "ㄒㄧㄢ ",  "先" },
    { DIME_BPMF_HSU,    "gg ",   "ㄍㄜ ",    "歌：g 在聲母後是ㄜ" },
    { DIME_BPMF_HSU,    "gj",    "ㄜˋ",      "餓：ㄍ單獨結束改成ㄜ" },
    { DIME_BPMF_HSU,    "ld",    "ㄦˊ",      "兒：ㄌ單獨結束改成ㄦ" },
    { DIME_BPMF_HSU,    "lj",    "ㄦˋ",      "二" },
    { DIME_BPMF_HSU,    "lel ",  "ㄌㄧㄥ ",  "拎（測ㄥ）" },
    { DIME_BPMF_HSU,    "ee ",   "ㄧㄝ ",    "耶：第二個 e 是ㄝ" },
    { DIME_BPMF_HSU,    "eej",   "ㄧㄝˋ",    "夜" },
    { DIME_BPMF_HSU,    "uej",   "ㄩㄝˋ",    "月" },
    { DIME_BPMF_HSU,    "ba ",   "ㄅㄟ ",    "杯：a 在聲母後是ㄟ" },
    { DIME_BPMF_HSU,    "a ",    "ㄘ ",      "疵：ㄘ單獨仍是ㄘ（規則 4）" },
    { DIME_BPMF_HSU,    "hh ",   "ㄏㄛ ",    "（測ㄛ）" },
    { DIME_BPMF_HSU,    "kk ",   "ㄎㄤ ",    "康" },
    { DIME_BPMF_HSU,    "ss",    "ㄙ˙",      "s 第二次是輕聲" },
    { DIME_BPMF_HSU,    "sd",    "ㄙˊ",      "d 在音節中是二聲" },
    { DIME_BPMF_HSU,    "dyf",   "ㄉㄚˇ",    "打" },
    { DIME_BPMF_HSU,    "wf",    "ㄠˇ",      "襖" },
    { DIME_BPMF_HSU,    "zxof",  "ㄗㄨㄡˇ",  "ㄗㄨㄡ 不是真的音，只測組合" },
    { DIME_BPMF_HSU,    "jxj",   "ㄓㄨˋ",    "住：j 接ㄨ是ㄓ" },
    { DIME_BPMF_HSU,    "cem jj","ㄒㄧㄢ ㄓˋ","兩個音節" },
    { DIME_BPMF_HSU,    "cemj",  "ㄒㄧㄢˋ",  "現：音節中的 j 是四聲，不是下一個字的ㄓ" },
    { DIME_BPMF_HSU,    "mdjj",  "ㄢˊㄓˋ",  "連打：d 結束第一個音節後 j 又是聲母" },
    { DIME_BPMF_ETEN26, "j ",    "ㄖ ",      "ㄖ單獨（j 空音節時是聲母）" },
    /* 大千（經由 BPMFKEY）/ standard through BPMFKEY */
    { DIME_BPMF_DACHEN, "5j4",   "ㄓㄨˋ",    "住" },
    { DIME_BPMF_DACHEN, "ru8 ",  "ㄐㄧㄚ ",  "家" },
};

/* 建立核心並掛上詞庫 / create a context with the phrase table */
static dime_ctx *mk(dime_env *env)
{
    dime_ctx *c = dime_init(malloc(dime_ctx_size()), dime_ctx_size(), env);
    if (!c || dime_attach(c, 0) < 0) { fprintf(stderr, "cannot attach PHRASE.DTB\n"); exit(2); }
    return c;
}

/* UTF-8 的讀與寫 / read and write UTF-8 */
static unsigned long u8next(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    unsigned long c = *p++;
    if (c >= 0xE0) { c = ((c & 15) << 12) | ((unsigned long)(p[0] & 63) << 6) | (p[1] & 63); p += 2; }
    else if (c >= 0xC0) { c = ((c & 31) << 6) | (p[0] & 63); p++; }
    *s = (const char *)p;
    return c;
}

static void put8(unsigned long c)
{
    if (c < 0x80) putchar((int)c);
    else if (c < 0x800) { putchar((int)(0xC0 | c >> 6)); putchar((int)(0x80 | (c & 63))); }
    else { putchar((int)(0xE0 | c >> 12)); putchar((int)(0x80 | ((c >> 6) & 63))); putchar((int)(0x80 | (c & 63))); }
}

/* 同樣的讀音分別以符號和按鍵送入兩個核心，結果要相同 / feed the same readings as symbols and as keys to two contexts; results must match */
int main(int argc, char **argv)
{
    static dime_env env;
    dime_ctx *a, *b;
    FILE *f;
    unsigned i, fails = 0, k;
    if (argc < 2 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: bpmftest PHRASE.DTB\n"); return 2; }
    fseek(f, 0, SEEK_END); tsz = (unsigned long)ftell(f); fseek(f, 0, SEEK_SET);
    tab = malloc(tsz);
    if (fread(tab, 1, tsz, f) != tsz) return 2;
    fclose(f);
    env.read = rd;
    a = mk(&env); b = mk(&env);
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const tc *t = &cases[i];
        const char *p;
        dime_preedit pe;
        int ok;
        dime_reset(a); dime_reset(b);
        dime_set_bpmf_layout(a, t->lay);
        for (p = t->keys; *p; p++) {
            if (*p == ' ') dime_feed(a, DIME_EV_KEY, DIME_KEY_SPACE);
            else if (*p == '<') dime_feed(a, DIME_EV_KEY, DIME_KEY_BACKSPACE);
            else dime_feed(a, DIME_EV_BPMFKEY, (dime_char32)(unsigned char)*p);
        }
        for (p = t->bpmf; *p; ) {
            unsigned long c = u8next(&p);
            if (c == ' ') dime_feed(b, DIME_EV_KEY, DIME_KEY_SPACE);
            else dime_feed(b, DIME_EV_SYMBOL, (dime_char32)c);
        }
        ok = a->nsyl == b->nsyl && a->p_n == b->p_n
             && !memcmp(a->phones, b->phones, sizeof a->phones[0] * a->nsyl)
             && !memcmp(a->p_comp, b->p_comp, sizeof a->p_comp);
        printf("%s %-6s %-8s -> ", ok ? "ok  " : "FAIL", t->lay == DIME_BPMF_ETEN26 ? "eten26" : t->lay == DIME_BPMF_HSU ? "hsu" : "dachen", t->keys);
        dime_get_preedit(a, &pe);
        for (k = 0; k < pe.len; k++) put8(pe.text[k]);
        printf("   (%s)\n", t->note);
        if (!ok) {
            fails++;
            printf("     got nsyl=%u ph=%04X comp=%u,%u,%u  want nsyl=%u ph=%04X comp=%u,%u,%u\n",
                   a->nsyl, a->nsyl ? a->phones[0] : 0, a->p_comp[0], a->p_comp[1], a->p_comp[2],
                   b->nsyl, b->nsyl ? b->phones[0] : 0, b->p_comp[0], b->p_comp[1], b->p_comp[2]);
        }
    }
    printf("%u cases, %u failed\n", (unsigned)(sizeof cases / sizeof cases[0]), fails);
    return fails ? 1 : 0;
}
