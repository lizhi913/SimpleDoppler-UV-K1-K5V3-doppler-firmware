/* 宿主端假电台的"硬件"侧：doppler.c 引用到的每一个外部符号都在这里落地。
 *
 * 三条原则：
 *  1. 只做"记录 + 最小模型"，绝不替固件做决定；
 *  2. 数字口径与原固件一致（freq10 = 10 Hz 单位，tone10 = 0.1 Hz 单位）；
 *  3. 凡是"真机行为未知"的地方，代码里写清楚这是推测。
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "sim.h"

/* 真头：与 doppler.c 完全同一份，函数签名由编译器把关 */
#include "app/doppler.h"
#include "app/common.h"
#include "app/generic.h"
#include "audio.h"
#include "bitmaps.h"
#include "dcs.h"
#include "driver/crc.h"
#include "driver/gpio.h"
#include "font.h"
#include "driver/backlight.h"
#include "driver/bk4819.h"
#include "driver/py25q16.h"
#include "driver/st7565.h"
#include "frequencies.h"
#include "functions.h"
#include "helper/battery.h"
#include "misc.h"
#include "radio.h"
#include "scheduler.h"
#include "settings.h"
#include "ui/helper.h"
#include "ui/ui.h"

/* ================================================================= */
/* 事件记录器                                                        */
/* ================================================================= */

sim_ev_t g_ev[SIM_MAX_EV];
uint32_t g_ev_n = 0;

const char *sim_ev_name(ev_kind_t k)
{
    switch (k)
    {
        case EV_RX_FREQ:    return "RX_FREQ";
        case EV_TX_FREQ:    return "TX_FREQ";
        case EV_CTCSS:      return "CTCSS";
        case EV_CTCSS_OFF:  return "CTCSS_OFF";
        case EV_SQUELCH:    return "SQUELCH";
        case EV_POWER:      return "POWER";
        case EV_FRONTEND:   return "FRONTEND";
        case EV_AUDIO:      return "AUDIO";
        case EV_DISPLAY:    return "DISPLAY";
        case EV_FLASH:      return "FLASH";
        case EV_RADIO:      return "RADIO";
        case EV_APP:        return "APP";
        case EV_PA:         return "PA";
        default:            return "?";
    }
}

void sim_emit(ev_kind_t kind, int32_t a, int32_t b)
{
    if (g_ev_n < SIM_MAX_EV)
    {
        g_ev[g_ev_n].t10  = sim_now10();
        g_ev[g_ev_n].kind = (uint8_t)kind;
        g_ev[g_ev_n].a    = a;
        g_ev[g_ev_n].b    = b;
        g_ev_n++;
    }

    printf("t=%7ums  %-9s %ld", (unsigned)(sim_now10() * 10u), sim_ev_name(kind), (long)a);
    if (b != 0)
        printf("  (%ld)", (long)b);
    printf("\n");
    fflush(stdout);
}

void sim_mark(const char *what)
{
    if (g_ev_n < SIM_MAX_EV)
    {
        g_ev[g_ev_n].t10  = sim_now10();
        g_ev[g_ev_n].kind = (uint8_t)EV_APP;
        g_ev[g_ev_n].a    = -1;
        g_ev[g_ev_n].b    = 0;
        g_ev_n++;
    }
    printf("t=%7ums  ---- %s\n", (unsigned)(sim_now10() * 10u), what);
    fflush(stdout);
}

void sim_note(const char *fmt, ...)
{
    va_list ap;

    printf("# ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

int sim_find(ev_kind_t kind, uint32_t from)
{
    for (uint32_t i = from; i < g_ev_n; i++)
        if (g_ev[i].kind == (uint8_t)kind)
            return (int)i;
    return -1;
}

int sim_find_last(ev_kind_t kind)
{
    for (uint32_t i = g_ev_n; i > 0u; i--)
        if (g_ev[i - 1u].kind == (uint8_t)kind)
            return (int)(i - 1u);
    return -1;
}

uint32_t sim_count(ev_kind_t kind)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < g_ev_n; i++)
        if (g_ev[i].kind == (uint8_t)kind)
            n++;
    return n;
}

uint32_t sim_count_range(ev_kind_t kind, uint32_t from_t10, uint32_t to_t10)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < g_ev_n; i++)
        if (g_ev[i].kind == (uint8_t)kind
            && g_ev[i].t10 >= from_t10 && g_ev[i].t10 <= to_t10)
            n++;
    return n;
}

void sim_dump(FILE *f, ev_kind_t kind)
{
    for (uint32_t i = 0; i < g_ev_n; i++)
        if (g_ev[i].kind == (uint8_t)kind)
            fprintf(f, "t=%lums  %s %ld\n",
                    (unsigned long)(g_ev[i].t10 * 10u),
                    sim_ev_name(kind), (long)g_ev[i].a);
}

/* ================================================================= */
/* 虚拟时钟                                                          */
/* ================================================================= */

static uint32_t g_tick10 = 0;

/* PTT 意图：由场景脚本在注入 PTT_ON 时置位、PTT_OFF 之后清掉。
 * 它决定 BK4819_SetFrequency 落成 TX_FREQ 还是 RX_FREQ。
 * 不能只看 gCurrentFunction —— 固件在 DPH_PttEvent 里先写频点、
 * 后调 GENERIC_Key_PTT，写那一刻还是 FUNCTION_RECEIVE（见 doppler.c:3312/3318）。 */
static bool g_ptt_intent = false;

void sim_ptt_intent(bool on) { g_ptt_intent = on; }

uint32_t sim_now10(void)      { return g_tick10; }
uint32_t sim_now_ms(void)     { return g_tick10 * 10u; }
void     sim_clock_reset(void) { g_tick10 = 0; }
void     sim_clock_set(uint32_t ticks) { g_tick10 = ticks; }

/* app.c 的门（App/app/app.c:1917）：
 *   if (gScreenToDisplay == DISPLAY_DOPPLER || DOPPLER_IsActive() || DOPPLER_ExtActive())
 *       DOPPLER_Tick10ms();
 * 少了这道门，退页之后每拍还会再进一次 tick，dph_seeded 那种位就永远对不上。 */
void sim_run_ms(uint32_t ms)
{
    uint32_t n = ms / 10u;

    for (uint32_t i = 0; i < n; i++)
    {
        g_tick10++;

        /* app.c:2963 —— 有人（PTT / 结束发射）把屏幕要回主界面时，
         * 只要这一页还活着就把它留住。 */
        if (gRequestDisplayScreen == DISPLAY_MAIN && DOPPLER_IsActive())
            gRequestDisplayScreen = DISPLAY_DOPPLER;

        if (gScreenToDisplay == DISPLAY_DOPPLER
            || DOPPLER_IsActive() || DOPPLER_ExtActive())
            DOPPLER_Tick10ms();
        /* app.c services the repeater tail after the Doppler time slice. */
        if (gCurrentFunction == FUNCTION_TRANSMIT && gRTTECountdown_10ms &&
            --gRTTECountdown_10ms == 0)
            gCurrentFunction = FUNCTION_FOREGROUND;
    }
}

void sim_idle_ms(uint32_t ms)
{
    g_tick10 += ms / 10u;
}

uint32_t SCHEDULER_GetTick10ms(void) { return g_tick10; }

/* ================================================================= */
/* 外部 SPI flash（PY25Q16）                                          */
/* ================================================================= */

static uint8_t g_flash[SIM_FLASH_SIZE];

void           sim_flash_blank(void)   { memset(g_flash, 0xFF, sizeof(g_flash)); }
uint8_t       *sim_flash_ptr(void)     { return g_flash; }
const uint8_t *sim_flash_const(void)   { return g_flash; }

bool sim_flash_load(const char *path, uint32_t at_addr, uint32_t max_len)
{
    FILE    *fp = fopen(path, "rb");
    size_t   n;
    uint32_t room = SIM_FLASH_SIZE - at_addr;

    if (fp == NULL)
        return false;

    if (max_len != 0u && max_len < room)
        room = max_len;

    n = fread(g_flash + at_addr, 1u, room, fp);
    fclose(fp);

    return n > 0u;
}

uint32_t sim_sample_reads;
uint32_t sim_sample_read_end;

void PY25Q16_ReadBufferPhysical(uint32_t Address, void *pBuffer, uint32_t Size)
{
    if (Address >= DPH_BASE_ADDR + DPH_SAMPLE_OFF && Address < DPH_REGION_END) {
        ++sim_sample_reads;
        sim_sample_read_end = Address + Size;
    }
    if (Address >= SIM_FLASH_SIZE || Size > SIM_FLASH_SIZE - Address)
    {
        memset(pBuffer, 0xFF, Size);
        printf("# PY25Q16_Read 越界 addr=0x%06X len=%lu\n",
               (unsigned)Address, (unsigned long)Size);
        return;
    }
    memcpy(pBuffer, g_flash + Address, Size);
}

bool PY25Q16_WriteBufferPhysical(uint32_t Address, const void *pBuffer, uint32_t Size)
{
    if (Address >= SIM_FLASH_SIZE || Size > SIM_FLASH_SIZE - Address)
        return false;

    memcpy(g_flash + Address, pBuffer, Size);
    sim_emit(EV_FLASH, (int32_t)Address, (int32_t)Size);
    return true;
}

#ifndef PY25Q16_SECTOR_SIZE
#define PY25Q16_SECTOR_SIZE 0x1000u
#endif

bool PY25Q16_SectorErasePhysical(uint32_t Address)
{
    if (Address >= SIM_FLASH_SIZE || (Address % PY25Q16_SECTOR_SIZE) != 0u)
        return false;

    memset(g_flash + Address, 0xFF, PY25Q16_SECTOR_SIZE);
    sim_emit(EV_FLASH, (int32_t)Address, 0);
    return true;
}

void PY25Q16_ReadBuffer(uint32_t Address, void *pBuffer, uint32_t Size)
{
    PY25Q16_ReadBufferPhysical(Address, pBuffer, Size);
}

void PY25Q16_WriteBuffer(uint32_t Address, const void *pBuffer, uint32_t Size, bool Append)
{
    (void)Append;
    PY25Q16_WriteBufferPhysical(Address, pBuffer, Size);
}

void PY25Q16_SectorErase(uint32_t Address)
{
    PY25Q16_SectorErasePhysical(Address);
}

void AUDIO_PlayBeep(BEEP_Type_t Beep)
{
    if (Beep == BEEP_NONE)
        return;
    if ((Beep == BEEP_1KHZ_60MS_OPTIONAL ||
         Beep == BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL) &&
        !gEeprom.BEEP_CONTROL)
        return;
    if (gCurrentFunction == FUNCTION_RECEIVE || gCurrentFunction == FUNCTION_MONITOR)
        return;
    /* 与真机 audio.c:108-123 + bk4829.c:1084 一致：播完提示音后
     * BK4819_TurnsOffTones_TurnsOnRX() 会把 AF 置为 BK4819_AF_MUTE，
     * 随后 audio.c 只在 gEnableSpeaker 为真时重新打开功放，不恢复 AF。 */
    AUDIO_AudioPathOff();
    BK4819_SetAF(BK4819_AF_MUTE);
    if (gEnableSpeaker)
        AUDIO_AudioPathOn();
}

void BACKLIGHT_TurnOn(void)
{
}

#include <stdarg.h>
int sprintf_(char *buffer, const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    int r = vsprintf(buffer, format, ap);
    va_end(ap);
    return r;
}

/* ----------------------------------------------------------------- *
 * 字模：doppler.c 的九页全挤在这几条文本 API 上。真机上它们走固件自己的点阵，
 * 仿真里原本是空桩 —— 于是帧缓冲只剩进度条和三角箭头，导出的截图一片空白，
 * 操作员什么也看不出来。
 *
 * 这里不自己造点阵：build.sh 把 firmware/App/font.c 直接编进仿真（真表：
 * gFontSmall / gFontSmallBold / gFontBigDigitsCompact / gFont3x5），
 * 绘制循环照抄 firmware/App/ui/helper.c，坐标与步进一个不改：
 *
 *   UI_PrintStringSmall*   helper.c:171 UI_PrintStringSmall
 *                          + helper.c:101 UI_PrintStringBuffer
 *                          6 px 字形 + 1 px 间隔，字模一行一个字节（7 bit 竖排）
 *   UI_DisplayFrequency    helper.c:237 循环：13 px/字、上下两页、'.' 落低页、
 *                          '-' 当 '9'+1 画（即 FONT_DrawBigDigit 的第 10 个字形）
 *   GUI_DisplaySmallest    helper.c:333 循环：3x5 字模竖排，4 px 步进
 *
 * 位次序与 gFrameBuffer 一致：pixel(x,y) = gFrameBuffer[y>>3][x] 的第 (y&7) 位，
 * 亮 = 1（st7565.h:23、本文件 PutPixel）。
 *
 * 真机的字模在外部 flash，读的时候走 FW_ASSETS_Read()；仿真里同一块内存，
 * 所以下面把它实现成 memcpy —— 与 apps/cwtrainer/test/run.py 的宿主做法一致。
 * ----------------------------------------------------------------- */

void FW_ASSETS_Read(const void *src, void *dst, uint32_t len)
{
    if (src == NULL || dst == NULL || len == 0u)
        return;
    memcpy(dst, src, len);
}

void PutPixel(uint8_t x, uint8_t y, bool fill);

/* helper.c:101 —— 把 pString 按 font 里的 6 字节/字形抄进 buffer（一格 7 像素） */
static void sim_print_string_buffer(const char *pString, uint8_t *buffer, const uint8_t *font)
{
    const size_t Length = strlen(pString);
    const unsigned int char_spacing = FONT_SMALL_WIDTH + 1u;

    for (size_t i = 0; i < Length; i++) {
        const unsigned int index = pString[i] - ' ' - 1;
        if (pString[i] > ' ' && pString[i] < 127) {
            const uint32_t offset = i * char_spacing + 1;
            FW_ASSETS_Read(font + index * FONT_SMALL_WIDTH,
                           buffer + offset, FONT_SMALL_WIDTH);
        }
    }
}

/* helper.c:171 —— 居中（End > Start 才有意义），然后写进 gFrameBuffer[Line] 那一行 */
static void sim_print_string_small(const char *pString, uint8_t Start, uint8_t End,
                                   uint8_t Line, const uint8_t *font)
{
    const size_t Length = strlen(pString);
    const unsigned int char_spacing = FONT_SMALL_WIDTH + 1u;

    if (End > Start) {
        Start += (((End - Start) - Length * char_spacing) + 1) / 2;
    }

    sim_print_string_buffer(pString, gFrameBuffer[Line] + Start, font);
}

void UI_PrintStringSmallNormal(const char *pString, uint8_t Start, uint8_t End, uint8_t Line)
{
    sim_print_string_small(pString, Start, End, Line, FONT_GetSmallFont(0u, false));
}

void UI_PrintStringSmallBold(const char *pString, uint8_t Start, uint8_t End, uint8_t Line)
{
    sim_print_string_small(pString, Start, End, Line, FONT_GetSmallFont(0u, true));
}

/* helper.c:237 —— 大字频点。Y 是页号：pFb0 是上页，pFb1 是下一行 128 字节 */
void UI_DisplayFrequency(const char *string, uint8_t X, uint8_t Y, bool center)
{
    const uint8_t font = FONT_BIG_DIGITS_DEFAULT;
    const unsigned int char_width = 13;
    uint8_t *pFb0 = gFrameBuffer[Y] + X;
    uint8_t *pFb1 = pFb0 + 128;
    bool bCanDisplay = false;

    uint8_t len = (uint8_t)strlen(string);
    for (int i = 0; i < len; i++) {
        char c = string[i];
        if (c == '-') c = (char)('9' + 1);
        if (bCanDisplay || c != ' ') {
            bCanDisplay = true;
            if (c >= '0' && c <= '9' + 1) {
                FONT_DrawBigDigit(font, (uint8_t)(c - '0'), pFb0, pFb1);
            } else if (c == '.') {
                *pFb1 = 0x60; pFb0++; pFb1++;
                *pFb1 = 0x60; pFb0++; pFb1++;
                *pFb1 = 0x60; pFb0++; pFb1++;
                continue;
            }
        } else if (center) {
            pFb0 -= 6;
            pFb1 -= 6;
        }
        pFb0 += char_width;
        pFb1 += char_width;
    }
}

/* helper.c:333 —— 3x5 最小字（状态行/小标注）。4 px 步进不能改：版面 x 与
 * $Z 的右对齐起点（first_lit_col 断言 127 - 4*len）都按它算。 */
void GUI_DisplaySmallest(const char *pString, uint8_t x, uint8_t y,
                         bool statusbar, bool fill)
{
    uint8_t c;
    uint8_t pixels;
    const uint8_t *p = (const uint8_t *)pString;

    while ((c = *p++) && c != '\0') {
        uint8_t glyph[3];

        c -= 0x20;
        FW_ASSETS_Read(gFont3x5[c], glyph, sizeof(glyph));
        for (int i = 0; i < 3; ++i) {
            pixels = glyph[i];
            for (int j = 0; j < 6; ++j) {
                if (pixels & 1) {
                    PutPixel((uint8_t)(x + i), (uint8_t)(y + j), fill);
                }
                pixels >>= 1;
            }
        }
        x += 4;
    }
    (void)statusbar;
}

/* v7 Fusion：DPH_DrawPage 用 PutPixel 画进度条/箭头（doppler.c:1148）。
 * 口径与字模桩一致 —— 亮 = 这一格画了，断言只判"画没画"。 */
void PutPixel(uint8_t x, uint8_t y, bool fill)
{
    if (!fill || x >= LCD_WIDTH || y >= 56u) return;
    gFrameBuffer[y / 8u][x] |= (uint8_t)(1u << (y & 7u));
}

void PutPixelStatus(uint8_t x, uint8_t y, bool fill)
{
    PutPixel(x, y, fill);
}

/* S 表：仿真恒给"有信号"，具体 dBm 与多普勒页的判定无关 */
uint16_t BK4819_GetRSSI(void)
{
    return 160u;
}

int16_t BK4819_GetRSSI_dBm(void)
{
    return -80;
}

void BK4819_RX_TurnOn(void)
{
    g_chip.register_writes += 3u;
}

/* ================================================================= */
/* BK4819                                                            */
/* ================================================================= */

sim_chip_t g_chip;

void BK4819_SetFrequency(uint32_t Frequency)
{
    g_chip.freq10 = Frequency;
    /* 口径：RX_FREQ / TX_FREQ 只看"操作员此刻是不是按着 PTT"（g_ptt_intent），
     * 不看 gCurrentFunction —— 松手那一下固件会先把芯片调回收听频点，再调
     * GENERIC_Key_PTT(false) 退回 FUNCTION_RECEIVE（doppler.c:3344 在 :3318 之前
     * 的那一支），按 gCurrentFunction 判会把这次收频写成"发射频点"。 */
    sim_emit(g_ptt_intent ? EV_TX_FREQ : EV_RX_FREQ, (int32_t)Frequency, 0);
}

/* REG_51 / REG_07 的影子。桩不能只记 g_chip.ctcss10 —— 必须像 bk4829.c:546
 * 那样把两个寄存器按同一公式落下来，SPI 回读才等于真机看到的东西
 * （固件侧现在不读回、只写；影子留着，任何"别的路径直写 REG_51/07"都能被看见）。
 *   REG_51：0x9040（1050 Hz 特例 0x9440）—— bit15 = Enable TxCTCSS，
 *           bit12 = 1 表示 CTCSS 模式；
 *   REG_07：MODE_CTC1 | freq(0.1 Hz) * 206488 / 100000，频率码在 <12:0>。
 * ExitSubAu 只清 REG_51（REG_07 残留旧值，与 bk4829.c:1259 一致）。 */
static uint16_t g_reg51;
static uint16_t g_reg07;
void BK4819_SetCTCSSFrequency(uint32_t BaudRate)
{
    g_chip.ctcss10 = BaudRate;
    g_reg51 = (BaudRate == 2625u) ? 0x9440u : 0x9040u;
    g_reg07 = (uint16_t)(BK4819_REG_07_MODE_CTC1
                         | (((BaudRate * 206488u) + 50000u) / 100000u));
    sim_emit(EV_CTCSS, (int32_t)BaudRate, 0);
}

void BK4819_ExitSubAu(void)
{
    g_chip.ctcss10     = 0u;
    g_chip.sub_au_exits++;
    g_reg51            = 0x0000u;   /* REG_07 不清：与驱动 :1259 一致 */
    sim_emit(EV_CTCSS_OFF, 0, 0);
}

/* 寄存器回读：真机走 SPI 读，这里返回影子。没被写过的寄存器返回 0 ——
 * 上电默认值未知，而 0 恰好等于"Enable 没开"，回读会如实报"没有亚音"。 */
uint16_t BK4819_ReadRegister(BK4819_REGISTER_t Register)
{
    switch (Register)
    {
        case BK4819_REG_51:
            return g_reg51;
        case BK4819_REG_07:
            return g_reg07;
        default:
            return 0u;
    }
}

/* GPIO 输出：只有 PA 引脚进事件流（key-up 的时序断言靠它）。
 * LNA 两只仍由 BK4819_IsGpioOutSet 读 g_chip，别在这里重复建模。 */
void BK4819_ToggleGpioOut(BK4819_GPIO_PIN_t Pin, bool bSet)
{
    if (Pin == BK4819_GPIO1_PIN29_PA_ENABLE)
        sim_emit(EV_PA, bSet ? 1 : 0, 0);
}

void BK4819_SetupSquelch(uint8_t SquelchOpenRSSIThresh,
                         uint8_t SquelchCloseRSSIThresh,
                         uint8_t SquelchOpenNoiseThresh,
                         uint8_t SquelchCloseNoiseThresh,
                         uint8_t SquelchCloseGlitchThresh,
                         uint8_t SquelchOpenGlitchThresh)
{
    (void)SquelchCloseRSSIThresh;
    (void)SquelchOpenNoiseThresh;
    (void)SquelchCloseNoiseThresh;
    (void)SquelchCloseGlitchThresh;
    (void)SquelchOpenGlitchThresh;

    g_chip.squelch_open_rssi = SquelchOpenRSSIThresh;
    sim_emit(EV_SQUELCH, (int32_t)SquelchOpenRSSIThresh, 0);
}

void BK4819_SetFilterBandwidth(const BK4819_FilterBandwidth_t Bandwidth,
                               const bool weak_no_different)
{
    (void)weak_no_different;
    g_chip.filter_bw = (uint8_t)Bandwidth;
    sim_emit(EV_APP, (int32_t)Bandwidth, 0);
}

void BK4819_WriteRegister(BK4819_REGISTER_t Register, uint16_t Data)
{
    g_chip.register_writes++;
    (void)Register;
    (void)Data;
}

/* 回贴 6.3 版 doppler.c 之后，音频通道走 BK4819_SetAF(BK4819_AF_FM)，
 * 不再裸写 REG_30。桩只记事件，不推断芯片状态。 */
void BK4819_SetAF(BK4819_AF_Type_t AF)
{
    g_chip.af_mode = (uint8_t)AF;
    sim_emit(EV_APP, (int32_t)AF, 1);
}

bool BK4819_IsGpioOutSet(BK4819_GPIO_PIN_t Pin)
{
    if (Pin == BK4819_GPIO3_PIN31_UHF_LNA)
        return g_chip.uhf_lna;
    if (Pin == BK4819_GPIO4_PIN32_VHF_LNA)
        return g_chip.vhf_lna;
    return false;
}

/* 前端路径：真机按频段切两只 LNA。这里只按 280 MHz 分界（与
 * DPH_FrontEndHeal 的 want_uhf 同一口径），不模拟真实插损/灵敏度。 */
void BK4819_PickRXFilterPathBasedOnFrequency(uint32_t Frequency)
{
    bool uhf = (Frequency >= 28000000u);

    g_chip.uhf_lna = uhf;
    g_chip.vhf_lna = !uhf;
    sim_emit(EV_FRONTEND, uhf ? 1 : 0, 0);
}

/* ================================================================= */
/* 电源 / 收发状态（radio.c 的替身）                                  */
/* ================================================================= */

/* 与 firmware/App/radio.c 的 RADIO_ClampDbm 同口径。sim 只链接 doppler.c，
 * radio.c 不参与，所以这一份必须等价：上限 RADIO_DBM_CEIL(-53)、
 * 地板 RADIO_DBM_FLOOR(-139)，常量取自同一份 radio.h。 */
int16_t RADIO_ClampDbm(int16_t dbm)
{
    if (dbm > RADIO_DBM_CEIL)
        dbm = RADIO_DBM_CEIL;
    else if (dbm < RADIO_DBM_FLOOR)
        dbm = RADIO_DBM_FLOOR;

    return dbm;
}

void RADIO_ConfigureSquelchAndOutputPower(VFO_Info_t *pInfo)
{
    if (pInfo == NULL)
        return;
    sim_emit(EV_POWER, (int32_t)pInfo->OUTPUT_POWER,
             (int32_t)(pInfo->pRX ? pInfo->pRX->Frequency : 0u));
}

void RADIO_SetTxParameters(void)
{
    sim_emit(EV_APP, 0x5458, 0);   /* "TX" */
}

bool RADIO_SignalDbm(int16_t *out)
{
    if (out != NULL)
        *out = -120;               /* 没有射频，永远弱到听不见 */
    return true;
}

void RADIO_SignalReset(void) {}

void APP_EndTransmission(void)
{
    sim_emit(EV_RADIO, 0, 0);
}

void APP_HandleEndTransmission(void) {}

/* app.c 的 PTT 前端：真机这里会 RADIO_PrepareTX + FUNCTION_Select 并且等到
 * 载波真的起来。仿真是"立刻切功能、立刻发事件"——时序窗见报告里的边界一节。 */
/* radio.c:1146 RADIO_SetTxParametersEx 的时序替身 —— 只搬与本页有关的两步，
 * 顺序一模一样：
 *   :1186 BK4819_ToggleGpioOut(GPIO1_PIN29_PA_ENABLE, fm)  先开 PA
 *   :1194 switch (gCurrentVfo->pTX->CodeType)              再写亚音
 * 两步缺一不可：TONE-KEYUP 的病因正是"这里读到的是操作员信道的 pTX"，
 * 而断言要问的正是"亚音有没有抢在 PA 之前落地"。DCS 的码字桩没做，不进
 * CTCSS 事件（本页断言只看 CTCSS）。
 * 它读 gCurrentVfo、不读 dph_vfo —— 这是故障的另一半，别在这里"替固件修好"。 */
static void sim_radio_tx_tone(void)
{
    const FREQ_Config_t *tx = (gCurrentVfo != NULL) ? gCurrentVfo->pTX : NULL;

    if (tx == NULL)
        return;

    switch (tx->CodeType)
    {
        case CODE_TYPE_CONTINUOUS_TONE:
            if (tx->Code < 50u)
                BK4819_SetCTCSSFrequency(CTCSS_Options[tx->Code]);
            break;

        case CODE_TYPE_DIGITAL:
        case CODE_TYPE_REVERSE_DIGITAL:
            break;

        case CODE_TYPE_OFF:
        default:
            BK4819_ExitSubAu();
            break;
    }
}

void GENERIC_Key_PTT(bool bKeyPressed)
{
    if (bKeyPressed)
    {
        /* Model a dual-watch receiver already active on the other VFO.
         * Apply the non-FM refusal before RADIO_SetTxParametersEx writes
         * the selected VFO's frequency. Other admission checks are not
         * modelled here (battery, channel lock, region and serial config). */
        if (gEeprom.DUAL_WATCH != DUAL_WATCH_OFF)
            gCurrentVfo = gRxVfo;
        const uint32_t doppler_tx = DOPPLER_TxFrequency();
        if (doppler_tx)
            gCurrentVfo = gTxVfo;
        if (gCurrentVfo->Modulation != MODULATION_FM)
            return;
        if (doppler_tx)
            DOPPLER_ApplyTx(doppler_tx);
        gRTTECountdown_10ms = 0;
        AUDIO_AudioPathOff();
        gEnableSpeaker = false;
        BK4819_SetFrequency(gCurrentVfo->pTX->Frequency);
        BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, true);
        sim_radio_tx_tone();
        gCurrentFunction = FUNCTION_TRANSMIT;
        sim_emit(EV_RADIO, 1, 0);
    }
    else
    {
        BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, false);
        if (gCurrentFunction == FUNCTION_TRANSMIT && gEeprom.REPEATER_TAIL_TONE_ELIMINATION) {
            /* RADIO_SendEndOfTransmission reloads the channel, while
             * APP_HandleEndTransmission leaves the TX state until timeout. */
            BK4819_SetFrequency(gRxVfo->pRX->Frequency);
            gRTTECountdown_10ms = gEeprom.REPEATER_TAIL_TONE_ELIMINATION * 10u;
        } else {
            gCurrentFunction = FUNCTION_RECEIVE;
        }
        sim_emit(EV_RADIO, 0, 1);
    }
}

void COMMON_KeypadLockToggle(void)
{
    gEeprom.KEY_LOCK = !gEeprom.KEY_LOCK;
    sim_emit(EV_APP, 0x4C4B, gEeprom.KEY_LOCK ? 1 : 0);
}

/* ================================================================= */
/* GPIO / 音频通路                                                    */
/* ================================================================= */

static bool g_pin_state[8][16];

void GPIO_SetOutputPin(uint32_t Pin)
{
    uint32_t port = GPIO_PORT(Pin) & 7u;
    uint32_t mask = GPIO_PIN_MASK(Pin);

    g_pin_state[port][0] |= 0u;   /* no-op, 保持数组被使用 */
    for (uint32_t b = 0; b < 16u; b++)
        if (mask & (1u << b))
            g_pin_state[port][b] = true;

    if (Pin == GPIO_PIN_AUDIO_PATH) {
        g_chip.audio_path = true;
        sim_emit(EV_AUDIO, 1, 0);
    }
}

void GPIO_ResetOutputPin(uint32_t Pin)
{
    uint32_t port = GPIO_PORT(Pin) & 7u;
    uint32_t mask = GPIO_PIN_MASK(Pin);

    for (uint32_t b = 0; b < 16u; b++)
        if (mask & (1u << b))
            g_pin_state[port][b] = false;

    if (Pin == GPIO_PIN_AUDIO_PATH) {
        g_chip.audio_path = false;
        sim_emit(EV_AUDIO, 0, 0);
    }
}

void GPIO_TogglePin(uint32_t Pin)
{
    if (GPIO_IsInputPinSet(Pin))
        GPIO_ResetOutputPin(Pin);
    else
        GPIO_SetOutputPin(Pin);
}

bool GPIO_IsInputPinSet(uint32_t Pin)
{
    uint32_t port = GPIO_PORT(Pin) & 7u;
    uint32_t mask = GPIO_PIN_MASK(Pin);

    for (uint32_t b = 0; b < 16u; b++)
        if (mask & (1u << b))
            return g_pin_state[port][b];
    return false;
}

/* ================================================================= */
/* 显示（全部丢弃，只记"它想画哪一屏"）                               */
/* ================================================================= */

void GUI_SelectNextDisplay(GUI_DisplayType_t Display)
{
    gRequestDisplayScreen = Display;
    gScreenToDisplay      = Display;   /* 真机下一帧就生效，仿真当拍生效 */
    sim_emit(EV_DISPLAY, (int32_t)Display, 0);
}

void ST7565_BlitFullScreen(void) {}
void ST7565_BlitLine(unsigned line) { (void)line; }
void ST7565_BlitStatusLine(void) {}
void UI_DisplayClear(void) {}
void UI_PrintString(const char *pString, uint8_t Start, uint8_t End,
                    uint8_t Line, uint8_t Width)
{
    (void)pString; (void)Start; (void)End; (void)Line; (void)Width;
}
/* 单像素写：与真机 ST7565 帧缓存同构（bit(y&7)，1=点亮）。
 * 这两条原来是不带副作用的空桩，于是仿真帧里永远看不到进度条、
 * 也看不到任何描边方框（DPH_Progress 全靠它们画），抓出来的图像"控件丢了"。 */
static void sim_pixel(uint8_t (*buffer)[128], int16_t x, int16_t y, bool black)
{
    uint8_t mask;
    if (x < 0 || x >= (int16_t)LCD_WIDTH || y < 0 || y >= 64)
        return;
    mask = (uint8_t)(1u << (y & 7u));
    if (black)
        buffer[y >> 3][x] |= mask;
    else
        buffer[y >> 3][x] &= (uint8_t)~mask;
}
void UI_DrawLineBuffer(uint8_t (*buffer)[128], int16_t x1, int16_t y1,
                       int16_t x2, int16_t y2, bool black)
{
    int16_t dx = (int16_t)((x2 > x1) ? (x2 - x1) : (x1 - x2));
    int16_t dy = (int16_t)((y2 > y1) ? (y2 - y1) : (y1 - y2));
    int16_t sx = (x1 < x2) ? 1 : -1;
    int16_t sy = (y1 < y2) ? 1 : -1;
    int16_t err = (int16_t)(dx - dy);

    for (;;) {
        int16_t e2;
        sim_pixel(buffer, x1, y1, black);
        if (x1 == x2 && y1 == y2)
            break;
        e2 = (int16_t)(err * 2);
        if (e2 > -dy) { err = (int16_t)(err - dy); x1 = (int16_t)(x1 + sx); }
        if (e2 < dx)  { err = (int16_t)(err + dx); y1 = (int16_t)(y1 + sy); }
    }
}
void UI_DrawRectangleBuffer(uint8_t (*buffer)[128], int16_t x1, int16_t y1,
                            int16_t x2, int16_t y2, bool black)
{
    int16_t t;
    if (x2 < x1) { t = x1; x1 = x2; x2 = t; }
    if (y2 < y1) { t = y1; y1 = y2; y2 = t; }
    UI_DrawLineBuffer(buffer, x1, y1, x2, y1, black);
    UI_DrawLineBuffer(buffer, x1, y2, x2, y2, black);
    UI_DrawLineBuffer(buffer, x1, y1, x1, y2, black);
    UI_DrawLineBuffer(buffer, x2, y1, x2, y2, black);
}

/* ================================================================= */
/* 频段表 / CRC                                                       */
/* ================================================================= */

typedef struct
{
    uint32_t lower;
} sim_band_t;

/* 与 App/frequencies.c 的 frequencyBandTable 同一组下边界 */
static const uint32_t sim_band_lower[] = {
    26000000u, 108000000u, 13700000u, 17400000u,
    35000000u, 40000000u, 47000000u
};

FREQUENCY_Band_t FREQUENCY_GetBand(uint32_t Frequency)
{
    for (int32_t band = (int32_t)(sizeof(sim_band_lower) / sizeof(sim_band_lower[0])) - 1;
         band >= 0; band--)
        if (Frequency >= sim_band_lower[band])
            return (FREQUENCY_Band_t)band;

    return BAND1_50MHz;
}

/* 与 App/driver/crc.c 逐位一致（CRC-16/XMODEM，初值 0） */
uint16_t CRC_Calculate(const void *pBuffer, uint16_t Size)
{
    const uint8_t *p = (const uint8_t *)pBuffer;
    uint16_t crc = 0u;

    for (uint16_t i = 0; i < Size; i++)
    {
        crc ^= (uint16_t)(p[i] << 8);
        for (int j = 0; j < 8; j++)
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u)
                                  : (uint16_t)(crc << 1);
    }
    return crc;
}

void CRC_Init(void) {}

/* ================================================================= */
/* 数据符号                                                           */
/* ================================================================= */

/* CTCSS 表：真表在 dcs.c。这里只放标准 50 音（0.1 Hz 单位）。
 * 只要值的**索引口径**与真表一致，doppler.c 的查表逻辑就是等价的。 */
const uint16_t CTCSS_Options[50] = {
     670u,  693u,  719u,  744u,  770u,  797u,  825u,  854u,  885u,  915u,
     948u,  974u, 1000u, 1035u, 1072u, 1109u, 1148u, 1188u, 1230u, 1273u,
    1318u, 1365u, 1413u, 1462u, 1514u, 1567u, 1598u, 1622u, 1655u, 1679u,
    1713u, 1738u, 1773u, 1799u, 1835u, 1862u, 1991u, 2015u, 2065u, 2181u,
    2257u, 2291u, 2336u, 2418u, 2503u, 2541u, 2599u, 2621u, 2687u, 2741u
};

/* 点阵字模：不再由仿真自造。
 *
 * 这里曾经填过假字形（每个字形都是实心块），理由是"断言只问画没画、不问像不像"。
 * 但截图是给不看代码的操作员看的：假字形把整页糊成一片，追踪页的 AZ 还会渲染成
 * RZ，截图就失去了存在意义。
 *
 * 现在字模只有一个来源：firmware/App/font.c 的真表（gFontSmall / gFontSmallBold /
 * gFontBigDigitsCompact / gFont3x5），build.sh 用同一组 -D 把 font.c 编成 font.o
 * 链进来。读表走上面那个 FW_ASSETS_Read()：真机从外部 flash 读，宿主上就是 memcpy。
 * 绘制循环见本文件上方的 UI_PrintStringSmall* / UI_DisplayFrequency /
 * GUI_DisplaySmallest —— 与 App/ui/helper.c 逐行对应，坐标和步进一个没改。 */
const uint8_t gFontKeyLock[9]           = {0};

uint8_t  gFrameBuffer[FRAME_LINES][LCD_WIDTH];
uint8_t  gStatusLine[LCD_WIDTH];

/* misc.h 的几个全局：v7 的 DPH_DrawPage 会读它们 */
int8_t          dBmCorrTable[7]              = {0, 0, 0, 0, 0, 0, 0};
bool            gMonitor                     = false;
bool            gFlagReconfigureVfos         = false;
bool            gFlagPrepareTX               = false;
uint8_t         gRTTECountdown_10ms          = 0;
volatile uint16_t gRxTimerCountdown_500ms    = 0;

FUNCTION_Type_t gCurrentFunction = FUNCTION_RECEIVE;
uint8_t         gUpdateStatus     = 0;
bool            gUpdateDisplay    = false;
bool            gEnableSpeaker    = false;
BEEP_Type_t     gBeepToPlay       = BEEP_NONE;
uint16_t        gBacklightCountdown_500ms = 0;
uint16_t        gBatteryVoltageAverage    = 740;
GUI_DisplayType_t gScreenToDisplay = DISPLAY_MAIN;
GUI_DisplayType_t gRequestDisplayScreen = DISPLAY_MAIN;

volatile uint8_t gSerialConfigCountDown_500ms = 0;
volatile uint8_t gSerialFlashCountDown_500ms  = 0;
uint8_t          gSetting_set_pwr             = 0;   /* OUTPUT_POWER_USER */

EEPROM_Config_t gEeprom;
VFO_Info_t     *gTxVfo     = NULL;
VFO_Info_t     *gRxVfo     = NULL;
VFO_Info_t     *gCurrentVfo = NULL;

/* ================================================================= */
/* 电台初始状态                                                       */
/* ================================================================= */

void sim_radio_init(uint32_t rx10, uint32_t tx10, uint8_t power)
{
    VFO_Info_t *v = &gEeprom.VfoInfo[0];

    memset(&gEeprom, 0, sizeof(gEeprom));

    v->freq_config_RX.Frequency = rx10;
    v->freq_config_RX.CodeType  = CODE_TYPE_OFF;
    v->freq_config_RX.Code      = 0;

    v->freq_config_TX.Frequency = tx10;
    v->freq_config_TX.CodeType  = CODE_TYPE_OFF;
    v->freq_config_TX.Code      = 0;

    v->pRX = &v->freq_config_RX;
    v->pTX = &v->freq_config_TX;

    v->StepFrequency               = 2500u;   /* 25 kHz */
    v->OUTPUT_POWER                = power;
    v->TXP_CalculatedSetting       = power;
    v->CHANNEL_BANDWIDTH           = BK4819_FILTER_BW_WIDE;
    v->SquelchOpenRSSIThresh       = 10u;
    v->SquelchCloseRSSIThresh      = 10u;
    v->SquelchOpenNoiseThresh      = 100u;
    v->SquelchCloseNoiseThresh     = 100u;
    v->SquelchCloseGlitchThresh    = 100u;
    v->SquelchOpenGlitchThresh     = 200u;
    v->Band                        = (uint16_t)FREQUENCY_GetBand(rx10);
    v->FrequencyReverse            = false;
    strcpy(v->Name, "CHAN");

    gEeprom.SQUELCH_LEVEL = 3u;
    gEeprom.KEY_LOCK      = false;

    gRxVfo      = v;
    gTxVfo      = v;
    gCurrentVfo = v;

    gCurrentFunction = FUNCTION_RECEIVE;
    gRTTECountdown_10ms = 0;

    g_chip.freq10    = 0u;
    g_chip.ctcss10   = 0u;
    g_chip.uhf_lna   = false;
    g_chip.vhf_lna   = false;
    g_chip.register_writes = 0u;
    g_chip.sub_au_exits    = 0u;

    g_reg51 = 0u;                  /* 上电：Enable TxCTCSS 未开 */
    g_reg07 = 0u;

    g_ev_n = 0u;
    sim_sample_reads = 0;
    sim_sample_read_end = 0;
    sim_clock_reset();
    sim_ptt_intent(false);
}
