"""第二套逻辑：手机推送全部数据，电台只做执行者。

改动点（doppler.c / doppler.h / uart.c）：
  1. 枚举 + DPH_EXT            —— 独立阶段的专用页
  2. 静态区 + 推送字段          —— 手机每帧送来的全部显示数据
  3. DOPPLER_ExtPush()         —— 解析 0x076C，切页
  4. SetExtControl(on/off)     —— 进页保存 VFO、退出先回 73 页再离页
  5. Tick10ms 防呆             —— USB 拔掉立刻交还第一套逻辑
  6. UI_DisplayDoppler         —— DPH_EXT 复用 RUN 布局
  7. DPH_Expand / DPH_Progress —— 数字全部用手机值
"""

import io

c = io.open('doppler.c', encoding='utf-8').read()


def once(old, new, why):
    global c
    assert old in c, 'anchor missing: ' + why
    c = c.replace(old, new, 1)


# ---------------------------------------------------------------- 1. 枚举
once("""    DPH_DONE,
    DPH_EMPTY,
} dph_phase_t;""",
     """    DPH_DONE,
    DPH_EMPTY,
    DPH_EXT,      /* 第二套逻辑：手机推数据，电台只显示 + 发射 */
} dph_phase_t;""",
     'enum')

# ---------------------------------------------------------------- 2. 静态区
once("""static uint32_t     ext_shown_until;
static uint32_t     ext_lock_until;""",
     """static uint32_t     ext_shown_until;
static uint32_t     ext_lock_until;

/* ---- 第二套逻辑：手机推送的全部数据 ------------------------------------
 * 这一组变量只在 DPH_EXT 里被读。电台在这个阶段不查过境表、不算多普勒、
 * 不动 PLL，屏幕上每一个数字都来自手机那一帧。没有数据就显示 "--"，
 * 绝不回退到固件自己算的值——那会变成"看着在跑、其实是假的"。
 */
static uint32_t     ext_rx10;      /* 接收频率，10 Hz 单位 */
static uint32_t     ext_tx10;      /* 发射频率，10 Hz 单位 */
static int16_t      ext_dopp;      /* 多普勒偏移，Hz */
static int16_t      ext_el01;      /* 仰角 ×10 */
static int16_t      ext_rate01;    /* 距离变化率 ×100，km/s */
static uint16_t     ext_dist;      /* 斜距，km */
static int16_t      ext_remain;    /* 剩余秒，负数 = 未过境 */
static uint8_t      ext_progress;  /* 过境进度 % */
static uint8_t      ext_flags;     /* bit0 数据有效 bit1 过境中 bit2 已过境 */
static char         ext_name[9];   /* 卫星名，最多 8 字符 */
static bool         ext_have;      /* 收到过至少一帧 */
static uint32_t     ext_done_until;/* DONE 页自动离页的截止 tick */""",
     'statics')

# ---------------------------------------------------------------- 3. 推送解析
once("""/**
 * 外部控频开关。
""",
     """/**
 * 第二套逻辑的数据帧（UART 0x076C）。
 *
 * 载荷（小端）：
 *   u32 rx10, u32 tx10, i16 dopp, u16 dist, i16 remain,
 *   i16 el01, i16 rate01, u8 progress, u8 flags, u8 nameLen, name[nameLen]
 *
 * 这一帧本身就是心跳：手机 250 ms 发一次，1.2 s 不来就当它死了（见 Tick）。
 */
void DOPPLER_ExtPush(const uint8_t *p, uint8_t len)
{
    uint8_t  k = 0u;
    uint8_t  nameLen;
    uint32_t now;

    if (p == 0 || len < 28u)
        return;

    ext_rx10   = (uint32_t)p[0]  | ((uint32_t)p[1]  << 8)
               | ((uint32_t)p[2]  << 16) | ((uint32_t)p[3] << 24);
    ext_tx10   = (uint32_t)p[4]  | ((uint32_t)p[5]  << 8)
               | ((uint32_t)p[6]  << 16) | ((uint32_t)p[7] << 24);
    ext_dopp   = (int16_t)((uint16_t)p[8]  | ((uint16_t)p[9]  << 8));
    ext_dist   = (uint16_t)((uint16_t)p[10] | ((uint16_t)p[11] << 8));
    ext_remain = (int16_t)((uint16_t)p[12] | ((uint16_t)p[13] << 8));
    ext_el01   = (int16_t)((uint16_t)p[14] | ((uint16_t)p[15] << 8));
    ext_rate01 = (int16_t)((uint16_t)p[16] | ((uint16_t)p[17] << 8));
    ext_progress = p[18];
    ext_flags    = p[19];
    nameLen      = p[20];

    if (nameLen > 8u)
        nameLen = 8u;
    if ((uint8_t)(21u + nameLen) > len)
        nameLen = (uint8_t)(len - 21u);
    for (k = 0u; k < nameLen; k++)
        ext_name[k] = (char)p[21u + k];
    ext_name[nameLen] = '\\0';

    /* 手机说了算：发射频率也同步进 VFO，PTT 时固件写芯片用的就是它。 */
    if (ext_tx10 != 0u)
        gTxVfo->pTX->Frequency = ext_tx10 * 10u;

    ext_have       = true;
    now            = SCHEDULER_GetTick10ms();
    ext_ctrl_tick  = now;

    if (ext_ctrl && (phase == DPH_READY || phase == DPH_RUN || phase == DPH_DONE))
    {
        ext_done_until = 0u;
        phase          = DPH_EXT;
        gUpdateDisplay = true;
    }
}

/**
 * 外部控频开关。
""",
     'ExtPush')

# ---------------------------------------------------------------- 4. 进出页
once("""    if (on)
    {
        /* The App owns the PLL from now on.""",
     """    if (on)
    {
        /* Capture the operator's VFO *before* anything here can overwrite it:
         * the pushed uplink frequency is written into gTxVfo, and without this
         * the hand-back would restore the phone's value instead of the
         * channel the operator was actually on. */
        DPH_SaveRadio();

        /* Switch to the second-logic page right away, even before the first
         * data frame arrives, so pressing KEY_M or looking at the screen never
         * shows the old READY page while the phone already owns the PLL. */
        if (phase == DPH_READY || phase == DPH_RUN || phase == DPH_DONE)
        {
            ext_have       = false;
            ext_done_until = 0u;
            phase          = DPH_EXT;
            gUpdateDisplay = true;
        }

        /* The App owns the PLL from now on.""",
     'SetExt on')

once("""bool DOPPLER_SetExtControl(bool on)
{
    uint32_t elapsed;

    ext_ctrl      = on;""",
     """bool DOPPLER_SetExtControl(bool on)
{
    uint32_t elapsed;
    static bool was_on;

    if (!on && was_on && phase == DPH_EXT)
    {
        /* Hand-back path: show the first logic's "73!" page for three seconds
         * before leaving the feature entirely, then let DPH_Leave put the
         * operator back on their own channel. */
        ext_done_until = SCHEDULER_GetTick10ms() + 300u;
        phase          = DPH_DONE;
        DPH_AudioRestore();
        gUpdateDisplay = true;
    }

    was_on        = on;
    ext_ctrl      = on;""",
     'SetExt head')

# ---------------------------------------------------------------- 5. 防呆
once("""    if (gScreenToDisplay != DISPLAY_DOPPLER)
    {""",
     """    /* ---- 防呆：手机那一侧随时可能消失 ------------------------------
     * USB 被直接拔掉、App 被杀、手机锁屏 —— 任何一种都不能让电台停在
     * 手机最后写下的频率上，更不能在发射中被悄悄改频。这里用三重判据，
     * 谁先到用谁：
     *   1) 串口倒计时归零（拔线后 6 s 内，固件自己的串口状态机给的信号）
     *   2) 1.2 s 没有数据帧 / 寄存器写心跳
     *   3) 15 s 总超时（下面原有那段，保留作为最后一道）
     * 交还动作本身不写 Flash，所以拔线时掉电也不会留下半截数据。
     */
    if (ext_ctrl
        && (!SerialConfigInProgress()
            || (uint32_t)(SCHEDULER_GetTick10ms() - ext_ctrl_tick) > 120u))
    {
        if (gCurrentFunction == FUNCTION_TRANSMIT)
        {
            gFlagEndTransmission = true;    /* 先停发射，再动 VFO */
            gCurrentFunction     = FUNCTION_FOREGROUND;
        }

        DOPPLER_SetExtControl(false);
        gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
    }

    /* "73!" 页停 3 s 就自己退出去，不用操作员再按一次。 */
    if (phase == DPH_DONE && ext_done_until != 0u
        && (int32_t)(SCHEDULER_GetTick10ms() - ext_done_until) >= 0)
    {
        ext_done_until = 0u;
        DPH_Leave();
        return;
    }

    if (gScreenToDisplay != DISPLAY_DOPPLER)
    {""",
     'fail-safe')

# ---------------------------------------------------------------- 6. 画页
once("""            case DPH_RUN:   DPH_DrawPage(1); break;
            case DPH_DONE:  DPH_DrawPage(2); break;""",
     """            case DPH_RUN:   DPH_DrawPage(1); break;
            /* 第二套逻辑：界面就是 RUN 那一页，一个像素都不改，
             * 变的只是每个数字的来源（见 DPH_Expand）。 */
            case DPH_EXT:   DPH_DrawPage(1); break;
            case DPH_DONE:  DPH_DrawPage(2); break;""",
     'drawpage')

# ---------------------------------------------------------------- 7. 数字替换
once("""        tpl++;

        switch (*tpl++)
        {
            case 'F':""",
     """        tpl++;

        /* 第二套逻辑：手机推什么就显示什么，固件的过境表一概不参与。
         * 没有数据（刚接管那一瞬）显示 "--"，不回退到固件自己算的值。 */
        if (phase == DPH_EXT && *tpl != 'Z' && *tpl != 'Q')
        {
            char ch = *tpl++;

            if (!ext_have)
            {
                if (ch != 'J')
                    n = DPH_Put(out, n, cap, "--");
                else
                    n = DPH_Put(out, n, cap, "APP");
                continue;
            }

            switch (ch)
            {
                case 'F':
                    n = DPH_Put(out, n, cap, "%u.%05u",
                                (unsigned)(ext_rx10 / 100000u),
                                (unsigned)(ext_rx10 % 100000u));
                    continue;

                case 'Y':
                    if (ext_tx10 == 0u)
                        n = DPH_Put(out, n, cap, "--------");
                    else
                        n = DPH_Put(out, n, cap, "%u.%05u",
                                    (unsigned)(ext_tx10 / 100000u),
                                    (unsigned)(ext_tx10 % 100000u));
                    continue;

                case 'D':
                {
                    int32_t d = ext_dopp;

                    n = DPH_Put(out, n, cap, "%s%u",
                                d < 0 ? "-" : "+",
                                (unsigned)(d < 0 ? -d : d));
                    continue;
                }

                case 'E':
                {
                    int32_t e = ext_el01;
                    int32_t a = e < 0 ? -e : e;

                    n = DPH_Put(out, n, cap, "%s%u.%u",
                                e < 0 ? "-" : "+",
                                (unsigned)(a / 10), (unsigned)(a % 10));
                    continue;
                }

                case 'H':
                {
                    int32_t r = ext_rate01;
                    int32_t a = r < 0 ? -r : r;

                    n = DPH_Put(out, n, cap, "%s%u.%02u",
                                r < 0 ? "-" : "+",
                                (unsigned)(a / 100), (unsigned)(a % 100));
                    continue;
                }

                case 'G':
                    n = DPH_Put(out, n, cap, "%u", (unsigned)ext_dist);
                    continue;

                case 'P':
                    n = DPH_Put(out, n, cap, "%u", (unsigned)ext_progress);
                    continue;

                case 'L':
                    if (ext_remain < 0)
                        n = DPH_Put(out, n, cap, "--:--");
                    else
                        n = DPH_Put(out, n, cap, "%02u:%02u",
                                    (unsigned)(ext_remain / 60),
                                    (unsigned)(ext_remain % 60));
                    continue;

                case 'C':
                    n = DPH_Put(out, n, cap, "%s",
                                ext_name[0] ? ext_name : "--");
                    continue;

                case 'J':
                    n = DPH_Put(out, n, cap, "APP");
                    continue;

                default:
                    break;   /* 其余字母仍走固件原来的逻辑 */
            }
        }
        else if (phase == DPH_EXT)
        {
            tpl++;       /* 'Z' / 'Q'：吃掉字母，交给下面固件自己的分支 */
            tpl--;
        }

        switch (*tpl++)
        {
            case 'F':""",
     'expand')

# 进度条也走手机的值
once("""    if (phase != DPH_RUN)
        return;

    elapsed = (SCHEDULER_GetTick10ms() - t0_10ms) / 100u;
    total   = cur.dur_s;

    if (total == 0u)
        return;

    if (elapsed >= total)
        elapsed = total;

    width = (uint16_t)((elapsed * 86u) / total);""",
     """    /* 第二套逻辑：进度条画的是手机推上来的百分比，与固件过境表无关。 */
    if (phase == DPH_EXT)
    {
        uint8_t pc = ext_have ? ext_progress : 0u;

        if (pc > 100u)
            pc = 100u;

        width = (uint16_t)(((uint32_t)pc * 86u) / 100u);
    }
    else
    {
        if (phase != DPH_RUN)
            return;

        elapsed = (SCHEDULER_GetTick10ms() - t0_10ms) / 100u;
        total   = cur.dur_s;

        if (total == 0u)
            return;

        if (elapsed >= total)
            elapsed = total;

        width = (uint16_t)((elapsed * 86u) / total);
    }""",
     'progress-head')

io.open('doppler.c', 'w', encoding='utf-8', newline='\n').write(c)
print('doppler.c ok')
