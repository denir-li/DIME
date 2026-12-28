/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* ptylines.c - 讓 pty 看起來接好了數據機控制線（給 plptools 的 ncpd 用）
 * Make a pty report DSR/CTS/DCD asserted so plptools' ncpd accepts it as a serial link.
 *   cc -shared -fPIC -o ptylines.so ptylines.c -ldl
 *   LD_PRELOAD=./ptylines.so ncpd -d -s /tmp/psion -b 115200 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <sys/ioctl.h>
#include <termios.h>

/* 攔截 ioctl，替虛擬終端機假造序列埠訊號 / intercept ioctl and fake serial line signals for a pseudo terminal */
int ioctl(int fd, unsigned long req, ...)
{
    static int (*real)(int, unsigned long, ...);
    va_list ap;
    void *arg;
    va_start(ap, req);
    arg = va_arg(ap, void *);
    va_end(ap);
    if (!real) real = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");
    if (req == TIOCMGET) {                     /* 線路狀態：全部接上 / all lines up */
        *(int *)arg = TIOCM_DTR | TIOCM_RTS | TIOCM_CTS | TIOCM_DSR | TIOCM_CAR;
        return 0;
    }
    if (req == TIOCMSET || req == TIOCMBIS || req == TIOCMBIC) return 0;
    return real(fd, req, arg);
}
