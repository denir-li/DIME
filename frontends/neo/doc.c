/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* doc.c - 說明見 doc.h / see doc.h */
#include "doc.h"

/* 檔案的標記；用系統的 File 鍵碼，管理軟體才認得是第幾個檔案
 * File tags; the system's File key codes, so that manager software knows the slot. */
static const uint8_t tags[DOC_SLOTS] = { KEY_FILE_1, KEY_FILE_2, KEY_FILE_3, KEY_FILE_4,
                                         KEY_FILE_5, KEY_FILE_6, KEY_FILE_7, KEY_FILE_8 };

/* 系統可能搬動檔案，所以每次操作後都重新取得位址
 * The system may move files, so fetch the address again after every operation. */
static void refresh(doc *d)
{
    int32_t n = FileQuerySize(d->id);
    d->text = (const uint8_t *)FileBindState(d->id, NULL, NULL, NULL, NULL);
    d->len = d->text && n > 0 ? (uint32_t)n : 0;
}

bool doc_open(doc *d, int slot)
{
    int32_t id = FileFindByTag(tags[slot]);
    d->id = 0;
    d->len = 0;
    if (id <= 0) {
        char name[8] = "DIME 1";
        name[5] = (char)('1' + slot);
        /* 留 1 KB 給系統；空間不足時建檔會動到剪貼簿
         * Leave the system 1 KB: creating a file when short of space disturbs the clipboard. */
        if (FileGetFreeSpace() < 1536)
            return false;
        FileClose();
        id = FileCreate(0, name, 512, 512);
        if (id <= 0)
            return false;
        FileAccessTag((uint16_t)id, tags[slot], NULL);
    }
    if (FileOpen((uint16_t)id, FILE_OPEN_KEEP_POSITION) < 0)
        return false;
    d->id = (uint16_t)id;
    refresh(d);
    return true;
}

bool doc_insert(doc *d, uint32_t at, const uint8_t *s, uint32_t n)
{
    int32_t done;
    if (!d->id || (FileGetUnusedCapacity(d->id) < n && FileGetFreeSpace() < n + 1536))
        return false;
    FileSeek(d->id, (int32_t)at, FILE_SEEK_START);
    done = FileWriteBuffer(d->id, s, n, FILE_WRITE_INSERT);
    /* 只寫進一部分就收回，免得留下半個字 / take back a partial write rather than leave half a character */
    if (done > 0 && (uint32_t)done < n) {
        FileSeek(d->id, (int32_t)at, FILE_SEEK_START);
        FileDeleteAtPosition((uint32_t)done);
    }
    refresh(d);
    return done == (int32_t)n;
}

bool doc_delete(doc *d, uint32_t at, uint32_t n)
{
    int32_t done;
    if (!d->id)
        return false;
    FileSeek(d->id, (int32_t)at, FILE_SEEK_START);
    done = FileDeleteAtPosition(n);
    refresh(d);
    return done == (int32_t)n;
}

uint32_t doc_next(const doc *d, uint32_t *at)
{
    const uint8_t *p = d->text + *at;
    uint32_t left = d->len - *at, c = *p;
    int n = c < 0x80 ? 1 : c < 0xC2 ? 0 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : c < 0xF5 ? 4 : 0, i;
    if (n == 1) {
        ++*at;
        return c;
    }
    if (n && (uint32_t)n <= left) {
        c &= 0x7F >> n;
        for (i = 1; i < n && (p[i] & 0xC0) == 0x80; i++)
            c = c << 6 | (p[i] & 0x3F);
        if (i == n) {
            *at += n;
            return c;
        }
    }
    ++*at;
    return 0xFFFD;
}

uint32_t doc_prev(const doc *d, uint32_t at)
{
    uint32_t p = at, q;
    int i;
    /* 往回最多 4 個位元組找開頭，確認從那裡解碼剛好到 at
     * Look back up to 4 bytes for a start whose character ends exactly at `at`. */
    for (i = 0; i < 4 && p; i++) {
        q = --p;
        if ((d->text[p] & 0xC0) != 0x80) {
            doc_next(d, &q);
            return q == at ? p : at - 1;
        }
    }
    return at ? at - 1 : 0;
}

int utf8_put(uint8_t *p, uint32_t c)
{
    if (c < 0x80) {
        p[0] = (uint8_t)c;
        return 1;
    }
    if (c < 0x800) {
        p[0] = (uint8_t)(0xC0 | c >> 6);
        p[1] = (uint8_t)(0x80 | (c & 0x3F));
        return 2;
    }
    if (c < 0x10000) {
        p[0] = (uint8_t)(0xE0 | c >> 12);
        p[1] = (uint8_t)(0x80 | (c >> 6 & 0x3F));
        p[2] = (uint8_t)(0x80 | (c & 0x3F));
        return 3;
    }
    p[0] = (uint8_t)(0xF0 | c >> 18);
    p[1] = (uint8_t)(0x80 | (c >> 12 & 0x3F));
    p[2] = (uint8_t)(0x80 | (c >> 6 & 0x3F));
    p[3] = (uint8_t)(0x80 | (c & 0x3F));
    return 4;
}
