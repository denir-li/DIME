/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* dimeneo.h - 編輯 applet 和詞庫 applet 的約定 / agreed between the editor and dictionary applets */
#ifndef DIMENEO_H
#define DIMENEO_H

/* Applet 編號，在 Betawise 的私人範圍。兩種大小的詞庫共用一個編號，只能裝一個。
 * Applet IDs in Betawise's private range.  Both dictionary sizes share one: install either. */
#define DIME_NEO_ID_EDIT 0xFFC0
#define DIME_NEO_ID_DICT 0xFFC1
#define DIME_NEO_ID_ASSOC 0xFFC2       /* 聯想詞，可以不裝 / associated phrases, optional */

/* 向詞庫、聯想詞 applet 要位址的訊息；param 指向 dime_neo_blob
 * Message asking a dictionary or phrase applet for its table; param points to a dime_neo_blob. */
#define DIME_NEO_MSG_DICT 0x00D7C1
#define DIME_NEO_MAGIC    0x44494D45UL    /* "DIME" */

typedef struct dime_neo_blob {
    unsigned long magic;                  /* 詞庫 applet 填 DIME_NEO_MAGIC / set by the dictionary applet */
    const unsigned char *data;
    unsigned long len;
} dime_neo_blob;

#endif /* DIMENEO_H */
