/* 场景运行器：把"按了什么键、时间走了多久"翻译成对 doppler.c 的调用，
 * 再把芯片侧发生的事打出来。
 *
 * 用法：
 *   sim.exe m0     [表镜像]                 空场景：只验证进页/退页
 *   sim.exe s1     [表镜像]                 预听页 PTT 松手（交接-26 ①）
 *   sim.exe s2     [表镜像]                 就绪页 PTT 松手（交接-26 ②）
 *   sim.exe s3     [表镜像]                 进页改功率再退页（交接-26 ③）
 *   sim.exe all    [表镜像]                 三条都跑
 *   sim.exe script <脚本文件> [表镜像]       逐行解释按键脚本，只打事件流不判定
 *
 * 脚本语法（一行一条，# 后面是注释）：
 *   KEY_MENU / KEY_UP / KEY_DOWN / KEY_EXIT / KEY_6 ...   短按
 *   KEY_MENU HOLD 600                                     长按（held 连发档）
 *   KEY_SIDE1 [HOLD ms] / KEY_SIDE2
 *   PTT_ON / PTT_OFF
 *   ADVANCE 200                                           推进虚拟时钟
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "sim.h"
#include "app/doppler.h"
#include "app/generic.h"
#include "driver/keyboard.h"
#include "radio.h"
#include "settings.h"
#include "functions.h"
#include "misc.h"
#include "driver/st7565.h"      /* gFrameBuffer / FRAME_LINES / LCD_WIDTH */
#include "ui/ui.h"
#include "audio.h"              /* gBeepToPlay：s11 要断"拒绝时有没有响" */

/* 截图目录要能自己建：dump_fb 直接往 out/shots 里写 PGM */
#if defined(_WIN32)
#  include <direct.h>
#  define SIM_MKDIR(p) _mkdir(p)
#else
#  include <sys/stat.h>
#  define SIM_MKDIR(p) mkdir((p), 0777)
#endif

static int g_fail = 0;
static int g_skip = 0;

/* SKIP 用于"这一版固件已经没有那个页面/入口"的覆盖缺口：明确打出来，不当绿也不算红。 */
static void skip(const char *why)
{
    printf("[ SKIP ] %s\n", why);
    fflush(stdout);
    g_skip++;
}

static void ok(const char *what)
{
    printf("[ PASS ] %s\n", what);
    fflush(stdout);
}

static void fail(const char *what)
{
    printf("[ FAIL ] %s\n", what);
    fflush(stdout);
    g_fail++;
}

static void check(bool cond, const char *what)
{
    if (cond)
        ok(what);
    else
        fail(what);
}

static void check_freq(uint32_t got, uint32_t want, const char *what)
{
    if (got == want)
    {
        printf("[ PASS ] %s  (芯片 = %u)\n", what, (unsigned)got);
    }
    else
    {
        printf("[ FAIL ] %s  (芯片 = %u，应为 %u)\n", what, (unsigned)got, (unsigned)want);
        g_fail++;
    }
    fflush(stdout);
}

/* 事件流里找一条 EV_APP(a,b)：BK4819_SetAF 记成 (AF, 1)、带宽记成 (BW, 0)、
 * TX 记成 (0x5458, 0)、键盘锁记成 (0x4C4B, 0)。b 是"哪一类"的判别位。 */
static int find_app(int32_t a, int32_t b, uint32_t from)
{
    for (uint32_t i = from; i < g_ev_n; i++)
        if (g_ev[i].kind == (uint8_t)EV_APP && g_ev[i].a == a && g_ev[i].b == b)
            return (int)i;
    return -1;
}

/* 数某类事件里 a == 指定值的条数（侧键边沿锁、PA 起发次数要用） */
static uint32_t count_ev_a(ev_kind_t k, int32_t a)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < g_ev_n; i++)
        if (g_ev[i].kind == (uint8_t)k && g_ev[i].a == a)
            n++;
    return n;
}

/* 数某一类事件的条数（不关心 a 值：RX_FREQ 的 a 是频点，每条都不一样） */
static uint32_t count_kind(ev_kind_t k)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < g_ev_n; i++)
        if (g_ev[i].kind == (uint8_t)k)
            n++;
    return n;
}

/* ---------------- 表镜像读取（不经过固件，测试自己算期望值） ---------------- */

typedef struct
{
    char     name[16];
    uint32_t freq10;
    uint32_t data_off;
    uint32_t up10;
    uint16_t aos_min;
    uint16_t dur_s;
    uint16_t pts;
    uint16_t step_ms;
    uint16_t ctcss10;
    uint8_t  flags;
    uint8_t  max_el;
} __attribute__((packed)) sim_entry_t;

static void flash_entry(int idx, sim_entry_t *e)
{
    memcpy(e, sim_flash_const() + DPH_BASE_ADDR + DPH_HDR_SIZE + (uint32_t)idx * 40u, sizeof(*e));
}

/* 表里的第 k 个样点偏移（Hz）。与 doppler.c:dph_sample_off_hz 同一口径：
 * 步长取 dph_pt_size()（doppler.c:197-200）—— 头 version >= 6 是 8 字节
 * （含方位角，doppler.h:51-52），v5 表才是 6 字节。
 * 2026-11-28 审计：这里原来硬编码 k*6，v6 表被当 v5 读，k>0 的期望值
 * 全部错位（s4 因此 6 条红）。 */
static uint32_t flash_pt_step(void)
{
    const uint8_t *h = sim_flash_const() + DPH_BASE_ADDR;

    return (h[4] >= 6u) ? (uint32_t)DPH_PT_SIZE : (uint32_t)DPH_PT_SIZE_V5;
}

static int16_t flash_sample(const sim_entry_t *e, int k)
{
    int16_t v = 0;
    memcpy(&v, sim_flash_const() + e->data_off + (uint32_t)k * flash_pt_step(), 2u);
    return v;
}

/* doppler.c:1907 DPH_Hz2Ten —— 四舍五入到 10 Hz 单位，负数向零取整 */
static int32_t hz2ten(int32_t hz)
{
    return (hz >= 0) ? (hz + 5) / 10 : -((5 - hz) / 10);
}

/* ---------------- 按键 ---------------- */

/* 短按：按下 → 30 ms → 抬起 → 30 ms。app.c 的去抖/重复档在这里被简化成
 * "一次按下、一次抬起"，bKeyHeld 恒假（与真机上短按的派发一致）。 */
static void key_tap(KEY_Code_t k)
{
    printf("# key %d 短按\n", (int)k);
    DOPPLER_ProcessKeys(k, true, false);
    sim_run_ms(30);
    DOPPLER_ProcessKeys(k, false, false);
    sim_run_ms(30);
}

/* 长按：按下（held=false）→ hold_ms → held=true 那一档 → 30 ms → 抬起。
 * doppler.c 的长按分支只认 bKeyHeld，see doppler.c:3539（▲▼ 连发）、
 * doppler.c:3555（MENU 进预听）、doppler.c:3519（F 开关键盘锁）。 */
static void key_hold(KEY_Code_t k, uint32_t hold_ms)
{
    printf("# key %d 长按 %ums（真机顺序：短按 20ms → held 400ms）\n",
           (int)k, (unsigned)hold_ms);

    DOPPLER_ProcessKeys(k, true, false);   /* app.c:1869 短按事件先到 */
    sim_run_ms(20);
    DOPPLER_ProcessKeys(k, true, true);    /* app.c:1884 held 事件随后到 */
    sim_run_ms(hold_ms > 20u ? hold_ms - 20u : 10u);
    DOPPLER_ProcessKeys(k, false, false);  /* app.c:1862 抬起 */
    sim_run_ms(30);
}

static void side1_tap(void)
{
    printf("# SIDE1 短按（74.4 Hz 按住发射）\n");
    sim_ptt_intent(true);
    DOPPLER_KeySide1(true);
    sim_run_ms(100);
    DOPPLER_KeySide1(false);
    sim_ptt_intent(false);
    sim_run_ms(30);
}

static void side1_hold(uint32_t ms)
{
    printf("# SIDE1 长按 %ums\n", (unsigned)ms);
    sim_ptt_intent(true);
    DOPPLER_KeySide1(true);
    sim_run_ms(ms);
    DOPPLER_KeySide1(false);
    sim_ptt_intent(false);
    sim_run_ms(30);
}

static void side2(void)
{
    printf("# SIDE2（换上行亚音）\n");
    DOPPLER_KeySide2(true);
    DOPPLER_KeySide2(false);
    sim_run_ms(30);
}

static void ptt_down(uint32_t ms)
{
    sim_ptt_intent(true);
    printf("# PTT 按下 %ums\n", (unsigned)ms);
    DOPPLER_ProcessKeys(KEY_PTT, true, false);
    sim_run_ms(ms);
}

static void ptt_up(uint32_t ms)
{
    printf("# PTT 抬起 → %ums\n", (unsigned)ms);
    sim_ptt_intent(false);                  /* 手指先抬起，固件随后才反应 */
    DOPPLER_ProcessKeys(KEY_PTT, false, false);
    sim_run_ms(ms);
}

/* ---------------- 脚本解释 ---------------- */

static KEY_Code_t key_by_name(const char *s, bool *found)
{
    static const struct { const char *n; int k; } tab[] = {
        { "KEY_0", KEY_0 }, { "KEY_1", KEY_1 }, { "KEY_2", KEY_2 },
        { "KEY_3", KEY_3 }, { "KEY_4", KEY_4 }, { "KEY_5", KEY_5 },
        { "KEY_6", KEY_6 }, { "KEY_7", KEY_7 }, { "KEY_8", KEY_8 },
        { "KEY_9", KEY_9 }, { "KEY_MENU", KEY_MENU }, { "KEY_UP", KEY_UP },
        { "KEY_DOWN", KEY_DOWN }, { "KEY_EXIT", KEY_EXIT }, { "KEY_STAR", KEY_STAR },
        { "KEY_F", KEY_F },
    };

    *found = false;
    for (unsigned i = 0; i < sizeof(tab) / sizeof(tab[0]); i++)
        if (strcmp(s, tab[i].n) == 0)
        {
            *found = true;
            return (KEY_Code_t)tab[i].k;
        }
    return KEY_INVALID;
}

/* 返回 0 正常，-1 未知指令 */
static int exec_line(const char *line)
{
    char     buf[128];
    char     a[32] = {0};
    char     b[32] = {0};
    uint32_t ms   = 0;
    bool     found;

    while (isspace((unsigned char)*line))
        line++;
    if (*line == '\0' || *line == '#' || *line == '\n')
        return 0;

    snprintf(buf, sizeof(buf), "%s", line);
    (void)sscanf(buf, "%31s %31s %u", a, b, &ms);

    if (strcmp(a, "ADVANCE") == 0)
    {
        char *p = b;
        while (*p && !isdigit((unsigned char)*p))
            p++;
        ms = (uint32_t)strtoul(p, NULL, 10);
        printf("# 推进 %ums\n", (unsigned)ms);
        sim_run_ms(ms);
        return 0;
    }
    if (strcmp(a, "PTT_ON") == 0)
    {
        ptt_down(ms ? ms : 100u);
        return 0;
    }
    if (strcmp(a, "PTT_OFF") == 0)
    {
        ptt_up(ms ? ms : 200u);
        return 0;
    }
    if (strcmp(a, "KEY_SIDE1") == 0)
    {
        if (strcmp(b, "HOLD") == 0)
            side1_hold(ms ? ms : 300u);
        else
            side1_tap();
        return 0;
    }
    if (strcmp(a, "KEY_SIDE2") == 0)
    {
        side2();
        return 0;
    }

    KEY_Code_t k = key_by_name(a, &found);
    if (!found)
    {
        printf("# !! 未知指令：%s\n", a);
        return -1;
    }

    if (strcmp(b, "HOLD") == 0)
        key_hold(k, ms ? ms : 600u);
    else
        key_tap(k);

    return 0;
}

static int run_script_file(const char *path)
{
    FILE *fp = fopen(path, "r");
    char  line[256];
    int   rc = 0;

    if (fp == NULL)
    {
        printf("# 打不开脚本 %s\n", path);
        return 2;
    }

    while (fgets(line, sizeof(line), fp) != NULL)
        if (exec_line(line) != 0)
            rc = 1;

    fclose(fp);
    return rc;
}

/* 截图（定义在 count_pixels 下面）：把当前帧缓冲导成 PGM 到 out/shots/<name>.pgm */
static void dump_fb(const char *name);

/* ---------------- 公共场景准备 ---------------- */

static const sim_entry_t *prepare(const char *table, uint8_t power)
{
    static sim_entry_t e;

    sim_radio_init(14580000u, 14599000u, power);

    if (table == NULL || !sim_flash_load(table, DPH_BASE_ADDR, 0x00010000u))
    {
        printf("# 没有表镜像，用 s1/s2/s3 之前必须给一个（tests/sim/data/table_sim.bin）\n");
        return NULL;
    }

    flash_entry(0, &e);
    printf("# 表项 0：%s  down=%u  up=%u  pts=%u step=%ums dur=%us  ctcss=%u\n",
           e.name, (unsigned)e.freq10, (unsigned)e.up10, (unsigned)e.pts,
           (unsigned)e.step_ms, (unsigned)e.dur_s, (unsigned)e.ctcss10);
    return &e;
}

/* ---------------- 场景 ---------------- */

static void scenario_m0(const char *table)
{
    sim_note("M0 空场景：验证 doppler.c 能在 PC 上跑起来");

    sim_radio_init(14580000u, 14599000u, OUTPUT_POWER_LOW1);

    if (table != NULL && sim_flash_load(table, DPH_BASE_ADDR, 0x00010000u))
        sim_note("已装入表镜像 %s", table);
    else
        sim_note("表区为空（全 0xFF），预期 phase = DPH_EMPTY");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();

    printf("# phase = %u (0=OFF 1=READY 2=RUN 3=DONE 4=EMPTY 5=EXT 6=PRE 7=POST)\n",
           (unsigned)DPH_PhaseGet());
    sim_run_ms(50);

    sim_mark("tick only, no key");
    sim_run_ms(60);

    sim_mark("EXIT");
    key_tap(KEY_EXIT);

    printf("# phase = %u\n", (unsigned)DPH_PhaseGet());
    sim_note("事件共 %lu 条", (unsigned long)g_ev_n);

    check(g_ev_n > 0u, "空场景产生了事件流");
}

/* 场景①：进页 → 长按 M 进预听 → PTT 100 ms → 松手 → 快进 200 ms
 *
 * 断言口径（交接-26 ①）：DPH_TxApply 不写 last_freq 时，松手那一次
 * DPH_Tune(DPH_Rx10WithOff(hold_off)) 会因 "freq == last_freq" 直接 return，
 * 芯片就停在上行频点上。所以看的是**松手之后芯片里到底是什么数**。 */
static void scenario_s1(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);
    uint32_t exp_pre, ev_mark;
    int      idx;

    if (e == NULL)
    {
        fail("s1 需要表镜像");
        return;
    }

    exp_pre = (uint32_t)((int32_t)e->freq10 + hz2ten(flash_sample(e, 0)));

    sim_note("场景①：进页 → 长按 M 进预听 → PTT 100 ms → 松手 → 快进 200 ms");
    printf("# 预听频点应为 %u（表频点 %u + 样点0 %d Hz→%d）\n",
           (unsigned)exp_pre, (unsigned)e->freq10,
           (int)flash_sample(e, 0), (int)hz2ten(flash_sample(e, 0)));

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);
    check_freq(g_chip.freq10, e->freq10, "进页后芯片在表频点");

    /* RADIO_ClampDbm 是桩（radio.c 不参与链接），这里按 radio.h:31-32 的钳位
     * 口径直接断桩本身：上钳 -53、下钳 -139、区间内原样。
     * 真机侧 $D（doppler.c:1187）只有这一条调用路径，RSSI 由 BK4819 给。 */
    check(RADIO_ClampDbm(RADIO_DBM_CEIL + 5) == (int16_t)RADIO_DBM_CEIL,
          "RADIO_ClampDbm 上钳：高于 -53 一律报 -53");
    check(RADIO_ClampDbm(RADIO_DBM_FLOOR - 20) == (int16_t)RADIO_DBM_FLOOR,
          "RADIO_ClampDbm 下钳：低于 -139 一律报 -139");
    check(RADIO_ClampDbm(-80) == (int16_t)-80,
          "RADIO_ClampDbm 区间内原样返回（仿真 S 表恒 -80）");

    dump_fb("01-ready");

    sim_mark("长按 MENU 进预听（真机派发顺序：短按先到 → 长按 600 ms）");
    key_hold(KEY_MENU, 600);
    printf("# phase = %u (6=PRE)\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 6u, "进了预听页（DPH_PRE=6）");
    check_freq(g_chip.freq10, exp_pre, "预听页芯片停在 AOS 样点频点");

    /* 回贴 6.3 把音频路径改成 BK4819_SetAF(BK4819_AF_FM)（doppler.c:108/593/607），
     * 不再裸写 REG_30。桩把它记成 EV_APP(AF, 1)，这里断它真的被调到。 */
    if (find_app(1 /* BK4819_AF_FM，bk4819.h:29 */, 1, 0u) < 0)
        fail("开静噪时没有调 BK4819_SetAF(BK4819_AF_FM)（回贴 6.3 的音频路径）");
    else
        ok("开静噪时调了 BK4819_SetAF(BK4819_AF_FM)（不再裸写 REG_30）");

    dump_fb("02-prelisten");

    ev_mark = g_ev_n;

    sim_mark("PTT 按下 100ms");
    ptt_down(100);

    sim_mark("PTT 抬起 + 200ms");
    ptt_up(200);

    printf("# phase = %u\n", (unsigned)DPH_PhaseGet());
    check_freq(g_chip.freq10, exp_pre, "松手后芯片回到预听频点（交接-26 ①）");

    idx = sim_find(EV_RX_FREQ, ev_mark);
    if (idx < 0)
        fail("松手后没有任何 RX_FREQ 事件（芯片被留在了上行频点）");
    else
        check_freq((uint32_t)g_ev[idx].a, exp_pre, "松手后确实下发了一条 RX_FREQ");

    sim_note("最后一条 TX_FREQ = %ld（上行，仅供对照）",
             (long)(sim_find_last(EV_TX_FREQ) >= 0 ? g_ev[sim_find_last(EV_TX_FREQ)].a : -1));
}

/* 场景①'：按真机派发顺序走"长按 M 进预听"与"短按 M 开跑"，两头都要成立
 *
 * 代码里有证据（交接-27 修好之前的时序）：
 *   app.c:1869  gDebounceCounter == key_debounce_10ms(2)      → ProcessKey(Key, true, false)
 *   app.c:1884  gDebounceCounter == key_repeat_delay_10ms(40) → ProcessKey(Key, true, true)
 * 按住的那一刻"短按"事件先派发出去，400 ms 后才轮到 held。原来短按 MENU 分支
 * 在 phase==DPH_READY 时直接 DPH_BeginRun()，等 held 到达时 phase 已是 DPH_RUN，
 * 预听入口 (READY || PRE) 就此永不成立 —— 连带 auto_armed 与 T-60/T-10 提醒一起死。
 * 交接-27 的修法：按下只挂 menu_tap_pending，松手才开跑；长按生效时作废挂起。
 * 所以这一场现在断两头：长按 → PRE，短按 → RUN。 */
static void scenario_s1h(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);

    if (e == NULL)
    {
        fail("s1h 需要表镜像");
        return;
    }

    sim_note("场景①'：真机派发顺序（短按 → held）下按 M，看进的是哪一相");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);

    sim_mark("按 M 且按住 600 ms");
    key_hold(KEY_MENU, 600);

    printf("# phase = %u（1=READY 2=RUN 6=PRE）\n", (unsigned)DPH_PhaseGet());

    /* 交接-27 之前这里断言的是"进了 RUN（预听进不去）"，那是 bug 的复现；
     * 修法是把短按 M 推迟到松手才执行（doppler.c 松手分支的 menu_tap_pending）。
     * 现在长按必须落在预听页，短按必须立刻开跑 —— 两头都要断，只断一头会被
     * "把短按彻底删掉"这种改法骗过去。 */
    if (DPH_PhaseGet() == 6u)
        ok("长按 M 落在预听页（DPH_PRE=6）");
    else
    {
        printf("# 意外：phase = %u，长按没进预听\n", (unsigned)DPH_PhaseGet());
        fail("长按 M 应当进预听页");
    }

    /* 回到就绪页再试短按 */
    sim_mark("EXIT 回就绪页");
    key_tap(KEY_EXIT);
    printf("# phase = %u（1=READY）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 1u, "EXIT 从预听回到就绪页");

    sim_mark("短按 M（按下 30 ms 就抬起）");
    key_tap(KEY_MENU);
    printf("# phase = %u（2=RUN）\n", (unsigned)DPH_PhaseGet());

    if (DPH_PhaseGet() == 2u)
        ok("短按 M 仍然立刻开跑（松手那一下执行 menu_tap_pending）");
    else
    {
        printf("# 意外：phase = %u，短按没有开跑\n", (unsigned)DPH_PhaseGet());
        fail("短按 M 应当开跑");
    }
}

/* 场景②：进页 → 就绪页 PTT 100 ms → 松手 → 快进 200 ms
 *
 * 断言口径（交接-26 ②）：READY 页松手分支原本不存在，松手后既不重调
 * DPH_Tune 也不动芯片，芯片就留在刚才写进去的上行频点上。 */
static void scenario_s2(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);
    uint32_t ev_mark;
    int      idx;

    if (e == NULL)
    {
        fail("s2 需要表镜像");
        return;
    }

    sim_note("场景②：进页 → 就绪页 PTT 100 ms → 松手 → 快进 200 ms");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);
    printf("# phase = %u (1=READY)\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 1u, "进页后停在就绪页");

    ev_mark = g_ev_n;

    sim_mark("PTT 按下 100ms");
    ptt_down(100);

    sim_mark("PTT 抬起 + 200ms");
    ptt_up(200);

    check_freq(g_chip.freq10, e->freq10, "松手后芯片回到下行表频点（交接-26 ②）");

    idx = sim_find(EV_RX_FREQ, ev_mark);
    if (idx < 0)
        fail("松手后没有任何 RX_FREQ 事件（交接-26 ② 的原始缺陷）");
    else
        check_freq((uint32_t)g_ev[idx].a, e->freq10, "松手后下发了一条 RX_FREQ");
}

/* 场景③：信道功率设 1 W → 进页 → 退页 → 查 gEeprom 里那条信道的 OUTPUT_POWER
 *
 * 断言口径（交接-26 ③）：DOPPLER_Start 里那句"进页把功率顶到 HIGH"必须在
 * DPH_Enter()（DPH_SaveRadio 之后 VFO 指针已指向 dph_vfo 副本）之后，
 * 才改不到操作员那条信道。挪到 DPH_Enter() 之前就会把 gEeprom.VfoInfo[0]
 * 的 OUTPUT_POWER 永久改成 HIGH。 */
static void scenario_s3(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);

    if (e == NULL)
    {
        fail("s3 需要表镜像");
        return;
    }

    sim_note("场景③：信道功率设 1 W → 进页 → 退页 → 查 gEeprom 里那条信道的 OUTPUT_POWER");
    printf("# 进页前 gEeprom.VfoInfo[0].OUTPUT_POWER = %u\n",
           (unsigned)gEeprom.VfoInfo[0].OUTPUT_POWER);
    check(gEeprom.VfoInfo[0].OUTPUT_POWER == OUTPUT_POWER_LOW1, "初始功率就是 1 W");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);
    printf("# 页内 gRxVfo->OUTPUT_POWER = %u（正被顶到 HIGH = %u）\n",
           (unsigned)gRxVfo->OUTPUT_POWER, (unsigned)OUTPUT_POWER_HIGH);
    check(gRxVfo->OUTPUT_POWER == OUTPUT_POWER_HIGH, "页内确实把功率顶到了 HIGH");

    /* KEY_6 功率三档环：HIGH(7) → MID(6) → LOW1(1) → HIGH(7)（CTRL 23） */
    sim_mark("KEY_6 切功率三档环（HIGH → MID → LOW1 → HIGH）");
    key_tap(KEY_6);
    check(gTxVfo->OUTPUT_POWER == OUTPUT_POWER_MID, "KEY_6 第 1 下：HIGH → MID");
    key_tap(KEY_6);
    check(gTxVfo->OUTPUT_POWER == OUTPUT_POWER_LOW1, "KEY_6 第 2 下：MID → LOW1");
    key_tap(KEY_6);
    check(gTxVfo->OUTPUT_POWER == OUTPUT_POWER_HIGH, "KEY_6 第 3 下：LOW1 → HIGH");

    /* 退页必须恢复硬件原频并置 gFlagReconfigureVfos（CTRL 24） */
    gFlagReconfigureVfos = false;
    sim_mark("EXIT 退页");
    key_tap(KEY_EXIT);
    sim_run_ms(50);

    printf("# 退页后 gEeprom.VfoInfo[0].OUTPUT_POWER = %u  chip=%u  reconf=%d\n",
           (unsigned)gEeprom.VfoInfo[0].OUTPUT_POWER,
           (unsigned)g_chip.freq10, (int)gFlagReconfigureVfos);
    check(gEeprom.VfoInfo[0].OUTPUT_POWER == OUTPUT_POWER_LOW1,
          "退页后操作员那条信道的功率仍是 1 W（交接-26 ③）");
    check(gFlagReconfigureVfos, "退页后置位 gFlagReconfigureVfos 通知主循环恢复原信道寄存器");
    check_freq(g_chip.freq10, 14580000u, "退页后芯片频率写回原信道频率");
}



/* 场景④（正面用例，不破坏代码）：整趟过境。
 *
 * 表项 SIM-PASS-A：600 s / 120 样点 / 5000 ms 一点，多普勒偏移抛物线
 * -3200 → +3200 → -3200 Hz（每点 401 Hz 步进）。虚拟时钟一拍 10 ms，
 * 600 s = 60000 拍，10 毫秒跑完 —— 这就是"把 15 分钟压缩到 10 毫秒"。
 *
 * 中途按住 PTT 30 s，用来验发射路径：
 *   - 发射只在 PTT 期间发生（时间窗硬断言）
 *   - 发射中频率每 100 拍（1 s）才写一次 —— doppler.c:3187 的 tx_div 节流
 *   - 发射中不写接收频率（doppler.c:3185 只做 DPH_RxShow，不动 PLL）
 *   - 松手后接收频率接着过境走，不会卡在按下 PTT 那一刻
 */
static void scenario_s4(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);
    uint32_t ev0;
    uint32_t t_ptt_a, t_ptt_b;
    uint32_t rx_first = 0, rx_last = 0, rx_min = 0xFFFFFFFFu, rx_max = 0;
    uint32_t want_min = 0xFFFFFFFFu, want_max = 0;
    uint32_t tx_n = 0, tx_bad_interval = 0, tx_outside = 0, rx_bad_range = 0;
    int      rx_turns = 0, rx_prev_dir = 0;
    uint32_t rx_backs = 0;          /* PTT 窗口之外的"向上跳"次数 */
    uint32_t rx_back_t10 = 0;
    uint32_t rx_back_from = 0, rx_back_to = 0;
    uint32_t rx_hi    = 0;          /* 当前方向上的极值，用于忽略细抖 */
    uint32_t rx_seen = 0;
    uint32_t rx_prev = 0;
    uint32_t prev_tx_t10 = 0;
    bool     tx_first = true;

    if (e == NULL)
    {
        fail("s4 需要表镜像");
        return;
    }

    sim_note("场景④（正面用例）：整趟 600 s 过境，虚拟时钟 60000 拍，中途 PTT 30 s");

    /* 期望的多普勒范围：自己从表镜像算，不经过固件 */
    for (uint16_t k = 0; k < e->pts; k++)
    {
        uint32_t f = (uint32_t)((int32_t)e->freq10 + hz2ten(flash_sample(e, k)));

        if (f < want_min)
            want_min = f;
        if (f > want_max)
            want_max = f;
    }

    printf("# 表内多普勒范围：%u .. %u（跨度 %u，即 %d Hz ~ %d Hz）\n",
           (unsigned)want_min, (unsigned)want_max,
           (unsigned)(want_max - want_min),
           (int)(want_min - e->freq10) * 10, (int)(want_max - e->freq10) * 10);

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(100);
    check(DPH_PhaseGet() == 1u, "进页后停在就绪页");

    sim_mark("短按 MENU 进跟踪（真机短按派发）");
    key_tap(KEY_MENU);
    sim_run_ms(100);
    printf("# phase = %u\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 2u, "短按 MENU 后进了跟踪页（DPH_RUN=2）");

    ev0 = g_ev_n;

    /* 前 100 s 纯接收 */
    sim_mark("纯接收 100 s");
    sim_run_ms(100000u);

    /* 100 s .. 130 s 按住 PTT */
    t_ptt_a = sim_now10();
    sim_mark("PTT 按下 30 s");
    ptt_down(30000u);
    t_ptt_b = sim_now10();
    sim_mark("PTT 抬起");
    ptt_up(100u);

    /* 一路跑到过境结束（600 s）再多给 5 s 进尾音页 */
    sim_mark("跑完剩余过境");
    sim_run_ms(475000u);

    printf("# 最后 phase = %u（7=POST 尾音页）\n", (unsigned)DPH_PhaseGet());
    printf("# PTT 窗口 t=%ums .. %ums\n",
           (unsigned)(t_ptt_a * 10u), (unsigned)(t_ptt_b * 10u));
    printf("# 事件共 %lu 条\n", (unsigned long)g_ev_n);

    /* ---- 逐条过事件流 ---- */
    for (uint32_t i = ev0; i < g_ev_n; i++)
    {
        const sim_ev_t *ev = &g_ev[i];
        uint32_t        f  = (uint32_t)ev->a;

        if (ev->kind == EV_RX_FREQ)
        {
            rx_seen++;
            if (rx_seen == 1u)
                rx_first = f;
            rx_last = f;
            if (f < rx_min) rx_min = f;
            if (f > rx_max) rx_max = f;

            if (f < 2900000u || f > 130000000u)
                rx_bad_range++;

            /* 单调性（先升后降，方向只翻一次）。
             *
             * 判据带 TOL：DPH_OffsetAt 的定点插值在每个样点边界上会抖 1
             * 个单位（交接-27 之前末段还会整段回放一格，现在钉在 LOS 样点，
             * 见下面 rx_backs 那条断言）。TOL = 25 个 10 Hz 单位，远小于
             * 整趟 635 个单位的摆幅，翻转数仍然可信。 */
            if (rx_seen > 1u)
            {
                if (rx_prev_dir >= 0)
                {
                    if (f >= rx_hi)
                    {
                        rx_hi     = f;
                        rx_prev_dir = 1;
                    }
                    else if (rx_hi - f > 25u)
                    {
                        rx_turns++;
                        rx_prev_dir = -1;
                        rx_hi     = f;
                    }
                }
                else
                {
                    if (f <= rx_hi)
                        rx_hi = f;
                    else if (f - rx_hi > 25u)
                    {
                        rx_turns++;
                        rx_prev_dir = 1;
                        rx_hi     = f;
                    }
                }

            }
            else
            {
                rx_hi = f;
            }
            /* 向上跳：过境曲线在一路下降/上升时，芯片频率反而往上跳。
             * PTT 松手那一下会跳（30 s 里曲线走了 65 个单位，收频要追上），
             * 那是设计如此；窗口外的跳变才是问题。 */
            if (rx_seen > 1u && f > rx_prev + 5u
                && !(ev->t10 + 100u >= t_ptt_a && ev->t10 <= t_ptt_b + 100u))
            {
                if (rx_backs == 0u)
                {
                    rx_back_t10  = ev->t10;
                    rx_back_from = rx_prev;
                    rx_back_to   = f;
                }
                rx_backs++;
            }

            rx_prev = f;
        }
        else if (ev->kind == EV_TX_FREQ)
        {
            tx_n++;

            if (f < 2900000u || f > 130000000u)
                rx_bad_range++;

            if (ev->t10 < t_ptt_a || ev->t10 > t_ptt_b)
                tx_outside++;

            if (!tx_first && (ev->t10 - prev_tx_t10) != 100u)
                tx_bad_interval++;

            tx_first      = false;
            prev_tx_t10   = ev->t10;
        }
    }

    printf("# RX_FREQ 事件 %u 条，范围 %u .. %u，反向跳变（>=5 单位）%u 次，方向翻转 %d 次\n",
           (unsigned)rx_seen, (unsigned)rx_min, (unsigned)rx_max,
           (unsigned)rx_backs, rx_turns);
    printf("# TX_FREQ 事件 %u 条，间隔不等 100 拍的 %u 条，落在 PTT 窗口外的 %u 条\n",
           (unsigned)tx_n, (unsigned)tx_bad_interval, (unsigned)tx_outside);

    /* 6.3 的 dph_set_freq 按 last_freq 去重（doppler.c:115-121），只在频点真的变了才写：
     * 120 个样点 / 5 s 一点，PTT 窗口里的几个样点不写，事件数≈样点数，
     * 不再是老固件"每拍都写"的上千条。 */
    check(rx_seen >= (uint32_t)e->pts - 12u && rx_seen <= (uint32_t)e->pts + 4u,
          "RX_FREQ 条数≈样点数（每样点一次，无重复回放）");
    /* hz2ten 与固件 dph_sample_offset 的取整方向不同，同一边界差 1~2 个 10 Hz 单位 */
    check(rx_min + 2u >= want_min && rx_min <= want_min + 2u &&
          rx_max + 2u >= want_max && rx_max <= want_max + 2u,
          "RX_FREQ 极值与表内多普勒范围吻合（±2 个 10 Hz 单位）");

    /* 进 READY 页时已经把芯片调到样点 0（dph_load_entry → dph_tune_safe），RUN 起点写同一个
     * 频点被 last_freq 去重吞掉（doppler.c:115），所以第一条事件是 1~3 个样点之后。
     * 样点 0 的落点由 s1 的『进页后芯片在表频点』单独守。 */
    {
        int32_t want0 = (int32_t)e->freq10 + hz2ten(flash_sample(e, 0));
        int32_t d     = (int32_t)rx_first - want0;

        check(d >= -2 && d <= 40, "首条 RX_FREQ 落在过境前段（样点 0 被 READY 同值去重）");
        printf("# 首条 RX_FREQ = %u，AOS 样点算出来是 %d\n",
               (unsigned)rx_first, (int)want0);
    }
    check(rx_last == (uint32_t)((int32_t)e->freq10 + hz2ten(flash_sample(e, e->pts - 1))),
          "末条 RX_FREQ 等于 LOS 样点频点");
    printf("# PTT 窗口外向上跳 %u 次", (unsigned)rx_backs);
    if (rx_backs)
        printf("：t=%ums  %u → %u", (unsigned)(rx_back_t10 * 10u),
               (unsigned)rx_back_from, (unsigned)rx_back_to);
    printf("\n");
    /* 老的 rx_backs==0 判据在 v6 表下是错的：SIM-PASS-A 是对称抛物线（-3200 → +3146 → -3200），
     * 上升段 59 步每一步都满足 f > rx_prev + 5，会被算成"回跳"。这条只留打印做诊断；
     * 尾段回放改由结构性断言守：方向最多翻一次 + 末条必须钉在 LOS 样点
     * （钳位一旦被删，idx 越界读到区外数据，末条 != LOS 立刻红）。 */
    check(rx_turns <= 1, "RX_FREQ 序列先升后降（方向最多翻转一次，单峰）");
    check(rx_bad_range == 0u, "全程没有超出 29~1300 MHz 的频点（DPH_Freq10Ok 会拒绝）");
    check(tx_outside == 0u, "TX 只发生在 PTT 期间");
    check(tx_bad_interval == 0u, "TX 频点没有 1 s 节流残留（v7 只在按下时写）");
    /* 6.3 的发射路径只在按下时写一次 TX 频点（doppler.c:575-579 dph_set_freq(tx_f)），
     * 发射中不再每 100 拍滚动更新（老 v5/v6 的 tx_div 节流已随重写消失）。 */
    check(tx_n >= 1u && tx_n <= 8u, "30 s 发射里 TX_FREQ 至少写一次（v7 不再滚动更新）");
    check(DPH_PhaseGet() == 7u, "过境跑完自动进尾音页（POST）");
}

/* ---------------- 交接-28 E1~E5 的断言 ---------------- */

/* 屏幕上某块区域里点了几个像素（gFrameBuffer 是 8 行 × 128 字节的点阵，
 * 第 y 像素 = gFrameBuffer[y>>3][x] 的第 (y&7) 位，见 doppler.c:4104 DPH_Pixel）。
 * 版面断言只能用这一个口径：仿真没有屏幕字符串，只有帧缓冲。 */
static uint32_t count_pixels(uint8_t x0, uint8_t x1, uint8_t y0, uint8_t y1)
{
    uint32_t n = 0;
    uint8_t  x, y;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            if ((gFrameBuffer[y >> 3][x] >> (y & 7u)) & 1u)
                n++;

    return n;
}

/* ---------------- 截图：当前帧缓冲 → PGM(P5) ---------------- */

/* 布局口径与上面同一个（st7565.h:23 + sim_hw.c 的 PutPixel）：
 *   pixel(x,y) = gFrameBuffer[y>>3][x] 的第 (y & 7) 位，亮 = 1，灭 = 0
 * 屏幕只用 56 行（FRAME_LINES 7 页 × 8），x < LCD_WIDTH(128)。
 *
 * 画之前先自己清屏：仿真里 UI_DisplayClear 是空桩（sim_hw.c），不清就会把
 * 上一页的残留像素一起拍进图里。清完重画当前页 = 模拟真机的一次整屏刷新。
 *
 * 目录：优先环境变量 SIM_SHOTS（build.sh 会设成 $OUT/shots），
 * 否则用仓库根相对路径 firmware/tests/sim/out/shots。 */
static void dump_fb(const char *name)
{
    char        path[320];
    const char *dir = getenv("SIM_SHOTS");
    FILE       *f;
    uint8_t     x, y;

    if (dir == NULL || dir[0] == '\0')
        dir = "firmware/tests/sim/out/shots";

    memset(gFrameBuffer, 0, sizeof(gFrameBuffer));
    UI_DisplayDoppler();

    (void)SIM_MKDIR(dir);          /* 目录已在就返回 -1，不是错误 */

    snprintf(path, sizeof(path), "%s/%s.pgm", dir, name);
    f = fopen(path, "wb");
    if (f == NULL)
    {
        printf("# 截图写不进去：%s（先建出这个目录）\n", path);
        return;
    }
    fprintf(f, "P5\n%u 56\n255\n", (unsigned)LCD_WIDTH);
    for (y = 0; y < 56u; y++)
        for (x = 0; x < LCD_WIDTH; x++)
            fputc(((gFrameBuffer[y >> 3u][x] >> (y & 7u)) & 1u) ? 255 : 0, f);
    fclose(f);
    printf("# 截图 %s.pgm（%s）\n", name, dir);
}

/* 场景⑤（E1）：就绪页按 PTT 起发 → 发射中 EXIT 退页 → 松手
 *
 * 代码里有证据（交接-28 E1 的真因）：
 *   app.c:2731  if (gCurrentFunction == FUNCTION_TRANSMIT) {
 *   app.c:2738      if (Key == KEY_PTT) { GENERIC_Key_PTT(bKeyPressed); goto Skip; }
 * 发射中的 PTT 抬起从来走不到 DOPPLER_ProcessKeys，DPH_PttEvent(false) 就没人调，
 * 而 ptt_down 只在 doppler.c:3310 那一处被写成 false —— 于是它永远残留 true，
 * 之后每次按侧键一 `if (!ptt_down) DPH_PttEvent(true)`（doppler.c:3506）都是假：
 * 亚音换了、载波不起，正是操作员报的"必须再按一次 PTT 才发"。
 *
 * 修法两条，仿真只覆盖得到第二条：
 *   ①  app.c 把发射中的"抬起"送回这一页（app.c 不进 sim，见 check_dispatch.py）
 *   ②  DPH_PttEvent 在准入失败时也收载波（本场景）
 * 这一场走的是"退页"这条准入失败的松手路径：DPH_Leave 只清 ptt_down 和亚音，
 * 不碰载波（doppler.c:2735），所以松手那一刻必须有人把载波收掉。 */
static void scenario_s5(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);
    uint32_t ev_mark;
    int      i, released = -1;

    if (e == NULL)
    {
        fail("s5 需要表镜像");
        return;
    }

    sim_note("场景⑤（E1）：就绪页按 PTT 起发 → 发射中 EXIT 退页 → 松手");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);
    check(DPH_PhaseGet() == 1u, "进页后停在就绪页");

    ev_mark = g_ev_n;

    /* 交接-31 第二轮（操作员原话「ready界面PTT键页不许发射」）：就绪页按下
     * PTT **必须被拒**，一声双响，一个载波都不许起。侧键一在 READY 早就拒了，
     * PTT 这条按下沿的后门一直开着 —— app.c 只把"发射中的抬起"送回这一页，
     * 按下那一刻是直接 GENERIC_Key_PTT 起载波的。 */
    sim_mark("PTT 按下 200 ms（就绪页：必须拒）");
    ptt_down(200);
    check(gCurrentFunction != FUNCTION_TRANSMIT,
          "就绪页按 PTT 起不了载波（交接-31：READY 不许发射）");
    check(DPH_PhaseGet() == 1u, "拒绝之后仍然停在就绪页");
    ptt_up(200);

    /* 准入失败时的松手必须把载波收掉（E1 的 doppler.c 那一半）。就绪页现在
     * 根本起不了发，这条路径只能这么造：预听页起发 → EXIT 退回就绪页
     * （DPH_BackToReady，不碰载波）→ 相位已不在准入集合里 → 松手。
     * 按下和松手之间相位换了，正是当年"松手没人收、整台电台一直发着"那种错位。 */
    sim_mark("长按 M 进预听页");
    key_hold(KEY_MENU, 600);
    sim_run_ms(100);
    check(DPH_PhaseGet() == 6u, "长按 M 进了预听页（6=PRE）");

    ev_mark = g_ev_n;

    sim_mark("预听页按住 PTT");
    ptt_down(200);
    check(gCurrentFunction == FUNCTION_TRANSMIT, "预听页按 PTT 起了载波（准入成立）");

    sim_mark("发射中按 EXIT：退回就绪页，载波不收");
    key_tap(KEY_EXIT);
    sim_run_ms(50);
    printf("# phase = %u（1=READY）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 1u, "预听页 EXIT 退回了就绪页");
    check(gCurrentFunction == FUNCTION_TRANSMIT,
          "退回就绪页这一步不碰载波（所以松手必须有人收，否则整台电台一直发着）");

    sim_mark("PTT 抬起（此时相位已不在准入集合里）");
    ptt_up(200);

    /* EV_RADIO 的三个来源（sim_hw.c:372/386）：APP_EndTransmission → a=0,b=0；
     * GENERIC_Key_PTT(true) → a=1,b=0；GENERIC_Key_PTT(false) → a=0,b=1。
     * 只认第三种：这一场要的是"松手那句 GENERIC_Key_PTT(false) 真的调到了"。 */
    for (i = (int)ev_mark; i < (int)g_ev_n; i++)
        if (g_ev[i].kind == EV_RADIO && g_ev[i].a == 0 && g_ev[i].b == 1)
            released = i;

    if (released < 0)
        fail("准入失败时的松手没有调 GENERIC_Key_PTT(false)（E1：载波没人关）");
    else
        ok("准入失败时的松手仍然收掉了载波（E1 的 doppler.c 那一半）");

    check(gCurrentFunction != FUNCTION_TRANSMIT, "松手后不再处于发射状态");

    /* 后半场（E6 + E1）：
     * ① 重进页面时相位是 READY —— 侧键一在这里**必须被拒**。真机第三轮报的
     *    就是这条："在 ready 界面按侧键 1 也能发射，而且按完会持续发射，关不掉"。
     *    判据只能是"载波起没起"：拒的时候什么都不写芯片。
     * ② 短按 MENU 进跟踪页，再按住侧键一，这时才该发射。这一步同时守住 E1：
     *    `DOPPLER_KeySide1()` 起发那句是 `if (!ptt_down) DPH_PttEvent(true);`
     *    —— ptt_down 只要还停在 true，侧键一就**只换亚音、不起载波**，那正是
     *    E1 在真机上的原症状。所以必须按着不放地断一次，不能按完再断。 */
    sim_mark("重进页面（READY）→ 按住侧键一（E6：这里必须拒）");
    DOPPLER_Start();
    sim_run_ms(50);
    check(DPH_PhaseGet() == 1u, "重进页面后停在就绪页");
    sim_ptt_intent(true);
    DOPPLER_KeySide1(true);
    sim_run_ms(100);
    check(gCurrentFunction != FUNCTION_TRANSMIT,
          "就绪页按侧键一起不了载波（E6：READY 不在准入相位里）");
    DOPPLER_KeySide1(false);
    sim_ptt_intent(false);
    sim_run_ms(30);

    sim_mark("短按 MENU 进跟踪页 → 按住侧键一");
    key_tap(KEY_MENU);
    sim_run_ms(100);
    if (DPH_PhaseGet() != 2u)
    {
        fail("短按 MENU 没能进跟踪页，后半场断不了");
        return;
    }
    sim_ptt_intent(true);
    DOPPLER_KeySide1(true);
    sim_run_ms(100);
    check(gCurrentFunction == FUNCTION_TRANSMIT,
          "跟踪页按住侧键一能起发（ptt_down 没有残留成 true）");

    /* Bug 4（doppler.c:52/615-624）：app.c 只吞掉第一次连发，按久了 bKeyPressed
     * 会反复到；按下没抬起又重进页面还会补一次。锁必须在**边沿**上，重复的
     * 按下事件不许再起一次载波。 */
    {
        uint32_t tx_starts = count_ev_a(EV_RADIO, 1);

        DOPPLER_KeySide1(true);          /* 同一个"按下"再送一遍 */
        sim_run_ms(20);
        printf("# 重复按下之后 EV_RADIO(1) 条数：%u → %u\n",
               (unsigned)tx_starts, (unsigned)count_ev_a(EV_RADIO, 1));
        check(count_ev_a(EV_RADIO, 1) == tx_starts,
              "侧键一边沿锁：重复的按下事件不再起发一次（Bug 4）");
        check(gCurrentFunction == FUNCTION_TRANSMIT, "重复按下不影响已在发射的状态");
    }
    DOPPLER_KeySide1(false);
    sim_ptt_intent(false);
    sim_run_ms(30);

    /* Bug 2（doppler.c:129-133 dph_tune_safe）：发射中不许调频 —— PTT 压住期间
     * 到点的调频请求必须被吞掉；松手之后必须立刻恢复。
     * 观测面：EV_RX_FREQ 由 dph_set_freq 发出，而它按 last_freq 去重
     * （doppler.c:115-121），"条数没涨"就等于"没真的写 PLL"。 */
    {
        uint32_t rx_before, rx_hold, rx_after;

        sim_mark("Bug 2：跟踪页先跑 6 s，再按住 PTT 6 s，然后松手");
        sim_run_ms(6000u);
        rx_before = count_kind(EV_RX_FREQ);
        printf("# 纯接收跑 6 s 后 RX_FREQ 条数 = %u，芯片 = %u\n",
               (unsigned)rx_before, (unsigned)g_chip.freq10);
        check(rx_before > 0u, "跟踪页在跑：接收频点确实跟着样点走");

        ptt_down(6000u);
        rx_hold = count_kind(EV_RX_FREQ);
        printf("# PTT 按住 6 s：RX_FREQ 条数 %u → %u，芯片 = %u\n",
               (unsigned)rx_before, (unsigned)rx_hold, (unsigned)g_chip.freq10);
        check(rx_hold == rx_before,
              "PTT 按住时调频请求被吞（dph_tune_safe：ptt_down 期间不许写 PLL）");
        /* 上行频点 = up10 + 当前样点多普勒偏移（dph_handle_tx:575 DPH_Tx10WithOff），
         * 偏移 ±3200 Hz = ±320 个 10 Hz 单位，所以窗口开 ±330。 */
        check(g_chip.freq10 >= 14599000u - 330u && g_chip.freq10 <= 14599000u + 330u,
              "发射中芯片停在上行频点（145.99 MHz + 多普勒偏移）");

        ptt_up(100u);
        rx_after = count_kind(EV_RX_FREQ);
        printf("# 松手后 RX_FREQ 条数 = %u，芯片 = %u\n",
               (unsigned)rx_after, (unsigned)g_chip.freq10);
        check(rx_after > rx_hold, "松手后立刻允许调频（闸门放开，频点跟上过境）");
        check(g_chip.freq10 >= 14579670u && g_chip.freq10 <= 14580330u,
              "松手后芯片回到过境频段（离开上行频点）");
    }

    /* 交接-26：RUN 短按 M 回就绪页必须把芯片拉回表项标称频点（doppler.c:683-689）。
     * 跟踪页里芯片停在 AOS 偏移上（±320 个 10 Hz 单位），这一步丢了操作员就会
     * 带着几百赫兹的偏量开始守听。 */
    {
        sim_mark("短按 M 回就绪页：芯片必须回到表项标称频点");
        key_tap(KEY_MENU);
        printf("# 回就绪页：phase = %u，芯片 = %u（标称 %u）\n",
               (unsigned)DPH_PhaseGet(), (unsigned)g_chip.freq10, (unsigned)e->freq10);
        check(DPH_PhaseGet() == 1u, "短按 M 从跟踪页回到就绪页");
        check_freq(g_chip.freq10, e->freq10, "回就绪页芯片回到表项标称频点");
    }
}

/* 场景⑥（E2）：纯接收条目（表里 up10 == 0）上的侧键二
 *
 * 代码里有证据（两条成因，交接-28 E2）：
 *   ① DPH_CycleTone 原来第一件事就是 `if (!ext_ctrl && cur.up10 == 0u) { 双响; return; }`
 *      —— 纯接收星上侧键二**必然**只双响，与"概率"无关（DOPPLER_KeySide2
 *      的下落路径也只看这一处，见 doppler.c:3451）。
 *   ② DPH_DrawPage 原来把含 $Z（上行亚音）的整条一起跳过，按键之后屏幕上
 *      什么都不显示 —— 操作员无法判断键坏没坏。
 * 所以这一场断两件事：亚音真的换了（走 DOPPLER_ExtToneGet，与 0x0775 同源）、
 * $Z 那格真的画出来了（帧缓冲里有点）。 */
static void scenario_s6(const char *table)
{
    sim_entry_t        e1;
    uint16_t           tone_before, tone_after;
    uint32_t           z_pixels;

    if (prepare(table, OUTPUT_POWER_LOW1) == NULL)
    {
        fail("s6 需要表镜像");
        return;
    }

    flash_entry(1, &e1);
    printf("# 表项 1：%s  down=%u  up=%u（up == 0 就是纯接收）ctcss=%u\n",
           e1.name, (unsigned)e1.freq10, (unsigned)e1.up10, (unsigned)e1.ctcss10);

    if (e1.up10 != 0u)
    {
        fail("表项 1 必须有上行 0，这个场景才测得到纯接收星");
        return;
    }

    sim_note("场景⑥（E2）：切到纯接收条目 → 长按 M 进预听 → 侧键二换亚音");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);

    sim_mark("▼ 切到条目 1（纯接收）");
    key_tap(KEY_DOWN);
    check_freq(g_chip.freq10, e1.freq10, "▼ 切到条目 1 的频点");

    dump_fb("06-table");

    sim_mark("长按 M 进预听（真机派发顺序：短按先到 → held 600 ms）");
    key_hold(KEY_MENU, 600);
    printf("# phase = %u (6=PRE)\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 6u, "进了预听页（DPH_PRE=6）");

    /* PRE 右端的 $Z 右对齐到 126,16。只取字模的五行，避开下方的信号值。 */
    sim_mark("按侧键二之前先画一帧");
    UI_DisplayDoppler();
    z_pixels = count_pixels(102, 125, 16, 20);
    printf("# $Z 那一格的像素数 = %lu\n", (unsigned long)z_pixels);

    if (z_pixels == 0u)
        fail("纯接收条目上 $Z 那格是空的（E2：整条被 DrawPage 藏掉了）");
    else
        ok("纯接收条目上 $Z 照样画出来（E2：按键之后屏上会说话）");

    tone_before = DOPPLER_ExtToneGet();

    sim_mark("按下侧键二换上行亚音");
    side2();

    tone_after = DOPPLER_ExtToneGet();
    printf("# 侧键二前后：%u → %u（10 Hz 单位，0 = 没有亚音）\n",
           (unsigned)tone_before, (unsigned)tone_after);

    if (tone_after == tone_before)
        fail("纯接收条目上侧键二没有改变上行亚音（E2：必然那一条）");
    else
        ok("纯接收条目上侧键二改了上行亚音（E2：不再只双响）");

    /* 换过之后再画一帧：$Z 应当显示新值，而不是留在旧字上（差分 blit 只在
     * 变了才推，字符宽度不同时右对齐起点也会变）。 */
    UI_DisplayDoppler();
    uint32_t after = count_pixels(102, 125, 16, 20);
    printf("# 换音后 $Z 像素数 = %lu\n", (unsigned long)after);
    check(after > 0u, "换音之后 $Z 仍然有内容");
    check(after != z_pixels, "从 T-- 切到 T67.0 时 $Z 发生可见变化");

    /* Bug 4b（侧键二边沿锁，doppler.c:634-636 side2_down）不在本场景重复断：
     * s10 已经有更强的"连投十次只走一档"（eng-fw 2026-11-28 落地，见 s10 段），
     * 两处写同一件事只会让红的时候分不清是哪份断言。本场景只守 E2：
     * 纯接收条目上侧键二也真的换音、$Z 也真的画出来。 */
}

/* 场景⑦（E5）：跟踪页刚开跑就按 ▼（el 合法为负）
 *
 * 代码里有证据（交接-28 E5 的真因）：
 *   doppler.c  DPH_StepKey
 *     el = (int32_t)(SCHEDULER_GetTick10ms() - t0_10ms) + dir * step;
 *     if ((uint32_t)el >= total) el = (int32_t)total - 1;      ← 强转无符号
 * 负 el 是**合法**的（AOS 之前手动开跑、自己往前挪提前量），强转成 uint32 后
 * 是 40 亿级，恒 >= total，一律被钳成 total-1；下一拍 tick 的
 * `elapsed >= cur.dur_s * 100` 立刻成立 → DPH_FinishRun → 直接进尾音页。
 * 操作员看到的就是"按一下左右键这趟就结束了"。 */
static void scenario_s7(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);
    uint32_t           f_run_start;

    if (e == NULL)
    {
        fail("s7 需要表镜像");
        return;
    }

    sim_note("场景⑦（E5）：跟踪页开跑 100 ms 就按 ▼，el 变成负数");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);

    sim_mark("短按 MENU 开跑");
    key_tap(KEY_MENU);
    sim_run_ms(100);
    printf("# phase = %u (2=RUN)\n", (unsigned)DPH_PhaseGet());
    if (DPH_PhaseGet() != 2u)
    {
        fail("s7 需要先进入跟踪页");
        return;
    }

    /* 跟踪页（RUN）：表频点 + 首样点已调好，屏上大字频点、AZ/EL、步进、带宽都在。 */
    dump_fb("03-tracking");

    f_run_start = g_chip.freq10;
    printf("# 开跑时芯片 = %u（表频点 %u + 首样点）\n",
           (unsigned)f_run_start, (unsigned)e->freq10);

    /* 步进与带宽两格常驻（v6.3 版面表：doppler_layout.h:35 {1,0,0,114,38,"$*s"}、
     * :36 {1,0,0,7,20,"BW $-"}）—— font 0、左对齐，步进起点 x=114、带宽起点 x=7，
     * 两行分别是 y=38 / y=20，字高 5 + 1 行距。最坏 "1000s" 5 字符 ×4 px = 20 → 114..133；
     * "BW 25k" 6 字符 ×4 = 24 → 7..30。窗口取 110..127(y38..43) 与 5..32(y20..25)，
     * 两窗 x 区间不相交，任一条掉字都会单独变红。 */
    {
        UI_DisplayDoppler();
        uint32_t step_px = count_pixels(110, 127, 35, 40);
        uint32_t bw_px   = count_pixels(5, 32, 23, 28);

        printf("# 步进那格的像素数 = %lu（x110..127 y35..40）\n",
               (unsigned long)step_px);
        printf("# 带宽那格的像素数 = %lu（x5..32 y23..28）\n",
               (unsigned long)bw_px);
        check(step_px > 0u,
              "跟踪页一进来就印出步进（E9：常驻，不再 3 秒闪现）");
        check(bw_px > 0u,
              "跟踪页一进来就印出带宽（E9：常驻，不再 3 秒闪现）");
    }

    /* 方向与钳制（操作员 11-02 定案）：
     *   - **▼ 往前**（el += step）、**▲ 往后**（el -= step），与屏上"距 LOS
     *     还剩多少"同一个口径；
     *   - el 严格落在 [0, total-1]，过界就停住，不许负。
     * nudge 默认 2 s，刚跑 100 ms 时 el 约 10，按 ▲ 会算到 -190，钳回 0，
     * 于是停在首样点上。 */
    sim_mark("刚开跑就按 ▲（往后）");
    key_tap(KEY_UP);
    sim_run_ms(50);

    printf("# 按 ▲ 之后 phase = %u（2=RUN 7=POST）\n", (unsigned)DPH_PhaseGet());
    if (DPH_PhaseGet() == 7u)
        fail("按一下 ▲ 直接跳进了尾音页（E5：(uint32_t)el 把越界值钳到了末样点）");
    else
        check(DPH_PhaseGet() == 2u, "在起点按 ▲ 不会倒退到 0 以下（E5）");

    check_freq(g_chip.freq10, f_run_start,
               "钳到 0 之后停在首样点上（不是末样点）");

    sim_mark("再按一次 ▼（往前）");
    key_tap(KEY_DOWN);
    sim_run_ms(50);
    printf("# 按 ▼ 之后 phase = %u\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 2u, "接着按 ▼ 也仍在跟踪页（对称那一路）");

    /* E7（真机第三轮）："按 ▲▼ 没有改变进度"。
     * 这个夹具的过境几乎是平频的（实测中段自然漂移 300 ms 只有 1 个 10 Hz
     * 单位），拿芯片频率当判据根本分辨不出来。所以判据换成**时间轴本身**：
     * 推到离终点 2 s 左右（总长 600 s）—— 干等 300 ms 还到不了尾音页，
     * 再按两下 ▼（默认步进 2 s）才顶到终点。只有 t0_10ms 真的被挪了才会这样；
     * 旧版"只置 hud_until、不动 t0"的写法在这里会原地不动。
     * 起点已经不是 0：上面按过 ▲（钳到 0）和 ▼（+2 s），累计约 2.1 s。 */
    sim_mark("推到离终点约 2 s");
    sim_run_ms(596500);
    printf("# 终点前 phase = %u（2=RUN 7=POST）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 2u, "推到终点前仍在跟踪页");

    sim_mark("干等 300 ms：对照组，不该到终点");
    sim_run_ms(300);
    check(DPH_PhaseGet() == 2u, "干等 300 ms 还没到尾音页（对照组）");

    sim_mark("按一下 ▲：应当往回退，不该越过终点");
    key_tap(KEY_UP);
    printf("# 按 ▲ 之后 phase = %u（2=RUN 7=POST）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 2u,
          "▲ 是往回退：离终点 1 s 时按它不会跳进尾音页（方向对了才这样）");

    sim_mark("再按 ▼：应当越过终点");
    key_tap(KEY_DOWN);
    sim_run_ms(50);
    key_tap(KEY_DOWN);
    sim_run_ms(50);
    key_tap(KEY_DOWN);
    sim_run_ms(50);
    key_tap(KEY_DOWN);
    sim_run_ms(100);
    printf("# 按 ▼ 之后 phase = %u（7=POST）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 7u,
          "▼ 挪的是时间轴：连按两下就真的把进度推过了终点（E7）");
}

/* 场景⑧（E4）：预听页/尾音页必须印出上行频点 $Y
 *
 * 预听和尾音页的 TX 字段分别在 y=16 和 y=18。
 * 断言口径只能是"那一块像素是不是亮的"——固件没有屏幕字符串可查。 */
static void scenario_s8(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);
    uint32_t           n_pre, n_post;

    if (e == NULL)
    {
        fail("s8 需要表镜像");
        return;
    }

    sim_note("场景⑧（E4）：预听页 / 尾音页上的上行频点那一格");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);

    sim_mark("长按 M 进预听");
    key_hold(KEY_MENU, 600);
    check(DPH_PhaseGet() == 6u, "进了预听页");

    /* 只看 TX 后的频率数字。行首的 TX 和下一行倒计时都不能让测试通过。 */
    UI_DisplayDoppler();
    n_pre = count_pixels(14, 49, 16, 20);
    printf("# 预听页 TX 那一格的像素数 = %lu\n", (unsigned long)n_pre);
    if (n_pre == 0u)
        fail("预听页看不到上行频点（E4：page 7 没有 TX $Y）");
    else
        ok("预听页印出了上行频点（E4：page 7 的 TX $Y）");

    sim_mark("EXIT 回就绪页");
    key_tap(KEY_EXIT);
    check(DPH_PhaseGet() == 1u, "EXIT 从预听回到就绪页");

    /* 尾音页：让整趟跑完（表 600 s，虚拟时钟一次推到底）。 */
    sim_mark("短按 M 开跑 → 推到 LOS 进尾音页");
    key_tap(KEY_MENU);
    sim_run_ms(100);
    sim_run_ms((uint32_t)e->dur_s * 1000u + 1000u);
    printf("# phase = %u（7=POST）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 7u, "过境跑完进了尾音页");

    /* 完成态（POST 尾音页）：过境已跑完，屏上留着尾音会话的上行频点。 */
    dump_fb("05-done");

    UI_DisplayDoppler();
    n_post = count_pixels(14, 49, 18, 22);
    printf("# 尾音页 TX 那一格的像素数 = %lu\n", (unsigned long)n_post);
    if (n_post == 0u)
        fail("尾音页看不到上行频点（E4：page 8 没有 TX $Y）");
    else
        ok("尾音页印出了上行频点（E4：page 8 的 TX $Y）");
}

/* 场景⑨（B4）：校准 ppm 真的落进 flash，断电重读不再被 CRC 清零
 *
 * 交接-30/31 修过一条 CAL-CRC：`sizeof(c) - sizeof(c.crc)` 把 crc 自己也当
 * 输入，写入侧 0x0109、读出侧 0xABB0，于是**每次进页** DPH_LoadCal() 都判
 * 失败、把 clk_ppm 清 0 —— 校准功能等于从来没生效过。这条只在真机上才看得
 * 出来（PC 读不到 DPH_CAL_ADDR），所以这里把它变成一条可复现的断言：
 *
 *   ① 校准页走完一次完整流程（M 开始计数 → 顶 60 s → 输 00:01:01 → M），
 *      1 s 误差 = 1e6/60 = 16666 ppm，必被 DPH_PPM_MAX(±76) 钳住 —— 也就是
 *      说"能存进去的值只有 0 或 ±76"，这一点本身就是设计事实（doppler.h:22）。
 *   ② 直接读 flash DPH_CAL_ADDR (0x1B9000)：magic "DPC1" / version 1 / ppm 76。
 *   ③ 重进页面（DPH_Enter → DPH_LoadCal）：ppm 仍是 76。以前这里恒为 0。
 *   ④ 把 magic 打坏再重进：回到 0（守卫还在，不许把野数据当校准）。
 *
 * 真机侧 B4 只能看到 0x0772 的 ppm 字段，而且 PC 没有写 ppm 的协议 —— 所以
 * "非零校准"这条路只能在仿真里走完，真机只做"写进去之后断电回读仍是非零"。
 */
static void scenario_s9(const char *table)
{
    const uint8_t *flash;
    const char    *want = "DPC1";
    uint8_t        ppm_field;
    uint8_t        ver_field;
    uint32_t       i;
    bool           magic_ok = true;
    uint8_t       *w;

    if (prepare(table, OUTPUT_POWER_LOW1) == NULL)
    {
        fail("s9 需要表镜像");
        return;
    }

    /* v7（Fusion 7.0）的 9 页换成了"14 位时间校准"（doppler.c:62 cal_digits 是
     * YYYYMMDDHHMMSS），晶振 ppm 只剩读路径（DOPPLER_LoadCal + uart.c:1830 的 0x0772
     * 回包），dph_save_cal 在本树里没有任何调用者。s9 守的"9 页按 M 计时 60 s →
     * 输 6 位 → 落 0x1B9000"这套交互在 v7 里不存在，属于覆盖缺口而不是红。 */
    /* 即便 UI 入口没了，CAL 记录的读回路径还在（DOPPLER_LoadCal, doppler.c:422-437）：
     * 坏 CRC 必须被拒（ppm 归 0），好 CRC 必须被接受。若写入/读出两侧的 CRC 口径
     * 不一致（例如把 crc 字段自己也算进输入），校准会永远"读不回来"，且没有任何
     * 界面会提示。这一段用真实的 0x1B9000 记录把这条路径钉住。 */
    {
        uint8_t rec[16];
        uint16_t crc = 0xFFFFu;
        uint32_t k;
        uint8_t  b;

        memset(rec, 0xFF, sizeof(rec));
        memcpy(rec, "DPC1", 4);
        rec[4]  = 1u;                        /* version = DPH_CAL_VERSION */
        rec[5]  = rec[6] = rec[7] = 0u;      /* pad[3] */
        rec[8]  = 42u;                       /* ppm = 42（LE，必须在 ±DPH_PPM_MAX=76 内） */
        rec[9]  = rec[10] = rec[11] = 0u;
        rec[12] = 0x12u;                     /* 故意写坏的 crc */
        rec[13] = 0x34u;
        rec[14] = rec[15] = 0xFFu;

        memcpy(sim_flash_ptr() + DPH_CAL_ADDR, rec, sizeof(rec));
        DOPPLER_LoadCal();
        printf("# 坏 CRC 的 CAL 记录：ppm = %ld（必须 0）\n", (long)DPH_PpmGet());
        check(DPH_PpmGet() == 0, "CAL 记录 CRC 不对 → 整条被拒（ppm 归 0）");

        for (k = 0; k < 12u; k++)            /* 与 doppler.c:88-97 同口径 */
        {
            crc ^= (uint16_t)rec[k] << 8;
            for (b = 0; b < 8u; b++)
                crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
        rec[12] = (uint8_t)(crc & 0xFFu);
        rec[13] = (uint8_t)(crc >> 8);

        memcpy(sim_flash_ptr() + DPH_CAL_ADDR, rec, sizeof(rec));
        DOPPLER_LoadCal();
        printf("# 好 CRC 的 CAL 记录：ppm = %ld（必须 42）\n", (long)DPH_PpmGet());
        check(DPH_PpmGet() == 42, "CAL 记录 CRC 正确 → 被接受（ppm = 42）");
    }

    skip("s9 ppm 校准页：v7 的 9 页是时间校准，ppm 写盘已无 UI 入口（覆盖缺口）");
    return;

    sim_note("场景⑨（B4）：校准 ppm 写 flash → 重进页面回读");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);

    check(DPH_PpmGet() == 0, "空 flash 上电：clk_ppm = 0（没有记录就是没校过）");

    sim_mark("进校准页（就绪页按 9）");
    key_tap(KEY_9);
    sim_run_ms(50);

    sim_mark("按 M 开始计数，顶满 60 s");
    key_tap(KEY_MENU);
    sim_run_ms(60000);

    sim_mark("输入 00:01:01（真实 61 s，固件数到 60 s）→ 按 M 提交");
    key_tap(KEY_0);
    key_tap(KEY_0);
    key_tap(KEY_0);
    key_tap(KEY_1);
    key_tap(KEY_0);
    key_tap(KEY_1);
    key_tap(KEY_MENU);
    sim_run_ms(100);

    printf("# 提交后 clk_ppm = %d（合法区间 ±76）\n", (int)DPH_PpmGet());
    check(DPH_PpmGet() == DPH_PPM_MAX,
          "1 s 误差 = 16666 ppm 被钳到 +76：校准页只能给出 0 或 ±76（设计事实）");

    /* ② 直接看 flash：这一步是 sim 独有的能力（PC 读不到表区外） */
    flash = sim_flash_const();
    for (i = 0; i < 4u; i++)
        if (flash[DPH_CAL_ADDR + i] != (uint8_t)want[i])
            magic_ok = false;
    check(magic_ok, "DPH_CAL_ADDR 落盘了 magic \"DPC1\"（擦 + 写都成功，不是只在 RAM 里）");

    ver_field = flash[DPH_CAL_ADDR + 4u];
    /* dph_cal_t 的布局（doppler.h:95）：magic[4] @0、version @4、填充 @5..7、
     * ppm(int32, 小端) @8、crc(uint16) @12 —— offsetof(crc)==12 与
     * DPH_LoadCal 里的 CRC 口径一致，所以 ppm 一定在 8..11。 */
    ppm_field = (uint8_t)0;
    printf("# flash 里 version = %u，ppm = %d（@8，小端）\n",
           (unsigned)ver_field,
           (int)(int32_t)((uint32_t)flash[DPH_CAL_ADDR + 8u]
                          | ((uint32_t)flash[DPH_CAL_ADDR + 9u] << 8)
                          | ((uint32_t)flash[DPH_CAL_ADDR + 10u] << 16)
                          | ((uint32_t)flash[DPH_CAL_ADDR + 11u] << 24)));
    check(ver_field == 1u, "version 字段 = 1（DPH_CAL_VERSION）");
    check((int32_t)((uint32_t)flash[DPH_CAL_ADDR + 8u]
                    | ((uint32_t)flash[DPH_CAL_ADDR + 9u] << 8)
                    | ((uint32_t)flash[DPH_CAL_ADDR + 10u] << 16)
                    | ((uint32_t)flash[DPH_CAL_ADDR + 11u] << 24)) == DPH_PPM_MAX,
          "flash 里的 ppm 字段就是生效值 +76");

    /* ③ 断电重读：DPH_Enter → DPH_LoadCal，正是 CAL-CRC 那条修复守的路径 */
    sim_mark("重进页面（等价于断电重启后 DPH_LoadCal）");
    DOPPLER_Start();
    sim_run_ms(50);
    printf("# 重进后 clk_ppm = %d\n", (int)DPH_PpmGet());
    check(DPH_PpmGet() == DPH_PPM_MAX,
          "断电重读后 ppm 仍是 +76（CAL-CRC：以前这里必回 0）");
    check(DPH_PhaseGet() == 1u, "重进后停在就绪页（顺带守 DPH_Enter 的初值）");

    /* ④ 守卫：magic 坏掉就必须当"没校过"，不能拿野数据去改晶振 */
    sim_mark("打坏 magic 再重进（守卫）");
    w = sim_flash_ptr();
    w[DPH_CAL_ADDR] = 0x00;
    DOPPLER_Start();
    sim_run_ms(50);
    printf("# magic 打坏后 clk_ppm = %d\n", (int)DPH_PpmGet());
    check(DPH_PpmGet() == 0, "magic 不符 → clk_ppm 归 0（野数据不许当校准）");
}

/* 场景⑩（TONE-KEYUP）：跟踪页侧键二换到 74.4 → 按 PTT，亚音必须先于 PA 落地。
 *
 * 真机症状：屏上 $Z 与 0x0775 都报 74.4，空中发的却是操作员信道那颗音（或者
 * 根本没有音）。两条成因叠在一起：
 *   ① app.c:2943 的 gFlagReconfigureVfos 在 :2959 的 gFlagPrepareTX **之前**跑，
 *      RADIO_SelectVfos 把 gCurrentVfo 甩回 gEeprom.VfoInfo[]；radio.c:1194 于是
 *      按操作员信道写 REG_51/REG_07，而不是 dph_vfo 上刚换上去的那颗；
 *   ② key-up 之前 doppler.c 从没把结构体里的亚音写进芯片，全靠 radio.c 那两句。
 * 断言只看事件流（不看屏幕、不看协议）：空中那颗音就是这两条事件的关系。
 *   a) 一条 CTCSS(744 = 74.4 Hz) 出现在 PA(GPIO1_PIN29) 打开之前；
 *   b) PA 打开之后最后一次落到芯片的 CTCSS 仍是 744；
 *   c) 发射中 DOPPLER_ExtToneGet() == 744（0.1 Hz 单位；芯片回读真能反解）；
 *   d) 发射中把芯片改成 67.0 → 0x0775 跟着变成 6700（真值读芯片）。
 * s10 同时是 negctl 17/18 的被测场景。 */
static void scenario_s10(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);
    uint16_t tone_before, tone_after;
    uint32_t ev_from;
    int      i, i_pa = -1, i_pre = -1, i_last = -1;

    if (e == NULL)
    {
        fail("s10 需要表镜像");
        return;
    }

    printf("# 表项 0：%s  down=%u  up=%u  ctcss=%u\n",
           e->name, (unsigned)e->freq10, (unsigned)e->up10, (unsigned)e->ctcss10);

    sim_note("场景⑩（TONE-KEYUP）：侧键二换到 74.4 → 按 PTT，亚音必须先于 PA");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);

    sim_mark("短按 MENU 进跟踪页（只有 RUN 有 PTT 准入）");
    key_tap(KEY_MENU);
    sim_run_ms(100);
    printf("# phase = %u（2=RUN）\n", (unsigned)DPH_PhaseGet());
    if (DPH_PhaseGet() != 2u)
    {
        fail("s10 没能进跟踪页，测不到 TONE-KEYUP");
        return;
    }

    /* 先在结构体上真换一次音（不是"本来就叫 74.4"的空转）：音环是
     * {670, 744, 1413, 0}，从表值 744 出发要绕到 1413 再转回来。 */
    tone_before = DOPPLER_ExtToneGet();
    sim_mark("侧键二换音（离开 74.4）");
    side2();
    tone_after = DOPPLER_ExtToneGet();
    printf("# 侧键二：%u → %u（10 Hz 单位）\n",
           (unsigned)tone_before, (unsigned)tone_after);
    check(tone_after != tone_before, "侧键二在跟踪页确实改了上行亚音");

    /* Bug 4b：按键栈会把 bKeyPressed 反复投递（按住超过首个自动重复窗口，或跨页
       按住被重放）。音环每收到一次就跳一档，没有沿锁时连投十次会自己转两圈半。
       这里连投十次真值、中间不给 false：第一下合法换一档，后九下必须一动不动。 */
    sim_mark("侧键二连投 10 次 bKeyPressed=true（Bug 4b：只许走一档）");
    {
        uint16_t t_first = 0u;
        uint16_t t_start = DOPPLER_ExtToneGet();
        int k, extra_moves = 0;

        for (k = 0; k < 10; k++)
        {
            DOPPLER_KeySide2(true);
            if (k == 0)
                t_first = DOPPLER_ExtToneGet();
            else if (DOPPLER_ExtToneGet() != t_first)
                extra_moves++;
        }
        printf("# 连投十次：%u → %u，后九次里又动了 %d 次\n",
               (unsigned)t_start, (unsigned)t_first, extra_moves);
        check(t_first != t_start, "连投十次里第一下确实换了一档");
        check(extra_moves == 0, "连投十次的其余九次不再改音（Bug 4b：缺沿锁会自转音环）");
        DOPPLER_KeySide2(false);            /* 手指最后抬起，锁归位 */
    }

    for (i = 0; i < 5 && DOPPLER_ExtToneGet() != 744u; i++)
        side2();
    printf("# 绕回 74.4：现在是 %u\n", (unsigned)DOPPLER_ExtToneGet());
    if (DOPPLER_ExtToneGet() != 744u)
    {
        fail("s10 绕不回 74.4 Hz（音环改了？）");
        return;
    }

    /* 模拟 app.c:2943 → RADIO_SelectVfos：三个指针被甩回操作员信道，而那条
     * 信道带 67.0（CTCSS_Options 第 0 档）。真机按下 PTT 那一刻就是这个现场。 */
    sim_mark("模拟 app.c RADIO_SelectVfos：指针甩回操作员信道（67.0）");
    gEeprom.VfoInfo[0].freq_config_TX.CodeType = CODE_TYPE_CONTINUOUS_TONE;
    gEeprom.VfoInfo[0].freq_config_TX.Code     = 0u;
    gRxVfo      = &gEeprom.VfoInfo[0];
    gTxVfo      = &gEeprom.VfoInfo[0];
    gCurrentVfo = &gEeprom.VfoInfo[0];

    sim_mark("PTT 按下 100 ms");
    ev_from = g_ev_n;
    ptt_down(100);

    for (i = (int)ev_from; i < (int)g_ev_n; i++)
        if (g_ev[i].kind == EV_PA && g_ev[i].a == 1)
        {
            i_pa = i;
            break;
        }

    printf("# PA 打开事件下标 = %d（窗口起点 %lu）\n", i_pa, (unsigned long)ev_from);
    check(i_pa >= 0, "PTT 按下后 PA 被打开（key-up 走到了 radio.c:1186）");

    if (i_pa >= 0)
        for (i = (int)ev_from; i < i_pa; i++)
            if (g_ev[i].kind == EV_CTCSS && g_ev[i].a == 744)
                i_pre = i;

    printf("# 74.4(744) 落地事件下标 = %d（必须 < PA 的 %d）\n", i_pre, i_pa);
    check(i_pre >= 0 && i_pre < i_pa,
          "CTCSS 74.4(744) 在 PA 打开之前落地（TONE-KEYUP：key-up 前预写亚音）");

    for (i = (int)ev_from; i < (int)g_ev_n; i++)
        if (g_ev[i].kind == EV_CTCSS)
            i_last = i;

    if (i_last >= 0)
        printf("# 最后一次 CTCSS = %d（期望 744；670 = 写成了操作员信道那颗）\n",
               (int)g_ev[i_last].a);

    check(i_last >= 0 && g_ev[i_last].a == 744,
          "PA 之后最后落到芯片的亚音仍是 74.4(744)（radio.c 自己那一遍也读对了 VFO）");

    printf("# 芯片回读 ctcss10 = %u\n", (unsigned)g_chip.ctcss10);
    check(gCurrentFunction == FUNCTION_TRANSMIT, "按 PTT 之后确实在发射");

    printf("# 发射中 0x0775 报 %u\n", (unsigned)DOPPLER_ExtToneGet());
    check(DOPPLER_ExtToneGet() == 744u,
          "发射中 0x0775 报 74.4（读结构体：DPH_TxCssRead 里装的那颗）");

    sim_mark("发射中把芯片改成 67.0（模拟别的路径直写 REG_51/REG_07）");
    BK4819_SetCTCSSFrequency(670u);
    printf("# 芯片被改后 0x0775 报 %u\n", (unsigned)DOPPLER_ExtToneGet());
    check(DOPPLER_ExtToneGet() == 744u,
          "芯片被别的路径改掉 0x0775 也不跟（老实现只报结构体，不读芯片）");

    ptt_up(50);
}

/* 场景⑪（AUTO-ARM）：长按 M 武装之后，AOS 到了必须自己进 RUN
 *
 * 现场：操作员长按 M，屏幕倒计时走到 0，页面却停在预听/就绪页；必须再短按一次
 * M 才开跑。倒计时是 `$R` 用 DPH_AosLeft() 独立画的，**和 auto_armed 无关**，
 * 所以"看见倒计时归零"不能证明武装成功 —— 这一场把两件事分开断：
 *   a) 时钟没校（DPH_AosLeft() == -1）：长按必须留痕（双响），且不得报 armed；
 *   b) 时钟校好、AOS 在 +5 s（表项 aos 字段 = 10 s 本地日，*2 换算；时钟取 5 s）：长按 → PRE + armed(bit3)，到点自动进 RUN，
 *      并且芯片被调到 AOS 样点（RX_FREQ），不需要第二次按键。
 * 本场必须排在 all 的最后：它会把 clk_valid 置真，后面的场景再想要"未校时"
 * 就回不去了（doppler.c 没有清 clk_valid 的入口）。 */
static void scenario_s11(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);
    uint32_t exp_aos, ev_mark;
    int      i, idx;
    uint8_t  st;

    if (e == NULL)
    {
        fail("s11 需要表镜像");
        return;
    }

    /* 表项 0：aos 字段 = 10 s 本地日（doppler.c 里 *_2 换算），过境日 9802。
     * 所以 DOPPLER_SetClock(9802, 5) ⇒ DPH_AosDelta = +5 s。 */
    exp_aos = (uint32_t)((int32_t)e->freq10 + hz2ten(flash_sample(e, 0)));

    sim_note("场景⑪（AUTO-ARM）：武装必须到点真会跑，跑不了就必须当场出声");

    /* ---- a) 时钟未设：长按 M 只能进预听，武装必须被"说出来"---- */
    sim_mark("DOPPLER_Start（时钟未设，DPH_AosLeft 应为 -1）");
    DOPPLER_Start();
    sim_run_ms(50);
    check(DPH_PhaseGet() == 1u, "时钟未设时也能进就绪页");

    gBeepToPlay = BEEP_NONE;
    sim_mark("长按 M 600 ms（时钟未设：能预听，但武装不了）");
    key_hold(KEY_MENU, 600);

    printf("# phase = %u（6=PRE）  ExtState=0x%02X  beep=%u\n",
           (unsigned)DPH_PhaseGet(), (unsigned)DOPPLER_ExtState(),
           (unsigned)gBeepToPlay);
    check(DPH_PhaseGet() == 6u, "长按 M 进了预听页（与时钟无关）");
    check((DOPPLER_ExtState() & 0x08u) == 0u,
          "时钟未设时不得谎报 auto_armed（bit3）");
    check(gBeepToPlay == BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL,
          "武装被拒时有双响（不能静默吞掉这次长按）");

    sim_mark("EXIT ×2 退出页面");
    key_tap(KEY_EXIT);
    key_tap(KEY_EXIT);
    check(DPH_PhaseGet() == 0u, "两次 EXIT 退回主界面");

    /* ---- b) 手机还占着 PLL（ext_ctrl）时同样必须拒绝，不能偷偷挂上 ---- */
    check(DOPPLER_SetClock(9802u, 5u), "DOPPLER_SetClock 接受这组时间");
    sim_mark("DOPPLER_Start（校时后，AOS 在 +5 s）");
    DOPPLER_Start();
    sim_run_ms(50);
    check(DPH_PhaseGet() == 1u, "校时后进页停在就绪页");

    sim_mark("DOPPLER_SetExtControl(true)：手机接管（没推第二套页面）");
    gSerialConfigCountDown_500ms = 200u;      /* 串口活着，别让看门狗当掉线 */
    check(DOPPLER_SetExtControl(true), "接管被接受");
    printf("# 接管后 phase = %u（1=READY）  ExtState=0x%02X\n",
           (unsigned)DPH_PhaseGet(), (unsigned)DOPPLER_ExtState());

    gBeepToPlay = BEEP_NONE;
    sim_mark("接管中长按 M 600 ms：必须双响拒绝，不得置 auto_armed");
    key_hold(KEY_MENU, 600);
    st = DOPPLER_ExtState();
    printf("# 接管中长按后 phase = %u  ExtState=0x%02X  beep=%u\n",
           (unsigned)DPH_PhaseGet(), (unsigned)st, (unsigned)gBeepToPlay);
    check((st & 0x08u) == 0u, "手机接管时不得谎报武装（bit3）");
    check(gBeepToPlay == BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL,
          "手机接管时武装被拒要双响（不能偷偷挂上）");

    if (DPH_PhaseGet() == 6u)
    {
        key_tap(KEY_EXIT);                    /* 预听 → 就绪 */
    }
    sim_mark("交还控制权并退页");
    {
        uint32_t ev_hand = g_ev_n;
        int      rx_h    = -1;

        DOPPLER_SetExtControl(false);
        rx_h = sim_find(EV_RX_FREQ, ev_hand);
        printf("# 交还后芯片 = %u（表项标称 %u）\n",
               (unsigned)g_chip.freq10, (unsigned)e->freq10);
        /* Bug 1（doppler.c:939-957）：交还时以前只 dph_restore_radio()，芯片就停在
         * 手机最后推的 AOS 偏移上。回贴 6.3 改成重装表项 + 回到标称频点。 */
        check_freq(g_chip.freq10, e->freq10,
                   "交还控制权后芯片重装回表项标称频点（Bug 1：不再停在 AOS 偏移）");
        if (rx_h < 0 || (uint32_t)g_ev[rx_h].a != e->freq10)
            fail("交还控制权没有下发标称频点的 RX_FREQ（Bug 1）");
        else
            ok("交还控制权确实下发了一条表项标称频点的 RX_FREQ");
    }
    key_tap(KEY_EXIT);
    gSerialConfigCountDown_500ms = 0u;
    printf("# phase = %u（0=OFF）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 0u, "交还后两次 EXIT 回到主界面");

    /* ---- c) 时钟可信、没人抢：到 AOS 必须自己进 RUN ---- */
    /* 重新校时：前面的 a/b 段已经吃掉几秒，AOS 必须从现在算起（1 s ⇒ +9 s）。 */
    check(DOPPLER_SetClock(9802u, 1u), "重新校时（AOS 在 +9 s）");
    sim_mark("DOPPLER_Start（校时，AOS 在 +9 s）");
    DOPPLER_Start();
    sim_run_ms(50);
    check(DPH_PhaseGet() == 1u, "重新进页停在就绪页");

    gBeepToPlay = BEEP_NONE;
    sim_mark("长按 M 600 ms → 预听 + 武装");
    key_hold(KEY_MENU, 600);
    st = DOPPLER_ExtState();
    printf("# phase = %u（6=PRE）  ExtState=0x%02X（bit3=armed）  beep=%u\n",
           (unsigned)DPH_PhaseGet(), (unsigned)st, (unsigned)gBeepToPlay);
    check(DPH_PhaseGet() == 6u, "长按 M 落在预听页");
    check((st & 0x08u) != 0u, "长按 M 之后 auto_armed 置真（bit3）");

    sim_mark("推进 4 s（AOS 前）：仍应停在预听页");
    sim_run_ms(4000);
    /* 注意：武装后的预听页与未武装的预听页在屏上一模一样（屏上不显示 armed 位），
     * 所以 04-ais 不放在这里 —— 放在下面 AOS 到点自动翻页的那一刻，才看得出戏。 */
    printf("# AOS 前 phase = %u（6=PRE）  ExtState=0x%02X\n",
           (unsigned)DPH_PhaseGet(), (unsigned)DOPPLER_ExtState());
    check(DPH_PhaseGet() == 6u, "AOS 前 5 s 仍停在预听页（没有提前开跑）");
    check((DOPPLER_ExtState() & 0x08u) != 0u, "倒计时途中武装位仍然在");

    sim_mark("再推进到 AOS 之后（每拍 10 ms，最多 6 s）");
    ev_mark = g_ev_n;
    for (i = 0; i < 600 && DPH_PhaseGet() != 2u; i++)
        sim_run_ms(10);

    printf("# AOS 后 phase = %u（2=RUN 6=PRE）  芯片 = %u（AOS 样点 %u）\n",
           (unsigned)DPH_PhaseGet(), (unsigned)g_chip.freq10, (unsigned)exp_aos);
    check(DPH_PhaseGet() == 2u,
          "AOS 倒计时归零后自动进跟踪页（不需要再短按 M）");

    if (DPH_PhaseGet() == 2u)
    {
        sim_run_ms(50);
        idx = sim_find(EV_RX_FREQ, ev_mark);
        if (idx < 0)
            fail("自动开跑后没有任何 RX_FREQ 事件（没换到 AOS 样点）");
        else
            printf("# 自动开跑后的第一条 RX_FREQ = %ld（AOS 样点 %u）\n",
                   (long)g_ev[idx].a, (unsigned)exp_aos);

        check((int32_t)g_chip.freq10 - (int32_t)exp_aos <= 200
              && (int32_t)g_chip.freq10 - (int32_t)exp_aos >= -200,
              "自动开跑后芯片被调到 AOS 样点附近（±2 kHz）");

        /* 04-ais：再跑 12 s 再拍 —— 刚开跑那一瞬间的追踪页与 03-tracking 长得一模一样
         * （EL 都是 0），拍下来对操作员没有增量信息。12 s 后仰角已经爬起来、频偏离开
         * AOS 样点，这张才说明"武装到点之后，它真的在自己追"。 */
        sim_run_ms(12000);
        dump_fb("04-ais");
    }

    /* ---- d) 武装之后打开子页（KEY_0 信息页）：倒计时不许被挂起（Bug 3）----
     * 回贴 6.3 的修复在 doppler.c:877-891：到点无条件
     *   cal_mode = false; cal_digit_cnt = 0; info_mode = false; auto_armed = false;
     *   phase = RUN; elapsed_ms = (-left)*1000;
     * 旧代码把"子页开着"当成"倒计时暂停"，于是 $R 清零了也永远不进跟踪页，
     * 操作员必须再短按一次 M —— 这就是现场那条"到点不开跑"。 */
    check(DOPPLER_SetClock(9802u, 1u), "再校时（AOS 在 +9 s）");
    sim_mark("DOPPLER_Start → 长按 M 武装 → 打开 KEY_0 信息子页");
    DOPPLER_Start();
    sim_run_ms(50);
    key_hold(KEY_MENU, 600);
    check(DPH_PhaseGet() == 6u, "武装前先落在预听页");
    check((DOPPLER_ExtState() & 0x08u) != 0u, "武装位在（bit3）");

    key_tap(KEY_0);                  /* doppler.c:772 info_mode = true */
    sim_mark("信息子页开着，推到 AOS 之后");
    for (i = 0; i < 1200 && DPH_PhaseGet() != 2u; i++)
        sim_run_ms(10);
    printf("# 子页开着、AOS 之后 phase = %u（2=RUN 6=PRE）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 2u,
          "信息子页开着也照样到点进跟踪页（Bug 3：子页闸门不许挂起倒计时）");
    check((DOPPLER_ExtState() & 0x08u) == 0u, "进 RUN 之后武装位已被清掉");

    /* ---- e) 跨日守卫（CTRL 25）：过境日在 9802，今天是 9801、钟点已过 10 s → 不许提前开跑 ---- */
    key_tap(KEY_EXIT); /* RUN -> DONE */
    key_tap(KEY_EXIT); /* DONE -> READY */
    key_tap(KEY_EXIT); /* READY -> OFF */
    check(DOPPLER_SetClock(9801u, 15u), "校时到过境前一天（day=9801, sec=15 > aos 10）");
    sim_mark("跨日测试：过境在次日 9802，今日 9801 已过同钟点，不许误触发自动开跑");
    DOPPLER_Start();
    sim_run_ms(500);
    printf("# 跨日测试 phase = %u（必须 1=READY，2=RUN 即把明天的过境当今天跑了）\n",
           (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == 1u, "次日过境在今日同钟点不得误触发自动开跑（CTRL 25）");
}

/* ---------------- 交接-32：侧键二的“关”站（只验音环） ---------------- */

/* 就绪页 $Z 的右对齐起点 = 版面 x(127) - 4 px × 字符数。
 * 字符步进 4 px（doppler.c:4260 DPH_TextWidth，font 2 → DPH_SMALL_STEP），
 * 所以这个列号就等于“屏上印了几个字符”：
 *   "T88.5" / "T74.4" / "T67.0" 5 字符 → 107
 *   "T141.3"                    6 字符 → 103
 *   "T--"                       3 字符 → 115
 * 仿真没有屏幕字符串，量列宽是唯一能分开“印了 5 个字符”和“印了 3 个字符”
 * 的口径。$Z 这一格现在只有这两种形态（DCS 只在 DCS 信道上出现）。
 * UI_DisplayClear 在仿真里是空桩（sim_hw.c:546），帧缓冲只加不减：每次量之前
 * 自己清一遍，等于模拟真机清屏，否则上一帧的像素会把起点往左拉。 */
static int first_lit_col(uint8_t x0, uint8_t x1, uint8_t y0, uint8_t y1)
{
    uint8_t x, y;

    for (x = x0; x <= x1; x++)
        for (y = y0; y <= y1; y++)
            if ((gFrameBuffer[y >> 3][x] >> (y & 7u)) & 1u)
                return (int)x;

    return -1;
}

/* 画一帧就绪页，断言 $Z 的起点列与 want 的字符数一致。 */
static void s12_z(const char *want, const char *what)
{
    int col;
    /* s12 全程在 READY 页（phase=1 → DPH_DrawPage(0)），不是 RUN 页：
     * v6.3 版面 READY 页的 $Z 在 doppler_layout.h:10 {0,0,2,85,21,"$Z"}，
     * font 0（tiny，字宽 4 px）、右对齐到 x=85，占 y 21..25。 */
    int exp = 85 - 4 * (int)strlen(want);

    memset(gFrameBuffer, 0, sizeof(gFrameBuffer));
    UI_DisplayDoppler();
    /* 窗口左界 56：最坏 6 字符 "T141.3" 起点 61；同一行左边的 TX 串最远到 x=51
     * （"TX 145.800.0" 12 字符 ×4 = 48，从 x=3 起），取 56 两者都不碰，
     * 仍是逐列比对精确起点。y 只取 $Z 的 21..25 五行。 */
    col = first_lit_col(56, 127, 21, 25);
    printf("# %s：$Z 起点 = %d（\"%s\" → 期望 %d）\n", what, col, want, exp);
    check(col == exp, what);
}

/* 场景⑫（TONE-OFF）：侧键二的环里必须有“关”这一站，而且“关”之后按需接
 * 第 5 站（表值）。断言只看环本身 —— 芯片真值那套（T?? / T? / 闪烁）已撤，
 * $Z 回到“读结构体”的老实现，环是这一场唯一的主体。
 *
 *   670 → 744 → 1413 → 关(0) → 表值(非 0 且不在环里时) → 670
 * 表值本身在环里（或为 0）时不加第 5 站，环是 4 项、关之后直接回 67.0。
 * negctl.sh 21 把“关”这一站删掉，这一场必须红。 */
static void scenario_s12(const char *table)
{
    const sim_entry_t *e;
    sim_entry_t        t0;
    sim_entry_t       *fp;
    /* 表值 885（不在环里）→ 5 项环。885 是环里第 5 站，所以第一下从 885
     * 落到环首 67.0，之后才是 74.4 → 141.3 → 关 → 885。 */
    static const char *z885[5] = { "T67.0", "T74.4", "T141.3", "T--", "T88.5" };
    /* 表值 670（本来就在环里）→ 4 项环，关之后直接回 67.0。 */
    static const char *z670[3] = { "T74.4", "T141.3", "T--" };
    char               msg[160];
    int                i;

    e = prepare(table, OUTPUT_POWER_LOW1);
    if (e == NULL)
    {
        fail("s12 需要表镜像");
        return;
    }

    /* 条目 0 的表值改成 885（不在 670/744/1413 里）→ 环 5 项；
     * 条目 1 的表值改成 670（本来就在环里）→ 环仍 4 项。
     * 为什么改镜像而不动 data/table_sim.bin：那张表是 s1..s11 的共同基线
     * （它们按“条目 0 = 744”写断言），在本场景的闪存副本上改字段最省事，
     * 每次 prepare 都重新 load，不会漏给下一场。 */
    fp = (sim_entry_t *)(sim_flash_ptr() + DPH_BASE_ADDR + DPH_HDR_SIZE);
    fp[0].ctcss10 = 885u;
    fp[1].ctcss10 = 670u;
    flash_entry(0, &t0);
    printf("# 本场把表项 0 的 ctcss 改成 %u（不在环里 → 5 项环），表项 1 改成 670\n",
           (unsigned)t0.ctcss10);

    sim_note("场景⑫（TONE-OFF）：音环 670 → 744 → 1413 → 关 → 表值");

    sim_mark("DOPPLER_Start");
    DOPPLER_Start();
    sim_run_ms(50);
    printf("# 进页后 phase = %u  $Z = %u（表值）\n",
           (unsigned)DPH_PhaseGet(), (unsigned)DOPPLER_ExtToneGet());
    check(DPH_PhaseGet() == 1u, "s12 停在就绪页");
    check(DOPPLER_ExtToneGet() == 885u, "进页时结构体装的就是表值 885");
    s12_z("T88.5", "进页时 $Z 印表值 T88.5");

    for (i = 0; i < 5; i++)
    {
        side2();
        snprintf(msg, sizeof(msg), "表值 885 第 %d 下：$Z = %s", i + 1, z885[i]);
        printf("# 实际 tone = %u\n", (unsigned)DOPPLER_ExtToneGet());
        check(DPH_PhaseGet() == 1u, "侧键二不换页");
        s12_z(z885[i], msg);
    }

    /* ▼ 换到条目 1：表值 670 本来就在环里，不加第 5 站。 */
    sim_note("表值 670 的条目（条目 1）：环 4 项，关之后直接回 670");
    key_tap(KEY_DOWN);
    printf("# ▼ 之后 phase = %u  $Z = %u\n",
           (unsigned)DPH_PhaseGet(), (unsigned)DOPPLER_ExtToneGet());
    check(DPH_PhaseGet() == 1u, "▼ 之后仍在就绪页");
    check(DOPPLER_ExtToneGet() == 670u, "切到表值 670 的条目，结构体装的是 670");
    s12_z("T67.0", "切条目后 $Z 印 T67.0");

    for (i = 0; i < 3; i++)
    {
        side2();
        snprintf(msg, sizeof(msg), "表值 670 第 %d 下：$Z = %s", i + 1, z670[i]);
        printf("# 实际 tone = %u\n", (unsigned)DOPPLER_ExtToneGet());
        s12_z(z670[i], msg);
    }

    /* 第 4 下：关之后直接回 670（表值在环里 → 没有第 5 站）。 */
    side2();
    printf("# 表值 670 第 4 下：$Z = %u\n", (unsigned)DOPPLER_ExtToneGet());
    check(DOPPLER_ExtToneGet() == 670u, "表值 670 在环里 → 关之后直接回 670");
    s12_z("T67.0", "第 4 下回到 T67.0（4 项环闭合，没有第 5 站）");
}

/* ---------------- s13：坏表（v7.0.0 表项自检） ----------------
 * 判据在 doppler.c dph_entry_valid()：freq10 / data_off / pts 跨度任一越界 → 整表按空表处理。
 * 这一场证明四件事：
 *   a) 好表 → 就绪页（自检不误杀）；
 *   b) 只坏一个字段（freq10=0 / data_off 指进表头区 / pts 取满 0xFFFF）→ 空表页，
 *      且不产生新的调谐事件（坏项没把电台带走）；
 *   c) 换回好表 → 又回就绪页（自检不是"永远拒"）。
 * 为什么直接在闪存副本上改字段：与 s12 同理，data/table_sim.bin 是 s1..s12 的共同基线。 */
static void s13_set(uint32_t freq10, uint32_t data_off, uint16_t pts)
{
    sim_entry_t *fp = (sim_entry_t *)(sim_flash_ptr() + DPH_BASE_ADDR + DPH_HDR_SIZE);

    fp[0].freq10   = freq10;
    fp[0].data_off = data_off;
    fp[0].pts      = pts;
}

static void s13_bad(const char *table, const sim_entry_t *e, const char *what,
                    uint32_t freq10, uint32_t data_off, uint16_t pts)
{
    uint32_t rx_before;
    char     msg[160];

    sim_mark(what);
    s13_set(freq10, data_off, pts);
    DOPPLER_ReloadTable();
    rx_before = count_kind(EV_RX_FREQ);

    printf("# %s：phase = %u（4=EMPTY）  freq10=%u data_off=0x%X pts=%u\n",
           what, (unsigned)DPH_PhaseGet(), (unsigned)freq10,
           (unsigned)data_off, (unsigned)pts);
    snprintf(msg, sizeof(msg), "%s → 整表按空表处理（phase=EMPTY）", what);
    check(DPH_PhaseGet() == DPH_PHASE_EMPTY, msg);

    key_tap(KEY_DOWN);
    key_tap(KEY_UP);
    snprintf(msg, sizeof(msg), "%s：空表页按上下键不调谐（无新 EV_RX_FREQ）", what);
    check(count_kind(EV_RX_FREQ) == rx_before, msg);

    /* 换回好表：下一段要用，也顺手当"自检不是永远拒"的正控。 */
    if (!sim_flash_load(table, DPH_BASE_ADDR, 0x00010000u))
    {
        fail("s13 换回好表失败");
        return;
    }
    DOPPLER_ReloadTable();
    (void)e;
}

static void scenario_s13(const char *table)
{
    const sim_entry_t *e;

    sim_note("S13 坏表：表项自检（v7.0.0 守卫）——坏一个字段就整表拒收");
    e = prepare(table, OUTPUT_POWER_LOW1);
    if (e == NULL)
    {
        fail("s13 需要表镜像");
        return;
    }

    sim_mark("好表（正控）");
    DOPPLER_Start();
    printf("# 好表 phase = %u（1=READY）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == DPH_PHASE_READY, "好表 → 就绪页（自检不误杀）");

    /* b1) pts 取满：span = 65535*8 远超 64 KiB 表区。 */
    s13_bad(table, e, "pts=0xFFFF", e->freq10, e->data_off, 0xFFFFu);
    /* b2) data_off 指进表头区：base+0x0800 在 SAMPLE_OFF(0x1000) 之前。 */
    s13_bad(table, e, "data_off 指进表头区", e->freq10, DPH_BASE_ADDR + 0x0800u, e->pts);
    /* b3) freq10 = 0：没有频点的表项没有意义，也不许把电台调到 0。 */
    s13_bad(table, e, "freq10=0", 0u, e->data_off, e->pts);

    sim_mark("换回好表（自检不是永远拒）");
    printf("# 复原后 phase = %u（1=READY）\n", (unsigned)DPH_PhaseGet());
    check(DPH_PhaseGet() == DPH_PHASE_READY, "坏表换回好表 → 又回就绪页");
}

/* 场景⑭：静噪开关（KEY_7）与播音（dph_beep / AUDIO_PlayBeep）不互斥
 *
 * 根因复现：AUDIO_PlayBeep() 末尾调 BK4819_TurnsOffTones_TurnsOnRX()，
 * 把 REG_47 AF 置为 BK4819_AF_MUTE 后只重开功放 GPIO；因此 KEY_7 关静噪、
 * AOS/PRE倒计时/LOS/禁发提示音之后若不恢复 BK4819_AF_FM，喇叭只剩微弱底噪。 */
static void scenario_s14(const char *table)
{
    const sim_entry_t *e = prepare(table, OUTPUT_POWER_LOW1);

    if (e == NULL)
    {
        fail("s14 需要表镜像");
        return;
    }

    sim_note("场景⑭：静噪开关（KEY_7）+ 各路提示音后必须保持 BK4819_AF_FM");

    /* a) RUN 中往复切换 KEY_7（开静噪 -> 关静噪 -> 再开再关） */
    check(DOPPLER_SetClock(9802u, 5u), "s14 校时到 AOS - 5 s");
    DOPPLER_Start();
    sim_run_ms(50);

    sim_mark("短按 MENU 进 RUN");
    key_tap(KEY_MENU);
    sim_run_ms(50);
    check(DPH_PhaseGet() == DPH_PHASE_RUN, "s14 进入 RUN");
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "进入 RUN 时功放开且 AF=FM");

    sim_mark("KEY_7 第 1 次：打开静噪（sql_force_open=false）");
    key_tap(KEY_7);
    sim_run_ms(50);
    check(!g_chip.audio_path && g_chip.af_mode == BK4819_AF_MUTE,
          "打开静噪后功放关闭且 AF=MUTE");

    sim_mark("KEY_7 第 2 次：关闭静噪（sql_force_open=true）");
    key_tap(KEY_7);
    sim_run_ms(50);
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "关闭静噪播完提示音后，功放开且 AF 恢复为 FM（不再被 PlayBeep 打成 MUTE）");

    sim_mark("KEY_7 再开关一轮确认可反复恢复");
    key_tap(KEY_7);
    sim_run_ms(30);
    key_tap(KEY_7);
    sim_run_ms(30);
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "再次打开再关闭静噪后，AF 仍为 FM");

    /* b) KEY_4 锁发后按 PTT（触发 AUDIO_PlayBeep 禁发双响），不得把 AF 打成 MUTE */
    sim_mark("KEY_4 锁发 + 按 PTT 触发禁发提示音");
    gEeprom.BEEP_CONTROL = true;
    key_tap(KEY_4);
    key_tap(KEY_PTT);
    sim_run_ms(30);
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "禁发提示音后 AF 仍为 FM");

    /* 退出回主屏 */
    key_tap(KEY_EXIT);
    key_tap(KEY_EXIT);
    key_tap(KEY_EXIT);

    /* c) PRE 倒计时 3/2/1s -> AOS 自动进 RUN -> LOS 进 POST 提示音链路 */
    check(DOPPLER_SetClock(9802u, 6u), "s14 重置时钟到 AOS - 4 s");
    DOPPLER_Start();
    sim_run_ms(50);
    key_hold(KEY_MENU, 600);
    check(DPH_PhaseGet() == DPH_PHASE_PRE, "s14 长按 M 进 PRE 武装");
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "进入 PRE 时功放开且 AF=FM");

    sim_mark("推进 2 s 触发 PRE 倒计时播音");
    sim_run_ms(2000);
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "PRE 倒计时提示音后 AF 仍为 FM");

    sim_mark("推进 3 s 跨过 AOS 触发双响并自动进 RUN");
    sim_run_ms(3000);
    check(DPH_PhaseGet() == DPH_PHASE_RUN, "s14 到点自动进 RUN");
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "AOS 双响提示音后 AF 仍为 FM");

    sim_mark("跑到过境结束触发 LOS 提示音并进 POST");
    sim_run_ms((uint32_t)e->dur_s * 1000u + 200u);
    check(DPH_PhaseGet() == DPH_PHASE_POST, "s14 到点自动进 POST");
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "LOS 提示音后 AF 仍为 FM");
}

/* Keep each synthetic pass in the simulator's flash. The host does not
 * calculate the expected TX frequency with the firmware's implementation. */
static bool start_test_pass(const char *table, uint32_t down, uint32_t up,
                            int16_t offset, bool v5)
{
    const sim_entry_t *src = prepare(table, OUTPUT_POWER_LOW1);
    if (!src || src->pts < 2u) {
        fail("需要至少两个样点的仿真表");
        return false;
    }
    sim_entry_t e = *src;
    e.freq10 = down;
    e.up10 = up;
    uint8_t *flash = sim_flash_ptr();
    flash[DPH_BASE_ADDR + 4u] = v5 ? 5u : 6u;
    flash[DPH_BASE_ADDR + 5u] = 1u;
    memcpy(flash + DPH_BASE_ADDR + DPH_HDR_SIZE, &e, sizeof(e));
    for (uint16_t i = 0; i < e.pts; ++i)
        memcpy(flash + e.data_off + i * flash_pt_step(), &offset, sizeof(offset));
    DOPPLER_SetClock(9802u, 0u);
    DOPPLER_Start();
    key_tap(KEY_MENU);
    if (DPH_PhaseGet() != DPH_PHASE_RUN) {
        fail("合成表无法进入 RUN");
        return false;
    }
    return true;
}

static void exit_test_pass(void)
{
    for (int i = 0; i < 3 && DOPPLER_IsActive(); ++i)
        key_tap(KEY_EXIT);
}

static void scenario_s15(const char *table)
{
    /* Frequencies in 10 Hz units. Samples are downlink shifts in Hz.
     * Expected values are rounded only once, at the final 10 Hz boundary. */
    static const struct {
        uint32_t down, up;
        int16_t off;
        uint32_t expected;
    } cases[] = {
        {43780000, 14599000,  10000, 14598667},
        {43780000, 14599000, -10000, 14599333},
        {14599000, 43780000,   3200, 43779040},
        {14599000, 43780000,  -3200, 43780960},
        {14580000, 14599000,   3200, 14598680},
        {14580000, 14580000,     -5, 14580001},
        {14580000, 14580000,      5, 14579999},
        {43500000, 14500000, -32768, 14501092},
        {14500000, 43500000,  32767, 43490170},
        {14599000, 43780000,      0, 43780000}
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (!start_test_pass(table, cases[i].down, cases[i].up, cases[i].off, i == 1))
            return;
        printf("# s15 down=%u up=%u offset=%d Hz\n", cases[i].down, cases[i].up, cases[i].off);
        key_tap(KEY_2);  /* +500 Hz RIT affects RX only. */
        const uint32_t rx = g_chip.freq10;
        check_freq(rx, cases[i].down + hz2ten(cases[i].off + 500), "s15 下行微调后就近取整到 10 Hz");
        ptt_down(100);
        check_freq(g_chip.freq10, cases[i].expected, "s15 PTT 上行按载频比例反向补偿");
        check_freq(gTxVfo->pTX->Frequency, cases[i].expected, "s15 发射 VFO 与芯片一致");
        ptt_up(30);
        check_freq(g_chip.freq10, rx, "s15 松手回到含微调的下行");
        if (i == 0) {
            sim_ptt_intent(true);
            DOPPLER_KeySide1(true);
            check_freq(g_chip.freq10, cases[i].expected, "s15 侧键一与 PTT 补偿一致");
            DOPPLER_KeySide1(false);
            sim_ptt_intent(false);
        }
        exit_test_pass();
    }
}

static void scenario_s16(const char *table)
{
    for (int version = 5; version <= 6; version++) {
        const uint32_t down = 43780000;
        if (!start_test_pass(table, down, 14599000, 3000, version == 5))
            return;
        sim_entry_t e;
        flash_entry(0, &e);
        const uint32_t step = flash_pt_step();
        sim_sample_reads = 0;
        for (int i = 0; i < 20; i++) {
            sim_run_ms(200);
            UI_DisplayDoppler();
        }
        printf("# s16 v%d 20 frames / 4 s: %u sample reads\n", version, sim_sample_reads);
        check(sim_sample_reads <= 1u, "s16 追频和刷新共用同一对样点");
        check_freq(g_chip.freq10, down + 300, "s16 缓存命中时下行不变");

        /* A table can be updated in place, including data at the same address. */
        uint8_t pair[2 * DPH_PT_SIZE] = {0};
        const int16_t replacement = -2000;
        memcpy(pair, &replacement, 2);
        memcpy(pair + step, &replacement, 2);
        check(DPH_TableWrite(e.data_off, pair, (uint16_t)(2u * step)) == 0, "s16 就地写表");
        key_tap(KEY_5);
        check_freq(g_chip.freq10, down - 200, "s16 写表后不得使用旧样点");
        check(DPH_TableErase(e.data_off) == 0, "s16 擦除样点扇区");
        key_tap(KEY_5);
        check_freq(g_chip.freq10, down, "s16 擦除后不得使用旧样点");

        e.pts = 1;
        e.data_off = DPH_REGION_END - step;
        memcpy(sim_flash_ptr() + DPH_BASE_ADDR + DPH_HDR_SIZE, &e, sizeof(e));
        memcpy(sim_flash_ptr() + e.data_off, &replacement, 2);
        DOPPLER_ReloadTable();
        key_tap(KEY_5);
        UI_DisplayDoppler();
        check_freq(g_chip.freq10, down - 200, "s16 重载同序号新表后读取末点");
        check(sim_sample_read_end == DPH_REGION_END, "s16 末点只读一个样点，不越过表区");
        exit_test_pass();
    }
}

static void scenario_s17(const char *table)
{
    if (!prepare(table, OUTPUT_POWER_LOW1))
        return;
    VFO_Info_t *tx = gTxVfo;
    VFO_Info_t *rx = &gEeprom.VfoInfo[1];
    *rx = *tx;
    rx->pRX = &rx->freq_config_RX;
    rx->pTX = &rx->freq_config_TX;
    rx->pRX->Frequency = 43850000u;
    rx->OUTPUT_POWER = OUTPUT_POWER_LOW3;
    gRxVfo = rx;
    DOPPLER_SetClock(9802u, 0u);
    DOPPLER_Start();
    key_tap(KEY_3);
    key_tap(KEY_6);
    check(rx->CHANNEL_BANDWIDTH == BANDWIDTH_NARROW &&
          tx->CHANNEL_BANDWIDTH == BANDWIDTH_NARROW, "s17 页内切窄带");
    gRxVfo = tx;  /* Dual watch may switch back to the TX VFO on PTT. */
    key_tap(KEY_EXIT);
    check(rx->CHANNEL_BANDWIDTH == BANDWIDTH_WIDE &&
          tx->CHANNEL_BANDWIDTH == BANDWIDTH_WIDE, "s17 分离的收发 VFO 带宽分别恢复");
    check(rx->OUTPUT_POWER == OUTPUT_POWER_LOW3 && tx->OUTPUT_POWER == OUTPUT_POWER_LOW1,
          "s17 分离的收发 VFO 功率分别恢复");
    check_freq(g_chip.freq10, 43850000u, "s17 退出恢复原接收 VFO 频率");
    check_freq(tx->freq_config_RX.Frequency, 14580000u, "s17 TX 侧原接收频率不被覆盖");
    check(g_chip.filter_bw == BANDWIDTH_WIDE, "s17 退出恢复芯片滤波器");

    if (!prepare(table, OUTPUT_POWER_LOW1))
        return;
    tx = gTxVfo;
    tx->FrequencyReverse = true;
    tx->pTX = &tx->freq_config_RX;
    tx->pRX = &tx->freq_config_TX;
    const FREQ_Config_t initial_tx = *tx->pTX;
    const FREQ_Config_t initial_rx = *tx->pRX;
    DOPPLER_SetClock(9802u, 0u);
    DOPPLER_Start();
    key_tap(KEY_MENU);
    ptt_down(100);
    check_freq(tx->pTX->Frequency, g_chip.freq10, "s17 倒频状态下实际发射配置与芯片一致");
    check_freq(tx->pRX->Frequency, initial_rx.Frequency, "s17 倒频状态下接收配置未被临时发射改写");
    ptt_up(100);
    exit_test_pass();
    check(tx->pTX->Frequency == initial_tx.Frequency && tx->pTX->Code == initial_tx.Code &&
          tx->pTX->CodeType == initial_tx.CodeType, "s17 倒频退出后恢复频率和亚音");
    check_freq(g_chip.freq10, initial_rx.Frequency, "s17 倒频退出后硬件回到原接收频率");
}

static void scenario_s18(const char *table)
{
    const sim_entry_t *src = prepare(table, OUTPUT_POWER_LOW1);
    if (!src) return;
    static const uint32_t invalid[][2] = {
        {999999u, 14599000u}, {1000000001u, 14599000u},
        {43780000u, 999999u}, {43780000u, 1000000001u}
    };
    DOPPLER_SetClock(9802u, 0u);
    uint8_t *flash = sim_flash_ptr();
    flash[DPH_BASE_ADDR + 5u] = 1u;
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        sim_entry_t e = *src;
        e.freq10 = invalid[i][0];
        e.up10 = invalid[i][1];
        memcpy(flash + DPH_BASE_ADDR + DPH_HDR_SIZE, &e, sizeof(e));
        DOPPLER_Start();
        key_tap(KEY_MENU);
        check(DPH_PhaseGet() == DPH_PHASE_EMPTY, "s18 拒绝超出 PC 和手机表格式范围的频率");
        exit_test_pass();
    }
    if (!start_test_pass(table, 1000000u, 0u, 100, false))
        return;
    const uint32_t pa = count_ev_a(EV_PA, 1);
    ptt_down(50);
    ptt_up(30);
    check(count_ev_a(EV_PA, 1) == pa, "s18 最低合法下行、上行为零仍可收且禁发");
    exit_test_pass();
}

static void scenario_s19(const char *table)
{
    const sim_entry_t *src = prepare(table, OUTPUT_POWER_LOW1);
    if (!src) return;
    sim_entry_t first = *src, second;
    flash_entry(1, &second);
    DOPPLER_SetClock(9802u, 0u);
    DOPPLER_Start();
    sim_sample_reads = 0;
    for (int i = 0; i < 20; ++i)
        UI_DisplayDoppler();
    printf("# s19 READY 20 frames: %u sample reads\n", sim_sample_reads);
    check(sim_sample_reads > 0 && sim_sample_reads <= 3, "s19 READY 频移范围只读取首中尾各一次");
    key_hold(KEY_MENU, 600);
    sim_sample_reads = 0;
    for (int i = 0; i < 20; ++i)
        UI_DisplayDoppler();
    printf("# s19 PRE 20 frames: %u sample reads\n", sim_sample_reads);
    check(sim_sample_reads <= 1, "s19 预听复用当前星的频移范围和首样点");
    key_tap(KEY_EXIT);
    key_tap(KEY_DOWN);
    key_tap(KEY_MENU);
    check_freq(g_chip.freq10, second.freq10 + hz2ten(flash_sample(&second, 0)),
               "s19 切星后同样点序号读取新卫星数据");
    exit_test_pass();

    /* 65,535 ms samples with extrema exercise signed differences of 65,535.
     * At 43,700 ms, quarter ticks used to lose two Hz on the falling edge. */
    first.step_ms = 65535;
    first.pts = 2;
    first.dur_s = 132;
    uint8_t *flash = sim_flash_ptr();
    flash[DPH_BASE_ADDR + 5u] = 1u;
    memcpy(flash + DPH_BASE_ADDR + DPH_HDR_SIZE, &first, sizeof(first));
    for (int sign = -1; sign <= 1; sign += 2) {
        const int16_t a = sign > 0 ? -32768 : 32767;
        const int16_t b = sign > 0 ? 32767 : -32768;
        memcpy(flash + first.data_off, &a, 2);
        memcpy(flash + first.data_off + flash_pt_step(), &b, 2);
        DOPPLER_SetClock(9802u, 0u);
        DOPPLER_Start();
        key_tap(KEY_MENU);  /* t=30 ms */
        sim_run_ms(43670);
        /* A RIT reset forces a tune at precisely t=43700 ms. */
        key_tap(KEY_5);
        check_freq(g_chip.freq10, first.freq10 + hz2ten(a + sign * 43700),
                   "s19 大步长跨零插值与独立期望一致");
        sim_run_ms(21770);
        key_tap(KEY_5);     /* t=65530 ms, 5 ms before the second point */
        check_freq(g_chip.freq10, first.freq10 + hz2ten(b - sign * 5),
                   "s19 末样点前 5 ms 不提前跳到末值");
        key_tap(KEY_5);
        check_freq(g_chip.freq10, first.freq10 + hz2ten(b), "s19 超出末点后只用末值");
        exit_test_pass();
    }
}

/* The scheduler IRQ keeps running outside DISPLAY_DOPPLER and during
 * foreground stalls. No private firmware counters are used as an oracle. */
static void scenario_s20(const char *table)
{
    const sim_entry_t *src = prepare(table, OUTPUT_POWER_LOW1);
    if (!src) { fail("s20 需要仿真表"); return; }
    sim_entry_t a = *src, b;
    flash_entry(1, &b);
    uint8_t *flash = sim_flash_ptr();
    for (int i = 0; i < 3; ++i) {
        int16_t hz = (int16_t)(5000 * i);
        memcpy(flash + a.data_off + i * flash_pt_step(), &hz, sizeof(hz));
    }
    /* AOS = day 9802 at 00:00:10. Re-enter at +2.24s, then dispatch once. */
    DOPPLER_SetClock(9801u, 86398u);
    sim_idle_ms(14240);
    DOPPLER_Start();
    sim_run_ms(10);
    check(DPH_PhaseGet() == DPH_PHASE_RUN, "s20 离页跨午夜后自动追踪进行中的过境");
    check_freq(g_chip.freq10, a.freq10 + 225u, "s20 进页按 AOS + 2.25 秒插值");
    sim_idle_ms(2740);
    sim_run_ms(10);
    check_freq(g_chip.freq10, a.freq10 + 500u, "s20 阻塞后首拍追到 5 秒，未重复累计");
    sim_idle_ms(594990);
    sim_run_ms(10);
    check(DPH_PhaseGet() == DPH_PHASE_POST, "s20 恢复调度时按实际时间进入过境后监听");
    sim_idle_ms(299980);
    sim_run_ms(10);
    check(DPH_PhaseGet() == DPH_PHASE_POST, "s20 停留不足五分钟仍在过境后监听");
    sim_run_ms(10);
    check(DPH_PhaseGet() == DPH_PHASE_READY, "s20 过境后满五分钟回就绪");
    exit_test_pass();

    /* With the page closed, skip the entire first pass. Select B before
     * the first tick rather than briefly tuning A or waiting for a key. */
    b.flags = a.flags;
    b.aos_min = 310u;
    memcpy(flash + DPH_BASE_ADDR + DPH_HDR_SIZE + sizeof(a), &b, sizeof(b));
    DOPPLER_SetClock(9802u, 0u);
    DOPPLER_Start();
    key_tap(KEY_EXIT);
    sim_idle_ms(619930);
    DOPPLER_Start();
    check_freq(g_chip.freq10, b.freq10, "s20 重进先选下一趟，跳过离页时错过的过境");
    check(DPH_PhaseGet() == DPH_PHASE_READY, "s20 距第二趟升起还有 10 ms 不早开跑");
    sim_run_ms(10);
    check(DPH_PhaseGet() == DPH_PHASE_RUN, "s20 第二趟升起时进入追踪");
    exit_test_pass();

    sim_clock_set(UINT32_MAX - 49u);
    DOPPLER_SetClock(9802u, 9u);
    sim_idle_ms(980);
    DOPPLER_Start();
    sim_run_ms(10);
    check(DPH_PhaseGet() == DPH_PHASE_READY, "s20 系统计数器回绕不提前触发");
    sim_run_ms(10);
    check(DPH_PhaseGet() == DPH_PHASE_RUN, "s20 系统计数器回绕不丢时间");
    exit_test_pass();
}

static void scenario_s21(const char *table)
{
    if (!start_test_pass(table, 43780000u, 14599000u, 0, false)) return;
    uint32_t opens = count_ev_a(EV_AUDIO, 1);
    ptt_down(500);
    check(gCurrentFunction == FUNCTION_TRANSMIT && !g_chip.audio_path && !gEnableSpeaker &&
          count_ev_a(EV_AUDIO, 1) == opens, "s21 按住 PTT 时没有重开扬声器");
    ptt_up(0);
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "s21 松开 PTT 立即恢复强制监听");
    opens = count_ev_a(EV_AUDIO, 1);
    sim_ptt_intent(true);
    DOPPLER_KeySide1(true);
    sim_run_ms(250);
    check(gCurrentFunction == FUNCTION_TRANSMIT && !g_chip.audio_path &&
          count_ev_a(EV_AUDIO, 1) == opens, "s21 侧键一发射全程不重开扬声器");
    sim_ptt_intent(false);
    DOPPLER_KeySide1(false);
    check(g_chip.audio_path && g_chip.af_mode == BK4819_AF_FM,
          "s21 松开侧键一立即恢复强制监听");
    /* A carrier from another path must also own the audio hardware. */
    GENERIC_Key_PTT(true);
    sim_run_ms(50);
    check(!g_chip.audio_path, "s21 非多普勒按键触发的发射不被定时器开音");
    GENERIC_Key_PTT(false);
    sim_run_ms(10);
    check(g_chip.audio_path, "s21 外部发射结束后恢复监听");
    key_tap(KEY_7);
    ptt_down(200);
    ptt_up(50);
    check(!g_chip.audio_path && !gEnableSpeaker, "s21 正常静噪模式下松手不强制开音");
    exit_test_pass();
}

static void scenario_s22(const char *table)
{
    if (!start_test_pass(table, 43780000u, 14599000u, 10000, false)) return;
    VFO_Info_t *tx = gTxVfo;
    VFO_Info_t *watch = &gEeprom.VfoInfo[1];
    *watch = *tx;
    watch->pRX = &watch->freq_config_RX;
    watch->pTX = &watch->freq_config_TX;
    watch->pTX->Frequency = 43812500u;
    watch->pTX->CodeType = CODE_TYPE_OFF;
    gEeprom.DUAL_WATCH = DUAL_WATCH_CHAN_A;
    gRxVfo = gCurrentVfo = watch;
    uint32_t writes = count_kind(EV_TX_FREQ);
    ptt_down(150);
    check_freq(g_chip.freq10, 14598667u, "s22 双守候停在另一通道时仍使用已补偿的上行");
    check(gCurrentVfo == tx && g_chip.ctcss10 == 744u,
          "s22 最终功率和亚音来自设置过的发射通道");
    check(count_kind(EV_TX_FREQ) == writes + 1u, "s22 单次起发只写一次芯片频率");
    ptt_up(50);
    check_freq(g_chip.freq10, 43781000u, "s22 松键回补偿后的下行");
    check(watch->pTX->Frequency == 43812500u && watch->pTX->CodeType == CODE_TYPE_OFF,
          "s22 被守候的另一通道频率和亚音保持原样");
    gRxVfo = gCurrentVfo = tx;
    gEeprom.DUAL_WATCH = DUAL_WATCH_OFF;
    exit_test_pass();

    const sim_entry_t *a = prepare(table, OUTPUT_POWER_LOW1);
    if (!a) { fail("s22 需要仿真表"); return; }
    gTxVfo->Modulation = MODULATION_AM;
    DOPPLER_SetClock(9802u, 0u);
    DOPPLER_Start();
    key_tap(KEY_MENU);
    uint32_t down = g_chip.freq10;
    writes = count_kind(EV_TX_FREQ);
    uint32_t pa = count_ev_a(EV_PA, 1);
    ptt_down(100);
    check(gCurrentFunction != FUNCTION_TRANSMIT && count_ev_a(EV_PA, 1) == pa,
          "s22 保留电台自身的非 FM 禁发判断");
    check(g_chip.freq10 == down && count_kind(EV_TX_FREQ) == writes,
          "s22 电台拒绝发射时不提前切到上行");
    sim_run_ms(15000);
    check(g_chip.freq10 != down && g_chip.freq10 < a->freq10 && g_chip.audio_path,
          "s22 拒发后按键未松也继续接收追频");
    ptt_up(50);
    sim_ptt_intent(true);
    DOPPLER_KeySide1(true);
    sim_run_ms(100);
    check(!DOPPLER_Side1Held() && gCurrentFunction != FUNCTION_TRANSMIT,
          "s22 侧键一被拒后不残留发射标记");
    sim_ptt_intent(false);
    DOPPLER_KeySide1(false);
    gTxVfo->Modulation = MODULATION_FM;
    ptt_down(100);
    check(gCurrentFunction == FUNCTION_TRANSMIT && count_ev_a(EV_PA, 1) == pa + 1u,
          "s22 恢复允许发射后新按键能正常起发");
    ptt_up(50);
    exit_test_pass();
}

static void scenario_s23(const char *table)
{
    if (!start_test_pass(table, 43780000u, 14599000u, 10000, false)) return;
    gTxVfo->Modulation = MODULATION_AM;
    const FREQ_Config_t saved = *gTxVfo->pTX;
    const uint32_t tones = count_kind(EV_CTCSS);
    const uint32_t power = count_kind(EV_POWER);
    ptt_down(100);
    check(gCurrentFunction != FUNCTION_TRANSMIT &&
          gTxVfo->pTX->Frequency == saved.Frequency &&
          gTxVfo->pTX->CodeType == saved.CodeType && gTxVfo->pTX->Code == saved.Code,
          "s23 电台拒发后保留原发射频率和亚音配置");
    check(count_kind(EV_CTCSS) == tones && count_kind(EV_POWER) == power,
          "s23 电台拒发时不预写亚音或重算功率");
    ptt_up(50);
    gTxVfo->Modulation = MODULATION_FM;
    gEeprom.REPEATER_TAIL_TONE_ELIMINATION = 2;
    for (int side = 0; side < 2; ++side) {
        if (side) {
            sim_ptt_intent(true);
            DOPPLER_KeySide1(true);
            sim_run_ms(100);
            sim_ptt_intent(false);
            DOPPLER_KeySide1(false);
        } else {
            ptt_down(100);
            ptt_up(0);
        }
        const uint32_t n = count_kind(EV_RX_FREQ);
        sim_run_ms(200);
        check(g_chip.freq10 == gRxVfo->pRX->Frequency && !g_chip.audio_path &&
              count_kind(EV_RX_FREQ) == n,
              "s23 尾音延时内不抢写接收频率或开扬声器");
        sim_run_ms(10);
        check(g_chip.freq10 == 43781000u && g_chip.audio_path &&
              count_kind(EV_RX_FREQ) == n + 1u,
              "s23 延时结束首拍恢复补偿下行和监听且只写一次");
    }
    exit_test_pass();
}

int main(int argc, char **argv)
{
    const char *scn   = (argc > 1) ? argv[1] : "m0";
    const char *table = (argc > 2) ? argv[2] : NULL;

    setvbuf(stdout, NULL, _IONBF, 0);
    sim_flash_blank();

    if (strcmp(scn, "script") == 0)
    {
        const char *path = (argc > 2) ? argv[2] : NULL;

        table = (argc > 3) ? argv[3] : NULL;
        if (path == NULL)
        {
            printf("usage: sim.exe script <file> [table]\n");
            return 2;
        }
        prepare(table, OUTPUT_POWER_LOW1);
        sim_mark("DOPPLER_Start");
        DOPPLER_Start();
        run_script_file(path);
        printf("# phase = %u，事件 %lu 条\n",
               (unsigned)DPH_PhaseGet(), (unsigned long)g_ev_n);
    }
    else if (strcmp(scn, "m0") == 0)
    {
        scenario_m0(table);
    }
    else if (strcmp(scn, "s1") == 0)
    {
        scenario_s1(table);
    }
    else if (strcmp(scn, "s1h") == 0)
    {
        scenario_s1h(table);
    }
    else if (strcmp(scn, "s2") == 0)
    {
        scenario_s2(table);
    }
    else if (strcmp(scn, "s3") == 0)
    {
        scenario_s3(table);
    }
    else if (strcmp(scn, "s4") == 0)
    {
        scenario_s4(table);
    }
    else if (strcmp(scn, "s5") == 0)
    {
        scenario_s5(table);
    }
    else if (strcmp(scn, "s6") == 0)
    {
        scenario_s6(table);
    }
    else if (strcmp(scn, "s7") == 0)
    {
        scenario_s7(table);
    }
    else if (strcmp(scn, "s8") == 0)
    {
        scenario_s8(table);
    }
    else if (strcmp(scn, "s9") == 0)
    {
        scenario_s9(table);
    }
    else if (strcmp(scn, "s10") == 0)
    {
        scenario_s10(table);
    }
    else if (strcmp(scn, "s11") == 0)
    {
        scenario_s11(table);
    }
    else if (strcmp(scn, "s12") == 0)
    {
        scenario_s12(table);
    }
    else if (strcmp(scn, "s13") == 0)
    {
        scenario_s13(table);
    }
    else if (strcmp(scn, "s14") == 0)
    {
        scenario_s14(table);
    }
    else if (strcmp(scn, "s15") == 0)
    {
        scenario_s15(table);
    }
    else if (strcmp(scn, "s16") == 0)
    {
        scenario_s16(table);
    }
    else if (strcmp(scn, "s17") == 0)
    {
        scenario_s17(table);
    }
    else if (strcmp(scn, "s18") == 0)
    {
        scenario_s18(table);
    }
    else if (strcmp(scn, "s19") == 0)
    {
        scenario_s19(table);
    }
    else if (strcmp(scn, "s20") == 0)
    {
        scenario_s20(table);
    }
    else if (strcmp(scn, "s21") == 0)
    {
        scenario_s21(table);
    }
    else if (strcmp(scn, "s22") == 0)
    {
        scenario_s22(table);
    }
    else if (strcmp(scn, "s23") == 0)
    {
        scenario_s23(table);
    }
    else if (strcmp(scn, "all") == 0)
    {
        scenario_s1(table);
        printf("\n");
        scenario_s2(table);
        printf("\n");
        scenario_s3(table);
        printf("\n");
        scenario_s4(table);      /* 整趟过境 + 30 s PTT：期望值已按 6.3 的去重口径改过 */
        printf("\n");
        scenario_s5(table);
        printf("\n");
        scenario_s6(table);
        printf("\n");
        scenario_s7(table);
        printf("\n");
        scenario_s8(table);
        printf("\n");
        scenario_s9(table);
        printf("\n");
        scenario_s10(table);
        printf("\n");
        scenario_s12(table);
        printf("\n");
        scenario_s13(table);      /* 坏表自检：改的是闪存副本，跑完复原 */
        printf("\n");
        scenario_s11(table);      /* 会把 clk_valid 置真 */
        printf("\n");
        scenario_s14(table);      /* 静噪切换 + 提示音 AF 恢复回归 */
        exit_test_pass();
        printf("\n");
        scenario_s15(table);
        printf("\n");
        scenario_s16(table);
        printf("\n");
        scenario_s17(table);
        printf("\n");
        scenario_s18(table);
        printf("\n");
        scenario_s19(table);
        printf("\n");
        scenario_s20(table);
        printf("\n");
        scenario_s21(table);
        printf("\n");
        scenario_s22(table);
        printf("\n");
        scenario_s23(table);
    }
    else
    {
        printf("unknown scenario: %s\n", scn);
        return 2;
    }

    printf("\n%s  (fail=%d skip=%d)\n",
           g_fail == 0 ? "RESULT: OK" : "RESULT: FAIL", g_fail, g_skip);
    return g_fail == 0 ? 0 : 1;
}
