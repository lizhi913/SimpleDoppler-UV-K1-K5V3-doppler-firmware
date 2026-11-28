/* sim_gui.c —— 主机仿真实时窗口（Win32 原生：user32 + gdi32 + ws2_32）
 *
 * 一个进程三件事：
 *   1. 复用 sim_hw.c 的硬件桩 + 真实 gFrameBuffer[FRAME_LINES][LCD_WIDTH]，
 *      10 ms 一拍调 sim_run_ms(10) 驱动固件，按 6 倍最近邻放大到 768x336 画出来。
 *   2. 键盘：↑↓ / M / ESC|E / 空格(PTT) / 1(侧键1) / 2(侧键2)。
 *   3. 控制通道 127.0.0.1:8720，一行一条命令，脚本可按键 / 取样 / 截图。
 *
 * 帧缓冲位布局（st7565.h:27-28 + sim_hw.c:310-313）：
 *   pixel(x,y) = gFrameBuffer[y >> 3][x] 的 (y & 7) 位，1 = 点亮，56 行有效。
 *
 * 命令（大小写不敏感，回复一行）：
 *   KEY <UP|DOWN|MENU|EXIT|PTT|SIDE1|SIDE2> <hold_ms>   整键按下→保持→松开，回 OK KEY ...
 *   PRESS <name>      按下不松（回 OK PRESS ...），用于保持期间取样
 *   RELEASE <name>    松开（回 OK RELEASE ...）
 *   STATE             回一行 JSON
 *   DUMP [label]      当前帧写成 PNG 到 out/live/，回 OK <路径>
 *   CLOCK <days> <sec>  调 DOPPLER_SetClock（days = 2000-01-01 起的天数）
 *   WAIT <ms>         空转等 ms 毫秒（固件照常 tick），回 OK WAIT
 *   QUIT              关窗退出
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "sim.h"
#include "app/doppler.h"
#include "ui/ui.h"
#include "ui/helper.h"
#include "driver/st7565.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

/* ---------------- 常量 ---------------- */

#define SIM_SCALE   6
#define FB_W        LCD_WIDTH
#define FB_H        56
#define WIN_W       (FB_W * SIM_SCALE)
#define WIN_H       (FB_H * SIM_SCALE)
#define CTRL_PORT   8720

#define ACT_MAX     64
#define CMD_MAX     32
#define CLI_MAX     8
#define RX_MAX      1024

#define COL_ON      0x0060FF9Au   /* 荧光绿 */
#define COL_OFF     0x00080E0Bu   /* 深墨底 */

/* ---------------- 状态 ---------------- */

static HWND        g_hwnd;
static HDC         g_memdc;
static HBITMAP     g_bmp;
static uint32_t   *g_pix;
static uint8_t     g_fb_shadow[FRAME_LINES][FB_W];
static bool        g_fb_valid;

static bool        g_quit;
static uint64_t    g_last_real_ms;

static struct {
    bool     down;
    bool     swallow;     /* 开页那一下吞掉，不当作 MENU 事件下传 */
    uint32_t down_t10;
    bool     held_sent;
} g_key[KEY_INVALID];

static bool        g_gui_ptt;

/* 动作队列：due 用固件虚拟时钟（10 ms 单位） */
typedef enum { A_PRESS = 1, A_RELEASE, A_WAIT } act_kind_t;
typedef struct { uint32_t due; uint8_t kind; uint8_t key; } act_t;

static act_t       g_act[ACT_MAX];
static int         g_act_n;
static bool        g_batch_busy;
static SOCKET      g_batch_sock = INVALID_SOCKET;
static char        g_batch_reply[192];

typedef struct { SOCKET s; char line[224]; } cmd_t;
static cmd_t       g_cmd[CMD_MAX];
static int         g_cmd_head;
static int         g_cmd_n;

typedef struct { SOCKET s; char buf[RX_MAX]; size_t n; } cli_t;
static cli_t       g_cli[CLI_MAX];
static SOCKET      g_listen = INVALID_SOCKET;

static char        g_live_dir[MAX_PATH];   /* 正斜杠，可直接进 JSON */
static char        g_table_path[MAX_PATH];
static bool        g_table_ok;
static uint16_t    g_table_count;
static char        g_title_last[256];

/* ---------------- 小工具 ---------------- */

static const char *js(bool v) { return v ? "true" : "false"; }

static const char *page_name(uint8_t ph)
{
    switch (ph) {
    case DPH_PHASE_READY: return "READY";
    case DPH_PHASE_RUN:   return "TRACK";
    case DPH_PHASE_DONE:  return "DONE";
    case DPH_PHASE_EMPTY: return "EMPTY";
    case DPH_PHASE_PRE:   return "PRE";
    case DPH_PHASE_POST:  return "POST";
    case DPH_PHASE_EXT:   return "EXT";
    default:              return "OFF";
    }
}

static bool carrier_now(void)
{
    int i = sim_find_last(EV_RADIO);
    return (i >= 0) && (g_ev[i].a == 1);
}

static bool ptt_now(void)
{
    return g_gui_ptt || carrier_now() || DOPPLER_Side1Held();
}

static void fwd_slashes(char *s)
{
    for (; *s; ++s)
        if (*s == '\\') *s = '/';
}

/* ---------------- 按键注入（与 sim_main.c:163-232 同口径） ---------------- */

static void key_apply(KEY_Code_t k, bool press, bool held)
{
    if ((unsigned)k >= (unsigned)KEY_INVALID) return;

    if (k == KEY_MENU && press && !held) {
        if (!DOPPLER_IsActive() && !DOPPLER_ExtActive()) {
            DOPPLER_Start();
            g_key[k].swallow  = true;
            g_key[k].held_sent = true;
            return;                       /* 这一下只负责开页 */
        }
    }

    if (k == KEY_PTT) {
        if (press) {
            g_gui_ptt = true;
            sim_ptt_intent(true);
            DOPPLER_ProcessKeys(KEY_PTT, true, false);
        } else {
            g_gui_ptt = false;
            sim_ptt_intent(false);
            DOPPLER_ProcessKeys(KEY_PTT, false, false);
        }
        return;
    }

    if (k == KEY_SIDE1) {
        if (press && !held) {
            sim_ptt_intent(true);
            DOPPLER_KeySide1(true);
        } else if (held) {
            DOPPLER_KeySide1(true);
        } else {
            DOPPLER_KeySide1(false);
            sim_ptt_intent(false);
            g_gui_ptt = false;
        }
        return;
    }

    if (k == KEY_SIDE2) {
        if (!held) DOPPLER_KeySide2(press);
        return;
    }

    DOPPLER_ProcessKeys(k, press, held);
}

/* GUI / 协议共用入口：带按住/松开状态机 */
static void key_down(KEY_Code_t k)
{
    if ((unsigned)k >= (unsigned)KEY_INVALID) return;
    if (g_key[k].down) return;
    g_key[k].down     = true;
    g_key[k].down_t10 = sim_now10();
    g_key[k].held_sent = false;
    g_key[k].swallow  = false;
    key_apply(k, true, false);
}

static void key_up(KEY_Code_t k)
{
    if ((unsigned)k >= (unsigned)KEY_INVALID) return;
    if (!g_key[k].down) return;
    g_key[k].down = false;
    if (g_key[k].swallow) {
        g_key[k].swallow = false;
        return;
    }
    g_key[k].held_sent = false;
    key_apply(k, false, false);
}

static void release_all_keys(void)
{
    for (unsigned k = 0; k < (unsigned)KEY_INVALID; ++k)
        key_up((KEY_Code_t)k);
}

static const struct { const char *name; KEY_Code_t code; } g_keymap[] = {
    { "UP",    KEY_UP    },
    { "DOWN",  KEY_DOWN  },
    { "MENU",  KEY_MENU  },
    { "EXIT",  KEY_EXIT  },
    { "PTT",   KEY_PTT   },
    { "SIDE1", KEY_SIDE1 },
    { "SIDE2", KEY_SIDE2 },
    { "F",     KEY_F     },
    { "STAR",  KEY_STAR  },
    { "ZERO",  KEY_0     },
};

static bool key_by_name(const char *n, KEY_Code_t *out)
{
    for (size_t i = 0; i < sizeof(g_keymap) / sizeof(g_keymap[0]); ++i) {
        if (_stricmp(n, g_keymap[i].name) == 0) { *out = g_keymap[i].code; return true; }
    }
    return false;
}

/* ---------------- 画面 ---------------- */

static void splash_draw(void)
{
    /* 版面按固件真字模算：FONT_SMALL_WIDTH=6，helper.c 的步进是 6+1=7 px
     * （sim_hw.c:337）。可用宽 128-4=124 → 一行最多 17 个字符，超了就贴到
     * 右边界外面去。字号步进别按 6 算，那是旧的假字模。 */
    UI_PrintStringSmallBold("SIMPLE DOPPLER", 4, 127, 0);
    UI_PrintStringSmallNormal("WIN32 10MS TICK", 4, 127, 1);
    UI_PrintStringSmallNormal("M  OPEN / RUN", 4, 127, 2);
    UI_PrintStringSmallNormal("M 500MS PRE AOS", 4, 127, 3);
    UI_PrintStringSmallNormal("UP/DOWN CHANNEL", 4, 127, 4);
    UI_PrintStringSmallNormal("SPC=PTT 1/2=SIDE", 4, 127, 5);
    UI_PrintStringSmallNormal(g_table_ok ? "TABLE OK" : "TABLE MISSING", 4, 127, 6);
}

static void fb_draw(void)
{
    memset(gFrameBuffer, 0, sizeof(gFrameBuffer));
    if (DOPPLER_IsActive() || DOPPLER_ExtActive() || gScreenToDisplay == DISPLAY_DOPPLER)
        UI_DisplayDoppler();
    else
        splash_draw();
}

static void blit(void)
{
    if ((memcmp(g_fb_shadow, gFrameBuffer, sizeof(g_fb_shadow)) == 0) && g_fb_valid)
        return;
    memcpy(g_fb_shadow, gFrameBuffer, sizeof(g_fb_shadow));
    g_fb_valid = true;

    for (int y = 0; y < FB_H; ++y) {
        const uint8_t *row = gFrameBuffer[y >> 3];
        for (int x = 0; x < FB_W; ++x) {
            uint32_t c = (((row[x] >> (y & 7)) & 1u) != 0) ? COL_ON : COL_OFF;
            uint32_t *d = g_pix + (size_t)(y * SIM_SCALE) * WIN_W + x * SIM_SCALE;
            for (int sy = 0; sy < SIM_SCALE; ++sy) {
                uint32_t *p = d + (size_t)sy * WIN_W;
                for (int sx = 0; sx < SIM_SCALE; ++sx) p[sx] = c;
            }
        }
    }

    if (!g_hwnd) return;
    HDC dc = GetDC(g_hwnd);
    if (dc) {
        BitBlt(dc, 0, 0, WIN_W, WIN_H, g_memdc, 0, 0, SRCCOPY);
        ReleaseDC(g_hwnd, dc);
    }
}

static void update_title(void)
{
    char t[256];
    char pg[24];
    if (!g_hwnd) return;
    lstrcpynA(pg, DOPPLER_IsActive() ? page_name(DPH_PhaseGet()) : "IDLE", (int)sizeof(pg));
    _snprintf_s(t, sizeof(t), _TRUNCATE,
                "SimpleDoppler SIM  |  %s  |  %.4f MHz  |  PTT:%s  |  %s",
                pg, g_chip.freq10 / 100000.0, ptt_now() ? "ON" : "off",
                g_batch_busy ? "BUSY" : "127.0.0.1:8720");
    if (lstrcmpA(t, g_title_last) != 0) {
        lstrcpynA(g_title_last, t, (int)sizeof(g_title_last));
        SetWindowTextA(g_hwnd, t);
    }
}

/* ---------------- PNG（灰度→RGB，zlib stored 块，零依赖） ---------------- */

static uint32_t g_crc_tab[256];

static void crc_init(void)
{
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        g_crc_tab[i] = c;
    }
}

static uint32_t crc_upd(uint32_t crc, const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; ++i) crc = g_crc_tab[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
    return crc;
}

static uint32_t adler32_buf(const uint8_t *p, size_t n)
{
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; ++i) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

static int png_write(const char *path)
{
    const size_t rowbytes = 1u + (size_t)WIN_W * 3u;
    const size_t rawlen   = rowbytes * (size_t)WIN_H;
    uint8_t *raw = (uint8_t *)malloc(rawlen);
    if (!raw) return 0;

    size_t o = 0;
    for (int y = 0; y < WIN_H; ++y) {
        raw[o++] = 0;                       /* filter: none */
        const int sy = y / SIM_SCALE;
        const uint8_t *fbr = gFrameBuffer[sy >> 3];
        for (int x = 0; x < WIN_W; ++x) {
            const int sx = x / SIM_SCALE;
            const uint8_t lit = (uint8_t)((fbr[sx] >> (sy & 7)) & 1u);
            raw[o++] = lit ? 0x7A : 0x0B;
            raw[o++] = lit ? 0xFF : 0x10;
            raw[o++] = lit ? 0x9A : 0x0B;
        }
    }

    const size_t nblk   = (rawlen + 65534u) / 65535u;
    const size_t zlen   = 2u + nblk * 5u + rawlen + 4u;
    uint8_t *z = (uint8_t *)malloc(zlen);
    if (!z) { free(raw); return 0; }
    size_t zz = 0;
    z[zz++] = 0x78;                        /* zlib: deflate, 32K, no dict */
    z[zz++] = 0x01;
    for (size_t off = 0; off < rawlen; off += 65535u) {
        size_t n = rawlen - off;
        if (n > 65535u) n = 65535u;
        const int last = (off + n >= rawlen);
        z[zz++] = (uint8_t)(last ? 1 : 0);
        z[zz++] = (uint8_t)(n & 0xFFu);
        z[zz++] = (uint8_t)(n >> 8);
        z[zz++] = (uint8_t)(~n & 0xFFu);
        z[zz++] = (uint8_t)((~n >> 8) & 0xFFu);
        memcpy(z + zz, raw + off, n);
        zz += n;
    }
    be32(z + zz, adler32_buf(raw, rawlen));
    zz += 4;
    free(raw);

    FILE *f = fopen(path, "wb");
    if (!f) { free(z); return 0; }
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    fwrite(sig, 1, 8, f);

    uint8_t ihdr[13];
    be32(ihdr + 0, (uint32_t)WIN_W);
    be32(ihdr + 4, (uint32_t)WIN_H);
    ihdr[8] = 8;   /* bit depth */
    ihdr[9] = 2;   /* colour type: truecolour */
    ihdr[10] = ihdr[11] = ihdr[12] = 0;

    uint8_t hdr[8];
    uint32_t crc;

    be32(hdr, 13); memcpy(hdr + 4, "IHDR", 4);
    fwrite(hdr, 1, 8, f); fwrite(ihdr, 1, 13, f);
    crc = crc_upd(0xFFFFFFFFu, (const uint8_t *)"IHDR", 4);
    crc = crc_upd(crc, ihdr, 13) ^ 0xFFFFFFFFu;
    be32(hdr, crc); fwrite(hdr, 1, 4, f);

    be32(hdr, (uint32_t)zz); memcpy(hdr + 4, "IDAT", 4);
    fwrite(hdr, 1, 8, f); fwrite(z, 1, zz, f);
    crc = crc_upd(0xFFFFFFFFu, (const uint8_t *)"IDAT", 4);
    crc = crc_upd(crc, z, zz) ^ 0xFFFFFFFFu;
    be32(hdr, crc); fwrite(hdr, 1, 4, f);
    free(z);

    be32(hdr, 0); memcpy(hdr + 4, "IEND", 4);
    fwrite(hdr, 1, 8, f);
    crc = crc_upd(0xFFFFFFFFu, (const uint8_t *)"IEND", 4) ^ 0xFFFFFFFFu;
    be32(hdr, crc); fwrite(hdr, 1, 4, f);

    fclose(f);
    return 1;
}

static int dump_frame(const char *label, char *out_path, size_t cap)
{
    SYSTEMTIME st;
    char name[128];
    fb_draw();
    blit();
    GetLocalTime(&st);
    if (label && *label) {
        char safe[40];
        size_t j = 0;
        for (size_t i = 0; label[i] && j + 1 < sizeof(safe); ++i) {
            char c = label[i];
            safe[j++] = ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                         (c >= '0' && c <= '9') || c == '-' || c == '_') ? c : '_';
        }
        safe[j] = 0;
        _snprintf_s(name, sizeof(name), _TRUNCATE, "%04u%02u%02u-%02u%02u%02u-%03u_%s.png",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                    st.wMilliseconds, safe);
    } else {
        _snprintf_s(name, sizeof(name), _TRUNCATE, "%04u%02u%02u-%02u%02u%02u-%03u.png",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                    st.wMilliseconds);
    }
    _snprintf_s(out_path, cap, _TRUNCATE, "%s/%s", g_live_dir, name);
    if (!png_write(out_path)) return 0;
    return 1;
}

/* ---------------- STATE ---------------- */

static void build_state(char *out, size_t cap)
{
    const uint8_t ph  = DPH_PhaseGet();
    const uint8_t ext = DOPPLER_ExtState();
    const bool act    = DOPPLER_IsActive();
    const uint8_t scr = (uint8_t)gScreenToDisplay;
    const uint8_t req = (uint8_t)gRequestDisplayScreen;
    const bool hdr    = (ext & 0x04u) != 0;

    _snprintf_s(out, cap, _TRUNCATE,
        "{\"phase\":%u,\"page\":\"%s\",\"active\":%s,\"ext_active\":%s,"
        "\"armed\":%s,\"tracking\":%s,\"done\":%s,\"hdr_valid\":%s,"
        "\"freq_hz\":%u,\"freq_mhz\":%.4f,\"chip_freq10\":%u,"
        "\"ptt_down\":%s,\"ptt_carrier\":%s,\"side1_held\":%s,"
        "\"t10\":%u,\"t_ms\":%u,\"screen\":%u,\"reg_screen\":%u,"
        "\"table\":\"%s\",\"table_ok\":%s,\"table_count\":%u,"
        "\"live_dir\":\"%s\",\"port\":%u}",
        (unsigned)ph, act ? page_name(ph) : "IDLE",
        js(act), js(DOPPLER_ExtActive()),
        js((ext & 0x08u) != 0), js(ph == DPH_PHASE_RUN), js(ph == DPH_PHASE_DONE),
        js(hdr),
        (unsigned)(g_chip.freq10 * 10u), g_chip.freq10 / 100000.0, (unsigned)g_chip.freq10,
        js(ptt_now()), js(carrier_now()), js(DOPPLER_Side1Held()),
        (unsigned)sim_now10(), (unsigned)sim_now_ms(), (unsigned)scr, (unsigned)req,
        g_table_path, js(g_table_ok), (unsigned)g_table_count,
        g_live_dir, (unsigned)CTRL_PORT);
}

/* ---------------- 网络 ---------------- */

static void sock_line(SOCKET s, const char *fmt, ...)
{
    char buf[640];
    va_list ap;
    int n;
    if (s == INVALID_SOCKET) return;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(buf) - 2) n = (int)sizeof(buf) - 2;
    buf[n++] = '\n';
    send(s, buf, n, 0);
}

static void cli_close(int i)
{
    if (g_cli[i].s != INVALID_SOCKET) closesocket(g_cli[i].s);
    g_cli[i].s = INVALID_SOCKET;
    g_cli[i].n = 0;
    if (g_batch_sock == g_cli[i].s) { g_batch_sock = INVALID_SOCKET; g_batch_reply[0] = 0; }
}

static void cli_add(SOCKET s)
{
    for (int i = 0; i < CLI_MAX; ++i) {
        if (g_cli[i].s == INVALID_SOCKET) {
            g_cli[i].s = s;
            g_cli[i].n = 0;
            u_long nb = 1;
            ioctlsocket(s, FIONBIO, &nb);
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&(int){ 1 }, sizeof(int));
            return;
        }
    }
    closesocket(s);
}

static void queue_cmd(SOCKET s, const char *line)
{
    if (g_cmd_n >= CMD_MAX) { sock_line(s, "ERR queue full"); return; }
    cmd_t *c = &g_cmd[(g_cmd_head + g_cmd_n) % CMD_MAX];
    lstrcpynA(c->line, line, (int)sizeof(c->line));
    c->s = s;
    g_cmd_n++;
}

static void net_poll(void)
{
    fd_set rd;
    SOCKET maxfd = INVALID_SOCKET;
    struct timeval tv = { 0, 0 };
    int n;

    FD_ZERO(&rd);
    if (g_listen != INVALID_SOCKET) { FD_SET(g_listen, &rd); maxfd = g_listen; }
    for (int i = 0; i < CLI_MAX; ++i) {
        if (g_cli[i].s != INVALID_SOCKET) {
            FD_SET(g_cli[i].s, &rd);
            if (g_cli[i].s > maxfd) maxfd = g_cli[i].s;
        }
    }
    if (maxfd == INVALID_SOCKET) return;
    n = select((int)maxfd + 1, &rd, NULL, NULL, &tv);
    if (n <= 0) return;

    if (g_listen != INVALID_SOCKET && FD_ISSET(g_listen, &rd)) {
        SOCKET c = accept(g_listen, NULL, NULL);
        if (c != INVALID_SOCKET) cli_add(c);
    }

    for (int i = 0; i < CLI_MAX; ++i) {
        if (g_cli[i].s == INVALID_SOCKET) continue;
        if (!FD_ISSET(g_cli[i].s, &rd)) continue;
        int got = recv(g_cli[i].s, g_cli[i].buf + g_cli[i].n,
                       (int)(sizeof(g_cli[i].buf) - g_cli[i].n - 1), 0);
        if (got <= 0) { cli_close(i); continue; }
        g_cli[i].n += (size_t)got;
        g_cli[i].buf[g_cli[i].n] = 0;
        for (;;) {
            char *nl = strchr(g_cli[i].buf, '\n');
            if (!nl) break;
            size_t len = (size_t)(nl - g_cli[i].buf);
            char line[224];
            if (len >= sizeof(line)) len = sizeof(line) - 1;
            memcpy(line, g_cli[i].buf, len);
            line[len] = 0;
            while (len && (line[len - 1] == '\r' || line[len - 1] == ' ')) line[--len] = 0;
            memmove(g_cli[i].buf, nl + 1, g_cli[i].n - (size_t)(nl - g_cli[i].buf) - 1);
            g_cli[i].n -= (size_t)(nl - g_cli[i].buf) + 1;
            g_cli[i].buf[g_cli[i].n] = 0;
            if (*line) queue_cmd(g_cli[i].s, line);
        }
        if (g_cli[i].n >= sizeof(g_cli[i].buf) - 1) g_cli[i].n = 0;   /* 超长行丢弃 */
    }
}

/* ---------------- 动作队列 ---------------- */

static void act_push(uint32_t due, uint8_t kind, uint8_t key)
{
    if (g_act_n >= ACT_MAX) return;
    g_act[g_act_n].due  = due;
    g_act[g_act_n].kind = kind;
    g_act[g_act_n].key  = key;
    g_act_n++;
}

static void batch_finish(void)
{
    g_batch_busy = false;
    if (g_batch_reply[0]) sock_line(g_batch_sock, "%s", g_batch_reply);
    g_batch_reply[0] = 0;
    g_batch_sock = INVALID_SOCKET;
}

/* ---------------- 命令 ---------------- */

static void cmd_state(SOCKET s, const char *tag)
{
    char j[1024];
    build_state(j, sizeof(j));
    sock_line(s, "%s", j);
    (void)tag;
}

static void handle_cmd(const char *line, SOCKET s)
{
    char verb[16] = { 0 };
    char a1[40]   = { 0 };
    long a2 = 0;
    int used = 0;

    if (sscanf(line, "%15s%n", verb, &used) != 1) return;

    if (_stricmp(verb, "STATE") == 0) {
        cmd_state(s, line);
        return;
    }
    if (_stricmp(verb, "DUMP") == 0) {
        char label[40] = { 0 };
        char path[MAX_PATH + 64];
        sscanf(line + used, "%39s", label);
        if (!dump_frame(label, path, sizeof(path))) { sock_line(s, "ERR dump failed"); return; }
        sock_line(s, "OK %s", path);
        return;
    }
    if (_stricmp(verb, "QUIT") == 0) {
        sock_line(s, "OK BYE");
        g_quit = true;
        return;
    }
    if (_stricmp(verb, "CLOCK") == 0) {
        unsigned long d = 0, sec = 0;
        if (sscanf(line + used, "%lu %lu", &d, &sec) != 2) { sock_line(s, "ERR CLOCK <days> <sec>"); return; }
        if (DOPPLER_SetClock((uint32_t)d, (uint32_t)sec)) sock_line(s, "OK CLOCK %lu %lu", d, sec);
        else sock_line(s, "ERR clock rejected");
        return;
    }
    if (_stricmp(verb, "WAIT") == 0) {
        if (sscanf(line + used, "%ld", &a2) != 1 || a2 < 0) { sock_line(s, "ERR WAIT <ms>"); return; }
        g_batch_busy = true;
        g_batch_sock = s;
        _snprintf_s(g_batch_reply, sizeof(g_batch_reply), _TRUNCATE, "OK WAIT %ld", a2);
        act_push(sim_now10() + (uint32_t)((a2 + 9) / 10), A_WAIT, 0);
        return;
    }
    if (_stricmp(verb, "PRESS") == 0 || _stricmp(verb, "RELEASE") == 0) {
        KEY_Code_t k;
        if (sscanf(line + used, "%39s", a1) != 1 || !key_by_name(a1, &k)) {
            sock_line(s, "ERR unknown key");
            return;
        }
        if (_stricmp(verb, "PRESS") == 0) key_down(k); else key_up(k);
        sock_line(s, "OK %s %s", _stricmp(verb, "PRESS") == 0 ? "PRESS" : "RELEASE", a1);
        return;
    }
    if (_stricmp(verb, "KEY") == 0) {
        KEY_Code_t k;
        long hold = 60;
        if (sscanf(line + used, "%39s %ld", a1, &hold) != 2 || !key_by_name(a1, &k)) {
            sock_line(s, "ERR usage: KEY <UP|DOWN|MENU|EXIT|PTT|SIDE1|SIDE2> <hold_ms>");
            return;
        }
        if (hold < 0) hold = 0;
        if (hold > 20000) hold = 20000;
        if (g_batch_busy) { sock_line(s, "ERR busy"); return; }
        g_batch_busy = true;
        g_batch_sock = s;
        _snprintf_s(g_batch_reply, sizeof(g_batch_reply), _TRUNCATE, "OK KEY %s %ld", a1, hold);
        act_push(sim_now10(), A_PRESS, (uint8_t)k);
        act_push(sim_now10() + (uint32_t)((hold + 9) / 10 ? (hold + 9) / 10 : 1), A_RELEASE, (uint8_t)k);
        return;
    }

    sock_line(s, "ERR unknown command: %s", verb);
}

static void pump_cmds(void)
{
    while (g_cmd_n > 0 && g_act_n == 0) {
        cmd_t c = g_cmd[g_cmd_head];
        g_cmd_head = (g_cmd_head + 1) % CMD_MAX;
        g_cmd_n--;
        if (c.s != INVALID_SOCKET) handle_cmd(c.line, c.s);
        break;
    }
}

static void pump_actions(void)
{
    const uint32_t t = sim_now10();
    while (g_act_n > 0 && g_act[0].due <= t) {
        act_t a = g_act[0];
        memmove(&g_act[0], &g_act[1], (size_t)(g_act_n - 1) * sizeof(act_t));
        g_act_n--;
        if (a.kind == A_PRESS)        key_down((KEY_Code_t)a.key);
        else if (a.kind == A_RELEASE) key_up((KEY_Code_t)a.key);
    }
    if (g_batch_busy && g_act_n == 0) batch_finish();
}

/* 长按：按住 500 ms 才算 held，之后每 100 ms 重复一条。
 * 阈值不能取 sim_main.c 里测试脚本那套 20 ms —— 真人点一下 M 就是 50~120 ms，
 * 20 ms 就发 held 的话，每一次点按都会被固件当成“长按”：M 轻点进不了 READY↔RUN
 * 的切换，UP/DOWN 还会额外多切一格（按下切一格、held 再切一格，看着像没反应）。 */
#define GUI_HOLD_10MS      50u
#define GUI_HOLD_REPEAT_10MS 10u

static void scan_held(void)
{
    static uint32_t held_last[KEY_INVALID];
    const uint32_t t = sim_now10();
    for (unsigned k = 0; k < (unsigned)KEY_INVALID; ++k) {
        if (!g_key[k].down || g_key[k].swallow) continue;
        if (!g_key[k].held_sent) {
            if (t - g_key[k].down_t10 < GUI_HOLD_10MS) continue;
            g_key[k].held_sent = true;
            held_last[k] = t;
            key_apply((KEY_Code_t)k, true, true);
        } else {
            if (t - held_last[k] < GUI_HOLD_REPEAT_10MS) continue;
            held_last[k] = t;
            key_apply((KEY_Code_t)k, true, true);
        }
    }
}

/* ---------------- 窗口 ---------------- */

static void gui_key_event(int vk, bool down)
{
    KEY_Code_t k = KEY_INVALID;
    switch (vk) {
    case VK_UP:     k = KEY_UP;    break;
    case VK_DOWN:   k = KEY_DOWN;  break;
    case 'M':       k = KEY_MENU;  break;
    case VK_ESCAPE:
    case 'E':       k = KEY_EXIT;  break;
    case VK_SPACE:  k = KEY_PTT;   break;
    case '1':       k = KEY_SIDE1; break;
    case '2':       k = KEY_SIDE2; break;
    default: return;
    }
    if (down) key_down(k); else key_up(k);
}

static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_TIMER:
        if (wp == 1) {
            uint64_t now = GetTickCount64();
            uint32_t due = (uint32_t)((now - g_last_real_ms) / 10u);
            if (due < 1) due = 1;
            if (due > 20) due = 20;             /* 卡住之后不追帧，避免一次补太多 */
            g_last_real_ms += (uint64_t)due * 10u;
            for (uint32_t i = 0; i < due; ++i) {
                sim_run_ms(10);
                pump_actions();
                scan_held();
            }
            net_poll();
            pump_cmds();
            fb_draw();
            blit();
            update_title();
            if (g_quit) PostMessageA(h, WM_CLOSE, 0, 0);
        }
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if ((lp & (1 << 30)) == 0) gui_key_event((int)wp, true);   /* 滤掉自动重复 */
        return 0;

    case WM_KEYUP:
    case WM_SYSKEYUP:
        gui_key_event((int)wp, false);
        return 0;

    case WM_KILLFOCUS:
        release_all_keys();                    /* 失焦不抢焦点，只把按住的键松开 */
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        BitBlt(dc, 0, 0, WIN_W, WIN_H, g_memdc, 0, 0, SRCCOPY);
        EndPaint(h, &ps);
        return 0;
    }

    case WM_CLOSE:
        DestroyWindow(h);
        return 0;

    case WM_DESTROY:
        g_hwnd = NULL;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

static int gui_open(HINSTANCE inst)
{
    WNDCLASSEXA wc;
    RECT r;
    BITMAPINFO bi;
    HDC screen;

    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = "SimGuiWnd";
    if (!RegisterClassExA(&wc)) return 0;

    r.left = 0; r.top = 0; r.right = WIN_W; r.bottom = WIN_H;
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX), FALSE);

    g_hwnd = CreateWindowExA(0, "SimGuiWnd", "SimpleDoppler SIM",
                             (WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX)),
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             r.right - r.left, r.bottom - r.top,
                             NULL, NULL, inst, NULL);
    if (!g_hwnd) return 0;

    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = WIN_W;
    bi.bmiHeader.biHeight      = -WIN_H;
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    screen = GetDC(NULL);
    g_memdc = CreateCompatibleDC(screen);
    g_bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, (void **)&g_pix, NULL, 0);
    ReleaseDC(NULL, screen);
    if (!g_memdc || !g_bmp || !g_pix) return 0;
    SelectObject(g_memdc, g_bmp);

    ShowWindow(g_hwnd, SW_SHOW);
    UpdateWindow(g_hwnd);
    SetTimer(g_hwnd, 1, 10, NULL);
    return 1;
}

/* ---------------- 初始化 ---------------- */

static void strip1(char *p)
{
    char *s = strrchr(p, '\\');
    if (s) *s = 0;
}

static void path_init(void)
{
    char exe[MAX_PATH] = { 0 };
    char out_dir[MAX_PATH] = { 0 };
    char sim_dir[MAX_PATH] = { 0 };

    GetModuleFileNameA(NULL, exe, (int)sizeof(exe));
    strip1(exe);                               /* .../sim/out/gui/sim_gui.exe → .../sim/out/gui */
    lstrcpynA(out_dir, exe, (int)sizeof(out_dir));
    strip1(out_dir);                           /* → .../sim/out */
    lstrcpynA(sim_dir, out_dir, (int)sizeof(sim_dir));
    strip1(sim_dir);                           /* → .../sim */

    _snprintf_s(g_live_dir, sizeof(g_live_dir), _TRUNCATE, "%s\\live", out_dir);
    CreateDirectoryA(g_live_dir, NULL);
    _snprintf_s(g_table_path, sizeof(g_table_path), _TRUNCATE, "%s\\data\\table_sim.bin", sim_dir);

    const char *env = getenv("SIM_GUI_LIVE");
    if (env && *env) {
        lstrcpynA(g_live_dir, env, (int)sizeof(g_live_dir));
        CreateDirectoryA(g_live_dir, NULL);
    }
    const char *tbl = getenv("SIM_GUI_TABLE");
    if (tbl && *tbl) lstrcpynA(g_table_path, tbl, (int)sizeof(g_table_path));

    fwd_slashes(g_live_dir);
    fwd_slashes(g_table_path);
}

static bool table_probe(void)
{
    const uint8_t *p = sim_flash_const() + DPH_BASE_ADDR;
    uint8_t hdr[16];
    memcpy(hdr, p, sizeof(hdr));
    if (memcmp(hdr, "DPT1", 4) != 0) return false;
    g_table_count = (uint16_t)hdr[5];   /* dph_header_t: magic[4],version,count */
    return g_table_count > 0;
}

static int net_init(void)
{
    WSADATA wsa;
    struct sockaddr_in ad;
    int one = 1;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 0;
    g_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_listen == INVALID_SOCKET) return 0;
    setsockopt(g_listen, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof(one));
    memset(&ad, 0, sizeof(ad));
    ad.sin_family      = AF_INET;
    ad.sin_port        = htons(CTRL_PORT);
    ad.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(g_listen, (const struct sockaddr *)&ad, sizeof(ad)) != 0) {
        closesocket(g_listen);
        g_listen = INVALID_SOCKET;
        return 0;
    }
    if (listen(g_listen, 8) != 0) {
        closesocket(g_listen);
        g_listen = INVALID_SOCKET;
        return 0;
    }
    u_long nb = 1;
    ioctlsocket(g_listen, FIONBIO, &nb);
    for (int i = 0; i < CLI_MAX; ++i) g_cli[i].s = INVALID_SOCKET;
    return 1;
}

static int gui_main(HINSTANCE inst)
{
    MSG msg;

    SetProcessDPIAware();
    if (!getenv("SIM_GUI_LOG")) freopen("NUL", "w", stdout);   /* 硬件事件不刷屏 */
    crc_init();
    path_init();

    for (unsigned k = 0; k < (unsigned)KEY_INVALID; ++k) g_key[k].down = false;

    sim_radio_init(14580000u, 14599000u, 0);
    g_table_ok = sim_flash_load(g_table_path, DPH_BASE_ADDR, 0x00010000u) && table_probe();

    if (!net_init()) {
        MessageBoxA(NULL, "控制端口 127.0.0.1:8720 绑定失败（另一个 sim_gui 还在跑？）",
                    "SimpleDoppler SIM", MB_ICONERROR | MB_OK);
        return 1;
    }
    if (!gui_open(inst)) {
        MessageBoxA(NULL, "创建窗口失败", "SimpleDoppler SIM", MB_ICONERROR | MB_OK);
        return 1;
    }

    g_last_real_ms = GetTickCount64();
    fb_draw();
    blit();
    update_title();

    while (!g_quit && GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    release_all_keys();
    KillTimer(g_hwnd, 1);
    if (g_listen != INVALID_SOCKET) closesocket(g_listen);
    for (int i = 0; i < CLI_MAX; ++i) cli_close(i);
    WSACleanup();
    return 0;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    (void)prev; (void)cmdline; (void)show;
    return gui_main(inst);
}

int main(void)
{
    return gui_main(GetModuleHandleA(NULL));
}
