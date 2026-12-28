/* SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent */
/* plpbridge.c - ncpd（pty）<-> MAME bitbanger（TCP）的序列埠橋，依實際鮑率送資料
 * Serial bridge between ncpd (pty) and the MAME bitbanger (TCP), paced at the real line rate.
 *
 * 為什麼不用 socat：ncpd 連線失敗時會丟一大串封包，然後 tcflush() 清掉輸出。真的序列埠會把還沒送出的丟掉，
 * 但經過 socat/TCP 時資料早已離開 pty，模擬機只好把過期的封包一個個讀完，連線就一直對不上。這裡立刻把
 * pty 的資料讀進自己的緩衝（ncpd 不會因寫入卡住），依鮑率送出；pty 開封包模式（TIOCPKT），收到
 * FLUSHWRITE 就把還沒送的丟掉，和真的 UART 一樣。
 * Why not socat: after a failed handshake ncpd writes a burst of frames, then tcflush()es its output. A real
 * serial port discards what is still queued, but through socat/TCP the bytes have already left the pty, so the
 * emulated Psion has to chew through stale frames and the handshake keeps crossing. This bridge reads the pty
 * at once into its own buffer (so ncpd never blocks on a write), sends it at the line rate, and runs the pty in
 * packet mode (TIOCPKT): on FLUSHWRITE it drops what has not been sent yet, like a real UART.
 *
 *   cc -O2 -o plpbridge plpbridge.c -lutil
 * ncpd 重設時會關掉再打開序列埠（HUPCL 讓 DTR 掉下來），Psion 靠 DSR/DCD 的變化才會重新接受連線。
 * 這裡偵測 pty 被關閉／打開，把對方 DTR 寫到線路狀態檔，MAME 依 WIND_SERIAL_LINES 讀它。
 * On reset ncpd closes and reopens the port (HUPCL drops DTR); the Psion only accepts a new link after DSR/DCD
 * change. This bridge detects the pty being closed/opened and writes the far-end DTR to a line-state file,
 * which MAME reads through WIND_SERIAL_LINES.
 *
 * 另外會丟掉 Psion 重複的 ACK：ncpd 1.0.13 收到重複 ACK 時只重送下一個封包並更新它的時間戳記，之後
 * 收到較新的 ACK 時又用時間戳記判斷「較舊的封包已隱含確認」，結果把還沒確認的封包丟掉，連線就卡死。
 * 丟掉重複 ACK 後只剩計時重送（一次重送全部逾時的封包），就不會觸發這個問題。
 * EPOC 的 ACK 是累積的（確認 N 就代表 N 以前都收到），ncpd 卻只靠時間戳記判斷，被重送過的封包會一直留在
 * 佇列裡；所以這裡把 Psion 的 ACK N 展開成「上次之後每一個序號」的 ACK，讓 ncpd 逐一對上。
 * EPOC ACKs are cumulative (ACK N covers everything before N) but ncpd only uses timestamps, so a frame that was
 * retransmitted stays queued forever; the bridge expands the Psion's ACK N into one ACK per sequence number
 * since the previous ACK so ncpd matches each frame explicitly.
 * 送往 Psion 的方向以「封包」排隊：ncpd 重送時若同樣的封包還在排隊就不再重複放，ACK 插到資料前面，
 * 免得重送越積越多、ACK 太晚到讓 Psion 自己逾時斷線。
 * Towards the Psion the queue holds whole frames: a retransmitted frame is dropped if an identical copy is still
 * waiting, and ACKs go ahead of queued data, so retransmits do not pile up and ACKs do not arrive so late that
 * the Psion's own link times out.
 * 資料封包的重送完全由橋接負責（見下面「傳送視窗」）：ncpd 的重送一律不轉。實測 Series 5、OsariS、5mx、Revo、
 * 618C 收到不照順序補送的封包後，會逐漸變成「只收不送」，連 ACK 都不回。
 * 預設一次只送一個封包、等到確認再送下一個（PLPBRIDGE_WINDOW=1）：實測完全不掉封包，也比較快
 * （Series 5：1 個 6.5 KB/s，2 個 4.6 KB/s，4 個 1.5 KB/s）。視窗大於 1 時，遺失封包後一次只補一個、依序補到追上為止。
 * The bridge owns data retransmission (see "send window" below); ncpd's own retransmits are never forwarded.
 * In tests the Series 5, OsariS, 5mx, Revo and 618C gradually stop answering, ACKs included, once lost frames
 * are resent out of order. By default only one frame is outstanding (PLPBRIDGE_WINDOW=1),
 * which loses nothing and is also fastest (Series 5: 6.5 KB/s, versus 4.6 with 2 and 1.5 with 4). With a larger
 * window, after a loss we resend one frame at a time, in order, until it has caught up.
 * Also drops repeated ACK frames from the Psion: on a duplicate ACK ncpd 1.0.13 resends only the next frame and
 * refreshes its timestamp; a later ACK then uses timestamps to decide which frames are "implicitly acked" and
 * throws away frames that were never acknowledged, and the link deadlocks. Without duplicate ACKs only the
 * timer-driven retransmit remains (it resends every expired frame together), which does not trigger the bug.
 *
 *   ./plpbridge /tmp/psion 5555 115200 /tmp/psion.lines
 *   WIND_SERIAL_LINES=/tmp/psion.lines mame ... -bitb socket.127.0.0.1:5555 ; ncpd -s /tmp/psion
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pty.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static const char *lines_path;

static void set_dtr(int up)                        /* 寫線路狀態檔 / write the line-state file */
{
    FILE *f;
    if (!lines_path || !(f = fopen(lines_path, "w"))) return;
    fputc(up ? '1' : '0', f);
    fclose(f);
    fprintf(stderr, "plpbridge: DTR %s\n", up ? "up" : "down");
}

/* Psion -> ncpd 方向的封包解析 / frame tracking for the Psion -> ncpd direction */
static unsigned char fr[4096];
static double now(void);
struct qf { int n; unsigned char d[2200]; };
/* ncpd 送出的資料封包快取（依 11 位元序號）/ cache of ncpd's data frames by 11-bit sequence number */
static struct qf cache[2048];
static char cache_ok[2048];
static int resends, ack_con, ncpd_acked0;
static double con_time;

/* 傳送視窗：lastack = Psion 確認到的序號，tx_next = 下一個沒送過的，recover_to = 補送要追到的序號（0..2047，-1 = 正常）
 * send window: lastack = last seq the Psion ACKed, tx_next = next never-sent seq, recover_to = seq at which
 * recovery ends (-1 = normal operation) */
static int lastack, tx_next = 1, recover_to = -1, rec_wait, losses, window = 1;
static double tx_time;

static int frn, dropped, expanded;

static void link_reset(void)                       /* 新連線：序號重來 / new link: sequence numbers restart */
{
    memset(cache_ok, 0, sizeof cache_ok);
    lastack = 0; tx_next = 1; recover_to = -1; rec_wait = 0;
}

/* 對方漏收時，從第一個未確認的封包重送 / after a loss, resend from the first unacknowledged packet */
static void start_recovery(void)
{
    if (recover_to >= 0 || tx_next == ((lastack + 1) & 2047)) return;   /* 已在補送，或沒有未確認的 / nothing unacked */
    recover_to = tx_next; rec_wait = 0; losses++;
}

static unsigned short crc16(const unsigned char *p, int n)   /* CRC-CCITT，初值 0 / CRC-CCITT, initial 0 */
{
    unsigned short c = 0;
    while (n--) {
        c ^= (unsigned short)(*p++ << 8);
        for (int k = 0; k < 8; k++) c = (c & 0x8000) ? (unsigned short)((c << 1) ^ 0x1021) : (unsigned short)(c << 1);
    }
    return c;
}

static void emit_ack(int seq, unsigned char *out, int *outn)   /* 組一個 EPOC ACK 封包 / build an EPOC ACK frame */
{
    unsigned char pl[2];
    int pn = 0;
    unsigned short c;
    if (seq > 7) { pl[pn++] = (unsigned char)((seq & 7) | 8); pl[pn++] = (unsigned char)(seq >> 3); }
    else pl[pn++] = (unsigned char)seq;
    c = crc16(pl, pn);
    out[(*outn)++] = 0x16; out[(*outn)++] = 0x10; out[(*outn)++] = 0x02;
    for (int k = 0; k < pn; k++) {
        if (pl[k] == 0x10) { out[(*outn)++] = 0x10; out[(*outn)++] = 0x10; }
        else if (pl[k] == 0x03) { out[(*outn)++] = 0x10; out[(*outn)++] = 0x04; }
        else out[(*outn)++] = pl[k];
    }
    out[(*outn)++] = 0x10; out[(*outn)++] = 0x03;
    out[(*outn)++] = (unsigned char)(c >> 8); out[(*outn)++] = (unsigned char)c;
}

/* 收一個位元組；整個封包收齊時決定怎麼轉 / feed one byte; decide what to forward once a frame is complete */
static int frame_byte(unsigned char b, unsigned char *out, int *outn)
{
    if (frn == 0 && b != 0x16) { out[(*outn)++] = b; return 0; }        /* 封包外的位元組直接轉 / pass stray bytes */
    if (frn < (int)sizeof fr) fr[frn++] = b;
    if (frn == 2 && b != 0x10) { memcpy(out + *outn, fr, frn); *outn += frn; frn = 0; return 0; }
    if (frn == 3 && b != 0x02) { memcpy(out + *outn, fr, frn); *outn += frn; frn = 0; return 0; }
    /* 結尾：DLE ETX 加 2 個 CRC 位元組（DLE DLE、DLE EOT 是跳脫）/ end: DLE ETX + 2 CRC bytes */
    if (frn >= 7) {
        int i, etx = -1;
        unsigned char pl[8];
        int pn = 0;
        for (i = 3; i < frn - 1; i++) {
            if (fr[i] == 0x10 && fr[i + 1] == 0x03) { etx = i; break; }
            if (fr[i] == 0x10) { if (pn < 8) pl[pn++] = fr[i + 1] == 0x04 ? 0x03 : fr[i + 1]; i++; continue; }
            if (pn < 8) pl[pn++] = fr[i];
        }
        if (etx >= 0 && frn == etx + 4) {
            int type = pl[0] & 0xf0;
            if (type == 0x00 && pn <= 2) {                       /* ACK */
                int seq = (pl[0] & 7) + (pn == 2 && (pl[0] & 8) ? pl[1] << 3 : 0);
                int d = (seq - lastack) & 0x7ff;
                if (seq == 0 && lastack == 0 && tx_next == 1) {  /* 連線的 ACK / ACK of the connect */
                    memcpy(out + *outn, fr, frn); *outn += frn;
                } else if (d == 0 || d > ((tx_next - 1 - lastack) & 0x7ff)) {
                    dropped++;                                   /* 重複或過期的 ACK：不轉 / duplicate or stale: drop */
                    if (d == 0) start_recovery();                /* Psion 收到後面的、缺下一個 / it is missing the next frame */
                } else {
                    for (int k = 1; k <= d; k++) cache_ok[(lastack + k) & 2047] = 0;   /* 已確認 / acked */
                    for (int k = 1; k < d; k++) { emit_ack((lastack + k) & 0x7ff, out, outn); expanded++; }   /* 展開累積 ACK / expand a cumulative ACK */
                    memcpy(out + *outn, fr, frn); *outn += frn;
                    lastack = seq; rec_wait = 0; tx_time = now();
                    if (recover_to >= 0 && ((recover_to - 1 - lastack) & 0x7ff) == 0) recover_to = -1;   /* 追上了 / caught up */
                }
            } else {
                if (type == 0x20) link_reset();
                /* Psion 送來連線確認（序號 > 3）時，替 ncpd 回 ACK 0：ncpd 自己的連線要求已經逾時的話，
                   它會把這當成新的要求、不回 ACK，Psion 就一直重送（Revo 會這樣）。
                   When the Psion sends a connect (seq > 3), ACK 0 on ncpd's behalf: if ncpd's own request already
                   timed out it treats this as a new request and never ACKs it, and the Psion keeps retrying (Revo). */
                if (type == 0x20 && (pl[0] & 0x0f) > 3) { ack_con = 1; ncpd_acked0 = 0; con_time = now(); }
                memcpy(out + *outn, fr, frn); *outn += frn;
            }
            frn = 0;
            return 1;
        }
    }
    return 0;
}

/* ncpd -> Psion：封包佇列 / frame queue towards the Psion */
#define QMAX 512
static struct qf qd[QMAX];                         /* 資料封包 / data frames */
static int qd_h, qd_n;
static struct qf qa[64];                           /* ACK 封包 / ACK frames */
static int qa_h, qa_n;
static struct qf cur;                              /* 正在送的封包 / frame being sent */
static int cur_off;
static unsigned char nf[2200];                     /* 解析中的封包 / frame being parsed */
static int nfn, qdup;

/* 清空佇列 / empty the queues */
static void q_clear(void) { qd_n = qa_n = 0; cur.n = cur_off = 0; nfn = 0; }


static int frame_seq(const unsigned char *d, int n, int *type) /* 解出封包種類和序號 / frame type and seq */
{
    unsigned char pl[2];
    int pn = 0;
    for (int i = 3; i < n - 4 && pn < 2; i++) {
        if (d[i] == 0x10) { pl[pn++] = d[i + 1] == 0x04 ? 0x03 : d[i + 1]; i++; }
        else pl[pn++] = d[i];
    }
    if (pn < 1) return -1;
    *type = pl[0] & 0xf0;
    return (pl[0] & 7) + (pn == 2 && (pl[0] & 8) ? pl[1] << 3 : 0);
}

static int pty_fd = -1;
static void q_frame(const unsigned char *d_, int n) /* 一個完整封包（或封包外的位元組）入列 / enqueue one frame */
{
    int isack = n >= 7 && d_[0] == 0x16 && (d_[3] & 0xf0) == 0x00 && n <= 11;
    if (n >= 7 && d_[0] == 0x16 && n <= (int)sizeof cache[0].d) {
        int type = -1, seq = frame_seq(d_, n, &type);
        if (type == 0x00 && seq == 0) ncpd_acked0 = 1;   /* ncpd 自己確認了連線 / ncpd ACKed the connect itself */
        if (type == 0x30 && seq >= 0) {            /* 資料封包：只記下來，由傳送視窗送 / data: cached, sent by the window */
            int d = (seq - lastack) & 0x7ff;
            if (d == 0 || d > 0x400) {             /* Psion 早就確認了，ncpd 沒收到 / already ACKed by the Psion: tell ncpd again */
                unsigned char o[16]; int on = 0;
                emit_ack(seq, o, &on);
                if (write(pty_fd, o, on) < 0) return;
            } else if (!cache_ok[seq]) {
                cache[seq].n = n; memcpy(cache[seq].d, d_, n); cache_ok[seq] = 1;
            } else qdup++;                         /* ncpd 的重送：不轉 / ncpd's retransmit: not forwarded */
            return;
        }
        if (type == 0x20) link_reset();
    }
    if (isack) {
        if (qa_n < 64) { struct qf *f = &qa[(qa_h + qa_n++) & 63]; f->n = n; memcpy(f->d, d_, n); }
        return;
    }
    for (int k = 0; k < qd_n; k++) {               /* 一樣的還在排隊：不重複放 / identical frame already queued */
        struct qf *f = &qd[(qd_h + k) % QMAX];
        if (f->n == n && !memcmp(f->d, d_, n)) { qdup++; return; }
    }
    if (qd_n < QMAX) { struct qf *f = &qd[(qd_h + qd_n++) % QMAX]; f->n = n; memcpy(f->d, d_, n); }
}

static void q_byte(unsigned char b)                /* ncpd 送來的位元組 / one byte from ncpd */
{
    if (nfn == 0 && b != 0x16) { q_frame(&b, 1); return; }
    if (nfn < (int)sizeof nf) nf[nfn++] = b;
    if ((nfn == 2 && b != 0x10) || (nfn == 3 && b != 0x02) || nfn == (int)sizeof nf) { q_frame(nf, nfn); nfn = 0; return; }
    if (nfn >= 7 && nf[nfn - 4] == 0x10 && nf[nfn - 3] == 0x03) {
        int dle = 0;                               /* nf[nfn-4] 自己不能是跳脫的第二個位元組 / must not be an escaped DLE */
        for (int k = nfn - 5; k >= 3 && nf[k] == 0x10; k--) dle++;
        if (!(dle & 1)) { q_frame(nf, nfn); nfn = 0; }
    }
}

static int tx_pick(void)                           /* 選下一個資料封包放進 cur / choose the next data frame */
{
    if (recover_to >= 0) {                         /* 補送：一次一個，等確認 / recovery: one frame, wait for its ACK */
        int q = (lastack + 1) & 2047;
        if (rec_wait || !cache_ok[q]) return 0;
        cur = cache[q]; rec_wait = 1; resends++;
    } else {
        if (!cache_ok[tx_next] || ((tx_next - lastack) & 2047) > window) return 0;
        cur = cache[tx_next]; tx_next = (tx_next + 1) & 2047;
    }
    tx_time = now();
    return 1;
}

static int q_next(unsigned char *out, int max)     /* 取出最多 max 個位元組 / take up to max bytes */
{
    int n = 0;
    while (n < max) {
        if (cur_off >= cur.n) {                    /* 換下一個封包：ACK 優先 / next frame: ACKs first */
            cur.n = cur_off = 0;
            if (qa_n) { cur = qa[qa_h]; qa_h = (qa_h + 1) & 63; qa_n--; }
            else if (qd_n) { cur = qd[qd_h]; qd_h = (qd_h + 1) % QMAX; qd_n--; }
            else if (!tx_pick()) break;
        }
        out[n++] = cur.d[cur_off++];
    }
    return n;
}

/* 單調時鐘（秒） / monotonic clock in seconds */
static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* 虛擬終端機和 TCP 之間的轉送迴圈 / forwarding loop between a pseudo terminal and TCP */
int main(int argc, char **argv)
{
    const char *link = argc > 1 ? argv[1] : "/tmp/psion";
    int port = argc > 2 ? atoi(argv[2]) : 5555;
    double cps = (argc > 3 ? atof(argv[3]) : 115200) / 10.0;   /* 8N1：每位元組 10 bit / 10 bits per byte */
    int dtr = 0;
    double dtr_down_at = 0;
    int m, s, one = 1, ls, c;
    char name[64];
    struct termios t;
    struct sockaddr_in a;

    if (openpty(&m, &s, name, NULL, NULL) < 0) { perror("openpty"); return 1; }
    pty_fd = m;
    if (getenv("PLPBRIDGE_WINDOW")) window = atoi(getenv("PLPBRIDGE_WINDOW"));
    tcgetattr(s, &t); cfmakeraw(&t); tcsetattr(s, TCSANOW, &t);
    ioctl(m, TIOCPKT, &one);                       /* 封包模式：看得到 tcflush / packet mode: see tcflush */
    lines_path = argc > 4 ? argv[4] : NULL;
    set_dtr(0);
    unlink(link);
    if (symlink(name, link) < 0) { perror("symlink"); return 1; }

    ls = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(ls, (struct sockaddr *)&a, sizeof a) < 0 || listen(ls, 1) < 0) { perror("listen"); return 1; }
    fprintf(stderr, "plpbridge: %s -> %s, waiting on 127.0.0.1:%d, %.0f bytes/s\n", link, name, port, cps);
    c = accept(ls, NULL, NULL);
    setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    fprintf(stderr, "plpbridge: emulator connected\n");
    close(s);                                      /* 只剩 ncpd 開著 slave，才看得到關閉 / so ncpd's close shows as HUP */

    double credit = 0, last = now(), last_stat = now();
    unsigned long sent = 0, recvd = 0;
    for (;;) {
        struct pollfd p[2] = { { m, POLLIN, 0 }, { c, POLLIN, 0 } };
        unsigned char buf[4097];
        double t1;
        int n;

        poll(p, 2, 1);                             /* 1 ms 節拍 / 1 ms tick */
        if ((p[0].revents & POLLHUP) && !(p[0].revents & POLLIN)) {   /* 沒有人開 slave = DTR 掉 / no opener = DTR down */
            if (dtr) { set_dtr(0); dtr = 0; dtr_down_at = now(); q_clear(); link_reset(); frn = 0;
                       fprintf(stderr, "plpbridge: dropped %d duplicate ACKs, added %d expanded ACKs, skipped %d ncpd retransmits, %d losses, resent %d\n", dropped, expanded, qdup, losses, resends); }
            usleep(2000);
        } else if (!dtr && !(p[0].revents & POLLHUP) && now() - dtr_down_at >= 0.5) {
            set_dtr(1); dtr = 1;                   /* DTR 至少掉 0.5 秒，模擬機才看得到 / hold DTR down >= 0.5 s so the emulator sees it */
        }
        t1 = now();
        credit += (t1 - last) * cps; last = t1;
        if (credit > 16) credit = 16;              /* 最多累積 16 個位元組（像 UART FIFO）/ at most a FIFO's worth */

        if (p[1].revents & (POLLIN | POLLHUP)) {   /* 模擬機 -> ncpd：直接轉 / emulator -> ncpd: pass through */
            static unsigned char out[sizeof buf * 32 + sizeof fr];
            int on = 0;
            n = read(c, buf, sizeof buf - 1);
            if (n <= 0) break;
            recvd += n;
            for (int k = 0; k < n; k++) frame_byte(buf[k], out, &on);
            if (on && write(m, out, on) < 0) break;
        }
        if (p[0].revents & POLLIN) {               /* ncpd -> 佇列 / ncpd -> queue */
            n = read(m, buf, sizeof buf);
            if (n > 0 && buf[0] == TIOCPKT_DATA) {
                if (getenv("PLPBRIDGE_STATS")) fprintf(stderr, "pty %.3f %d %02x%02x%02x%02x%02x\n", t1, n - 1, buf[1], buf[2], buf[3], n > 4 ? buf[4] : 0, n > 5 ? buf[5] : 0);
                for (int k = 1; k < n; k++) q_byte(buf[k]);
            } else if (n > 0 && getenv("PLPBRIDGE_STATS") && !(buf[0] & TIOCPKT_FLUSHWRITE)) {
                fprintf(stderr, "pkt %.3f ctl=%02x\n", t1, buf[0]);
            } else if (n > 0 && (buf[0] & TIOCPKT_FLUSHWRITE)) {
                if (getenv("PLPBRIDGE_STATS")) fprintf(stderr, "flush %.3f q=%d\n", t1, qd_n);
                q_clear();                         /* ncpd 清掉輸出：沒送的丟掉 / output flushed: drop unsent bytes */
            }
        }
        if (getenv("PLPBRIDGE_STATS") && t1 - last_stat >= 2) {   /* 每 2 秒的統計 / stats every 2 s */
            fprintf(stderr, "stat %.0f sent=%lu recvd=%lu acked=%d next=%d rec=%d losses=%d resent=%d dtr=%d\n",
                    t1, sent, recvd, lastack, tx_next, recover_to, losses, resends, dtr);
            last_stat = t1;
        }
        if (ack_con && ncpd_acked0) ack_con = 0;   /* ncpd 自己回了就不用補 / ncpd answered, nothing to do */
        if (ack_con && t1 - con_time > 0.3) {      /* 300 ms 內 ncpd 沒回才替它確認 / ACK only if ncpd did not within 300 ms */
            static const unsigned char ack0[] = { 0x16, 0x10, 0x02, 0x00, 0x10, 0x03, 0x00, 0x00 };
            q_frame(ack0, sizeof ack0);
            ack_con = 0;
            if (getenv("PLPBRIDGE_STATS")) fprintf(stderr, "con %.3f acked for ncpd\n", t1);
        }
        if (tx_next != ((lastack + 1) & 2047) && t1 - tx_time > 2.0) {   /* 2 秒沒進展：最後一個也掉了 / no progress for 2 s */
            start_recovery(); rec_wait = 0; tx_time = t1;
        }
        if (credit >= 1) {                         /* 佇列 -> 模擬機，依鮑率 / queue -> emulator, paced */
            int k = q_next(buf, (int)credit);
            if (k > 0) { if (write(c, buf, k) < 0) goto out; credit -= k; sent += k; }
            if (k > 0 && getenv("PLPBRIDGE_STATS") && cur_off >= cur.n) fprintf(stderr, "emu %.3f frame-done q=%d\n", t1, qd_n);
        }
    }
out:
    fprintf(stderr, "plpbridge: done\n");
    return 0;
}
