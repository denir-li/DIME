/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* 把 DICT_FILE 原樣放進唯讀區 / place DICT_FILE in the read-only data as it is */
    .section .rodata.dime_dict,"a"
    .balign 2
    .globl  dime_dict_data
    .type   dime_dict_data,@object
dime_dict_data:
    .incbin DICT_FILE
    .globl  dime_dict_end
dime_dict_end:
    .size   dime_dict_data,.-dime_dict_data
    .balign 2
