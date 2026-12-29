/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/*
 * DimeDict.c - 詞庫與聯想詞 applet：字表放在 Flash，有人來要時回報位址；不出現在選單
 *              Dictionary and associated-phrase applets: keep the table in flash and hand out its address; hidden
 *
 * 編好的 applet 含有小麥注音的詞庫（MIT）/ a built applet contains McBopomofo's data (MIT)
 */
#include "os3k.h"
#include "dimeneo.h"

APPLET_HEADER_BEGIN
    APPLET_FLAGS(APPLET_FLAG_HIDDEN | APPLET_FLAG_NEO_REQUIRED)
    APPLET_ID(DICT_ID)
    APPLET_NAME(DICT_TITLE)
    APPLET_INFO("Data from McBopomofo (MIT), Mengjuei Hsieh et al.")
    APPLET_VERSION(0, 2, ' ')
    APPLET_LANGUAGE_EN_US
APPLET_HEADER_END

/* 由 dictdata.S 放入 / placed by dictdata.S */
extern const unsigned char dime_dict_data[], dime_dict_end[];

void ProcessMessage(Message_e message, uint32_t param, uint32_t *status)
{
    *status = 0;
    /* 系統轉送時會加上 MSG_MOD_SYNTHETIC / the system adds MSG_MOD_SYNTHETIC on the way */
    if (((uint32_t)message & 0xFFFFFFUL) == DIME_NEO_MSG_DICT && param) {
        dime_neo_blob *b = (dime_neo_blob *)param;
        b->magic = DIME_NEO_MAGIC;
        b->data = dime_dict_data;
        b->len = (unsigned long)(dime_dict_end - dime_dict_data);
    }
}
