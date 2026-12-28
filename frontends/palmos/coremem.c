/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* coremem.c - 核心段自己的 memcpy / memcpy for the "dimecore" code resource
 *
 * GCC 複製結構時會自動呼叫 memcpy。libc 的 memcpy 在主程式段，核心段用相對跳躍叫不到，
 * 所以連結前把核心物件檔裡的 memcpy 改名成 dime_core_memcpy（objcopy --redefine-sym），
 * 由這個檔提供（它也跟核心一起改名到 "dimecore" 段）。
 * GCC emits memcpy for struct copies; libc's copy is in the main resource, so the
 * core's references are renamed to this one, which lives in "dimecore" too. */
typedef unsigned long dime_size_t;

/* 逐位元組複製 / copy byte by byte */
void *dime_core_memcpy(void *d, const void *s, dime_size_t n)
{
    unsigned char *o = (unsigned char *)d;
    const unsigned char *i = (const unsigned char *)s;
    while (n--) *o++ = *i++;
    return d;
}
