#include <stddef.h>   /* offsetof：校准记录 CRC 只覆盖 crc 之前的字段 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "app/doppler.h"
#include "app/doppler_layout.h"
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
#include "driver/bk4819-regs.h"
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
#include "apps/app_overlay.h"        /* APP_SLOT_BASE / APP_SLOT_COUNT，只为下面的断言 */
#include "driver/mb_flash.h"         /* MB_SONIC_RESERVE_BASE */

/* ---- 外部 flash 的地盘边界：编译期钉住，不留到运行时踩 -------------
 * 这五条断言是"表区只占自己那一块"的全部保证。原来 DPH_BASE_ADDR /
 * DPH_REGION_SIZE 是手抄的字面量，注释里说"past the 48 overlay-app slots"，
 * 但没有任何东西保证它还是对的；而上界曾经声明到 0x1FF000，越进 Sonic 4K
 * 保留区 132 KiB —— PC 工具与 App 的**擦除**上限都是"表区大小/4KiB"，从同
 * 一个数推导，所以那是实打实会擦掉的，擦除不可恢复。
 *
 * 现在表区锚在 48 个 app 槽声明的末尾（0x162000 = APP_SLOT_BASE(APP_SLOT_COUNT)），
 * 下界同时用等号和不等式两道：等号说明"就是紧跟着 app 槽"，不等式保证以后
 * 有人把 APP_SLOT_COUNT 改大时编译立刻失败、而不是让表区悄悄压进 app 槽。
 * 上界压在汉化包字库起点（DPH_CN_ASSET_BASE = 0x180000）下面，中间还留着
 * 56 KiB（0x172000..0x180000，汉化整片实测 0/122,880 个非 FF 字节），所以
 * 即使 DPH_REGION_SIZE 写错一个数量级，一次擦除计划也够不到别人的数据。 */
_Static_assert(DPH_BASE_ADDR >= APP_SLOT_BASE(APP_SLOT_COUNT),
               "Doppler table must start after the overlay-app slots; "
               "if APP_SLOT_COUNT changed, re-plan the external flash map");
_Static_assert(DPH_BASE_ADDR % PY25Q16_SECTOR_SIZE == 0u,
               "Doppler table base must be sector aligned: every erase plan "
               "walks whole sectors from this address");
_Static_assert(DPH_REGION_SIZE % PY25Q16_SECTOR_SIZE == 0u,
               "Doppler table region must be a whole number of sectors");
_Static_assert(DPH_SAMPLE_OFF % PY25Q16_SECTOR_SIZE == 0u,
               "the header area must be a whole number of sectors so the "
               "sample start never straddles an erase block");
_Static_assert(DPH_SAMPLE_OFF < DPH_REGION_SIZE,
               "the sample area has to start inside the region");
_Static_assert(DPH_REGION_END <= DPH_CN_ASSET_BASE,
               "Doppler table region would reach the Chinese-localisation font "
               "block at DPH_CN_ASSET_BASE; shrink DPH_REGION_SIZE (PC/App "
               "derive their erase span from it, and 0x180000 is not ours)");
_Static_assert(DPH_REGION_END <= MB_SONIC_RESERVE_BASE,
               "Doppler table region would reach the Sonic 4K interop reserve; "
               "shrink DPH_REGION_SIZE (the erase span on PC/App derives from it)");
/* 容量：拆成两条结构性断言，而不是拿"最坏情况"去钉死一次能写几趟。
 *
 * FIX(CAP-BY-BYTES): 原来这里断言"DPH_PASS_MAX 条满长过境（1,500 s @5 s
 * 栅格，301 个点）都塞得进表区"，于是 DPH_PASS_MAX 被这条最坏情况反推成
 * 30 —— 而 10 s 栅格下一条只有 946 B，30 条才 32,492 B，64 KiB 表区一半
 * 白扔。条数上限从来不该由"最坏步长"决定。
 *
 * 现在钉两件不该被改坏的事：
 *   1. 条目区必须**正好**填满表头那一扇区（多一条就越界写进样点区）；
 *   2. 至少一趟满长过境要装得下（否则这套常量根本不可用）。
 * 至于"这张表几趟"，由写表方按真实字节算：PC 的 doppler_core.build_table
 * 与 App 的 PassCalc.build 在构表时就拒绝超过 DPH_REGION_SIZE 的表，固件
 * 侧 DPH_LoadTable 再按实际 count 与每条样点范围独立校验一遍。 */
_Static_assert(DPH_HDR_SIZE + (uint32_t)DPH_PASS_MAX * DPH_ENTRY_SIZE
                   == DPH_SAMPLE_OFF,
               "entries must exactly fill the header sector: "
               "DPH_HDR_SIZE + DPH_PASS_MAX*DPH_ENTRY_SIZE == DPH_SAMPLE_OFF");
_Static_assert(DPH_SAMPLE_OFF + DPH_ENTRY_SIZE +
                   (uint32_t)(DPH_DUR_S_MAX * 1000u / DPH_STEP_MS_MIN + 1u) * DPH_PT_SIZE
                   <= DPH_REGION_SIZE,
               "even one full-length pass no longer fits in DPH_REGION_SIZE: "
               "enlarge the region or lower DPH_DUR_S_MAX");

/* app.c 的发射收尾。gFlagEndTransmission 只有 APP_HandleEndTransmission()
 * 在读，而那只在"按键松开"时跑一次——10 ms 定时器里没人轮询它，所以光
 * 置位等于什么都没做，载波会一直按到操作员自己松手。 */
void APP_EndTransmission(void);
void APP_HandleEndTransmission(void);

typedef enum {
    DPH_OFF = 0,
    DPH_READY,
    DPH_RUN,
    DPH_DONE,
    DPH_EMPTY,
    DPH_EXT,      /* 第二套逻辑：手机推数据，电台只显示 + 发射 */
    /* 6/7 是预听与尾音。**只能往后追加**：0x076A 回包第 6 字节就是这个枚举
     * 的数值（DPH_PhaseGet），App 和 PC 都按数字理解，插在中间等于把
     * EMPTY/EXT 的编号改了，症状是手机把"没表"当成"手机推数据"。 */
    DPH_PRE,      /* 预听：静噪开着听卫星，多普勒定时器还没跑 */
    DPH_POST      /* 尾音：数组跑完了，停在最后一个样点上继续听 */
} dph_phase_t;

static dph_phase_t  phase;
static dph_header_t hdr;
static dph_entry_t  cur;
static char         name[17];
static uint8_t      sel;
static bool         table_ok;

static uint32_t     t0_10ms;
static uint32_t     last_freq;
static uint8_t      ui_div;

/* ---- 预听 / 尾音两相位的两个数 --------------------------------------
 * hold_off：这一页现在停在**偏离标称频率多少 Hz**。预听进来是数组第一个样点
 * （AOS 那一刻的偏移），尾音进来是最后一个样点（LOS），▲▼ 在它上面累加手动
 * 微调。屏幕上 $O 报的就是它 —— 不许再出现"芯片在这儿、数字在那儿"。
 * 它是带符号的 int32，因为一次过境的偏移本身就从 +跨到 −。 */
static int32_t      hold_off;

/* 预听/尾音里 ▲▼ 一格 = 100 Hz（单位是 10 Hz，所以是 10）。
 * 故意不跟 gRxVfo->StepFrequency：主界面那档最小也有 2.5 kHz，而折射尾巴上
 * 的残余信号距 LOS 频点通常只有几百 Hz，用信道步进去够它等于一脚踩过头。
 * 100 Hz 是 10 Hz 栅格的整数倍，落进芯片不会带来半个格子的量化误差。 */
#define DPH_TUNE_STEP10  10u
/* 手动微调最多允许偏离标称 ±50 kHz：超过这个数量级就不是"找卫星的尾巴"，
 * 而是把人带出这个频段了。真正的边界仍由 DPH_Freq10Ok（29–1300 MHz）把关。 */
#define DPH_HOLD_OFF_MAX 50000
/* 跟踪中 ▲▼ 一格的进度挪动（10 ms tick 计）。默认 1 s = 100 拍，
 * 运行中用数字键 1 在 1/2/5/10 s 之间循环（nudge_s），单位仍是秒。
 * 为什么可变：过境中段多普勒变化率约 250 Hz/s，1 s 一格很顺手；末段每秒只有
 * 几十 Hz，按一下错 1 s 就等于跳过好几分钟的信号；前端两分钟（折射尾巴、
 * 出星仰角低）则恨不得 10 s 一步。 */
#define DPH_NUDGE_TICKS  100u
static uint8_t      nudge_s;        /* 当前步进，秒；0 表示还没初始化 */

/* ---- SO-50 激活键（侧键一）-------------------------------------------
 * SO-50 的上行要一直带 74.4 Hz 亚音才把转发器打开，主控盯着这串亚音开门。
 * 侧键一在本页被拦下来当"按住即以 74.4 Hz 发射"用（见 DOPPLER_KeySide1）。
 * 进这一页时把两个发射配置的 CodeType/Code 原样存一份，松手还原 —— 这里
 * 存结构体字段而不是 DPH_SetTone(旧值)：旧值可能是 DCS，DPH_SetTone 只认
 * CTCSS 50 项，用它还原会把 DCS 变成"无亚音"。 */
static bool         so50_tx;
/* 这个载波是**侧键一自己**压下去的（PTT 当时并没有按着）。收尾时必须靠它
 * 区分两件事：「PTT 还按着，只把亚音换回操作员那颗」与「两个键都松了，
 * 载波必须收」。分不清就是真机报的那条：按一下侧键一，电台一直发着，
 * 按什么都关不掉（关不掉期间按数字键还能听见 DTMF 键音）。
 * 原来只看 ptt_down —— 而按下侧键一时 DPH_PttEvent 正好把 ptt_down 写成
 * true，于是松手那一刻永远走进"PTT 还按着"那一支，谁也不去关载波。 */
static bool         so50_own;
static uint8_t      so50_prev_type[2];
static uint8_t      so50_prev_code[2];
/* PTT 物理上还按着没有。两个键都等于"发射"，收尾时必须知道另一个是谁，
 * 否则松开一个就把另一个还在按着的载波放掉了。 */
static bool         ptt_down;

/* 前向声明：退页要能收尾侧键（DPH_Leave 定义在发射事件之前）。 */
static void DPH_So50Release(void);

/* 信息页（sub == 3）上一次真正重绘的"秒"（tick/100 的低 8 位）。存在的理由
 * 见 UI_DisplayDoppler 开头那段：LCD 与 BK4819 共用 SPI，信息页每秒都有数字
 * 在变，不加节流的话 RUN/EXT 相位下会按 100~200 ms 的节奏抢总线。只存低 8 位
 * 就够了 —— 判据是"这一秒画过没有"，256 s 回绕最多让某一帧提前/推迟 1 s。 */
static uint8_t      info_sec;

static uint8_t dph_prev[FRAME_LINES][LCD_WIDTH];
static uint8_t dph_prev_status[LCD_WIDTH];
static bool    dph_seeded;

static uint32_t     tune_count;

static bool         ext_ctrl;        /* App 通过 0x0602 直接控频中 */
/* The App has no way to announce its own death: it may be unplugged, killed
 * or frozen by the phone's power management in the middle of a pass. Every
 * retune it sends doubles as a heartbeat, so a silent App is detected here
 * and the PLL is handed back instead of being parked forever.
 * 时长只有一个真值：tick 循环里 `ext_ctrl_tick` 那句 500 tick（= 5 s）比较。
 * 以前这里还留着 DPH_EXT_TIMEOUT_TICKS 1500u（15 s），用它那个分支已删，
 * 常量本身却一直在那儿教下一个改代码的人抄错时长 —— 别再新增第二个常量。 */

/* 1 = 编译第二套逻辑页（手机推显示）；0 = 整段编掉，行为回到只有接管控频的那版。
 * 出问题时先烧 0 版确认机子活着，再烧 1 版定位新页。 */
#ifndef DPH_EXT_PAGE
#define DPH_EXT_PAGE 1
#endif
static uint32_t     ext_ctrl_tick;   /* last heartbeat / takeover, in 10 ms ticks */
/* D8：最后一次真数据帧（0x076C）的 tick。心跳（0x0602）只写寄存器，不能
 * 单独续命——否则"心跳还活着、推帧线程死了"这一种卡法会让 5 s 兜底永不响。 */
static uint32_t     ext_frame_tick;
/* Keep the APP badge visible for a few seconds after the handshake, and flash
 * LOCK when the operator presses a key the App has taken away. Both are
 * absolute tick stamps so they survive a wrap of the 10 ms counter. */
static uint32_t     ext_shown_until;
static uint32_t     ext_lock_until;
/* 表打不开的原因，空表页要照着说清楚，别再一律 NO DATA。 */
static uint8_t      dph_tbl_err;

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
static uint8_t      ext_flags;     /* bit0 数据有效 bit1 过境中
                                        * bit2 只收不发（SSTV 收听）：TX 那格
                                        * 显示 RX ONLY，PTT 按下去只响不发射 */
static char         ext_name[9];   /* 卫星名，最多 8 字符 */
/* 「这一帧是只收不发」的唯一判据。
 *
 * 以前屏幕用 ext_flags bit2、PTT 用 ext_tx10 == 0，两个来源。手机只要漏置
 * 一位就露馅，而且是两种相反的露馅：
 *   - 只发了 tx10=0、忘了 bit2 → 屏幕写 "TX ----"，按 PTT 却双响拒发；
 *   - 只置了 bit2、tx10 非 0    → 屏幕写 "RX ONLY"，一按 PTT 真的发射。
 * 两处都改用这个宏之后，显示和发射行为不可能再分叉：没有上行就一定是只收。
 */
#define DPH_EXT_RXONLY()  ((((ext_flags) & 0x04u) != 0u) || (ext_tx10 == 0u))
static bool         ext_have;      /* 收到过至少一帧 */
/* 一帧里真正有变化的量才置位。数值没动的心跳帧不重画。 */
static bool         ext_dirty;
/* 第二套逻辑页总开关。默认关闭：刷完机先跑和上一版完全一样的老行为，
 * 确认电台活着之后再发 0x076E=1 打开。这样万一新页有毛病，
 * 不会连带把整个固件弄死、连自检都答不上来。 */
static bool         ext_page_on;
static uint32_t     ext_done_until;/* DONE 页自动离页的截止 tick */
static bool         radio_saved;
static uint32_t     orig_freq;
static uint32_t     orig_tx;
static VFO_Info_t  *saved_vfo;
static VFO_Info_t  *saved_tx_vfo;
static VFO_Info_t  *saved_cur_vfo;
/* FIX(VFO-ISOLATE): 多普勒借的是一份**副本**，不是 gEeprom.VfoInfo[] 里的
 * 那个结构体。以前 DPH_Tune() 直接写 gRxVfo->pRX->Frequency，而 gRxVfo 就是
 * 操作员主信道的 VFO —— 于是主界面显示成卫星频率、RADIO_ConfigureChannel()
 * 又按信道数据把它刷回去、RADIO_SelectVfos() 再把指针拉走，三方互相踩。 */
static VFO_Info_t   dph_vfo;
static uint32_t     orig_tx2;
static uint8_t      orig_code_type;
static uint8_t      orig_code;
static uint8_t      orig_code_type2;  /* gTxVfo 自己那一组，可能和 gRxVfo 不同 */
static uint8_t      orig_code2;
static uint8_t      orig_squelch;
static uint16_t     orig_backlight;
static bool         orig_speaker;
/* FIX(KEYLOCK): 进页面时若操作员锁了键盘，这里必须解开（否则整页按键全被
 * 吞掉，看起来像死机）。但他本来是要锁的 —— 退出时得替他锁回去。 */
static bool         orig_key_lock;

/* Small read cache so a 100 ms retune costs at most one SPI read. */
#define DPH_WIN 16u
static int16_t  win[DPH_WIN];
static uint8_t  win_el[DPH_WIN];
static uint16_t win_rng[DPH_WIN];
static int8_t   win_rat[DPH_WIN];
static uint8_t  raw[DPH_WIN * DPH_PT_SIZE];
static uint16_t win_off;
static uint8_t  win_n;

static uint8_t  pt_step = DPH_PT_SIZE;
static int16_t  span_hz;                  /* total sweep of the pass  */

/* ---- wall clock -----------------------------------------------------
 * The SoC has no RTC and the crystal is only good to a few per cent, so the
 * time is anchored to a value the operator types in and projected forward
 * with the measured trim. It lives in RAM only: a power cycle clears it. */
static uint32_t clk_base;      /* seconds since local midnight       */
static uint32_t clk_tick0;     /* scheduler tick when clk_base was set */
static bool     clk_valid;
static uint16_t clk_days;     /* days since 2000-01-01 of the set clock */
static int32_t  clk_ppm;       /* measured trim, parts per million   */

/* ---- calibration ---------------------------------------------------- */
static bool     cal_run;
static uint32_t cal_tick0;
static uint32_t cal_real0;     /* real time typed when the run started */

/* ---- key entry ------------------------------------------------------ */
static uint8_t  edit_mode;     /* 0 none, 1 clock, 2 cal start, 3 cal end */
static uint8_t  edit_buf[10];
static uint8_t  edit_len;

/* ---- which screen is up --------------------------------------------- */
static uint8_t  sub;           /* 0 tracking, 1 clock, 2 calibrate, 3 info */

/* ---- timer start ---------------------------------------------------- */
static bool     auto_armed;
static bool     auto_prepped;  /* audio already opened ahead of AOS   */
static int8_t   auto_alert;    /* 0 none, 1 warned at 60 s, 2 at 10 s */

/* 短按 M 的"挂起"标记 —— 为什么短按不能当场执行，见 DOPPLER_ProcessKeys()
 * 里松手分支的那段注释：app.c 在去抖完成那一拍就派发 bKeyPressed/bKeyHeld
 * 都是 false 的短按，长按的 held 要到重复延迟之后才来。当场开跑会把 phase
 * 改成 RUN，长按分支的 (READY || PRE) 从此永不成立。 */
static bool     menu_tap_pending;
static uint32_t arm_refused_until;   /* 武装被拒后 2 s 内 $! 印 NO ARM */

/* ---- 频率算术的唯一入口 ---------------------------------------------
 *
 * 以前"这一刻该收多少 / 该发多少"这段算术散在五个地方各写了一遍
 * （RUN 的接收分支、RUN 的发射分支、$F、$Y、交还收尾）。每写一遍都要
 * 各自记住两件事：偏移是有符号的，单位是 Hz 换到 10 Hz。漏一个 unsigned
 * 字面量，负偏移就被折成 40 亿，屏幕上冒出 "4714.76447" 这种四位数频率，
 * 芯片同时被点到 47 GHz（靠 DPH_Tune 的范围校验才没真的射出去）。
 * 而且只有发射那一支写错过，所以平时看着一切正常，一按 PTT 就炸。
 *
 * 现在只允许下面这几个函数做这件事，别处一律调用它们。 */
static int32_t  DPH_Hz2Ten(int32_t hz);
static uint32_t DPH_Tx10WithOff(int32_t off_hz);
static void     DPH_RxShow(uint32_t freq10);
static void     DPH_TxStore(uint32_t freq10);
static bool     DPH_Freq10Ok(uint32_t freq10);
static FREQ_Config_t *DPH_TxCfgs(FREQ_Config_t *pair[2]);

/* ---- transmit ------------------------------------------------------- */
static uint8_t  tx_div;
static bool     tx_hold;
static bool     tx_refused;     /* 没有上行时拒绝发射，双响只响一次 */

/* 上一帧真正写进芯片的频率缓存。必须放在文件级、并且在每次接管时清零：
 * 用函数内 static 的话，第二次接管（换卫星，或者只是重新点了一次接管）时，
 * 如果第一帧的频率和上次最后那一帧一样，这里就认为"值没变、不用写"，芯片
 * 停在操作员自己的信道上，屏幕却写着卫星频率 —— 又是显示与实际不一致，
 * 而且只有等下一帧频率变了才会自己好。 */
static uint32_t ext_last_rx10;
/* 抄自星来固件（doppler.c:556-601）的"斜率外推"：手机 5 Hz 推帧，但系统一
 * 卡顿（锁屏过渡、GC、切后台）就会漏几帧，那几百毫秒里以前是**顶着最后一帧
 * 的旧频率**，在 59 Hz/s 的峰值段能差几十到上百 Hz。这里用相邻两帧的斜率
 * 外推补齐，闸门比他们严：外推上限 2 s、跨度必须在 [100, 5000] ms、相邻帧
 * 频差 > 100 kHz 直接视为换星不外推。 */
static uint32_t ext_prev_rx10;     /* 上一帧的接收频率（10 Hz 单位） */
static uint32_t ext_prev_tick;     /* 上一帧的到达时刻，用来算斜率 */
static uint32_t ext_ex_tick;       /* 上次外推写 PLL 的时刻（节流用） */
static uint32_t ext_last_txfreq;
static uint32_t ext_last_txtick;
static uint8_t  tx_grace;

/* 上行亚音（0x0774）。手机推的 0x076C 帧里没有亚音字段，所以接管期间
 * 发射用哪个亚音只有两个来源：手机显式发来的这一个，或者过境表里当前那
 * 条自己的 ctcss10。ext_tone_set 用来分清"手机发过、包括发 0 = 明确不要
 * 亚音"和"手机这一版还没有这条命令"。 */
static uint16_t ext_tone10;
static bool     ext_tone_set;

static int32_t DPH_Sample(uint16_t i);
static void    DPH_Pixel(uint8_t x, uint8_t y);
static void    DPH_StatusRule(void);
static uint32_t DPH_ClockSec(void);
static void    DPH_TxApply(int32_t off_hz);
static void    DPH_ToneApplyChip(void);

/* ------------------------------------------------------------------ */
/* external flash access                                              */
/* ------------------------------------------------------------------ */

bool DPH_TableRangeOk(uint32_t addr, uint32_t len)
{
    if (addr < DPH_BASE_ADDR)
        return false;
    if (len > DPH_REGION_SIZE)
        return false;
    if (addr - DPH_BASE_ADDR > DPH_REGION_SIZE - len)
        return false;
    return true;
}

/* FIX(DATA-TRUTH): 表读写不再只回"参数合法"，而是回真实结果。状态码直接
 * 就是 0x0761 / 0x0763 回包里的 Status 字段，App 侧不必再猜：
 *   0 = 成功（写入类还要求回读逐字节一致）
 *   1 = 参数越界 / 长度非法 / 扇区未对齐（与以前一致）
 *   2 = 芯片写入失败（等不到空闲，页可能整页丢失）
 *   3 = 回读不一致（命令发了、数据没落盘或落错）
 * 分工：1 是调用方的错，2/3 是硬件/时序的错 —— App 看到 3 该重试，看到 1 该
 * 改参数。以前全挤成 1，等于把两类问题对调了。 */
#define DPH_TBL_OK       0u
#define DPH_TBL_BADPARAM 1u
#define DPH_TBL_FLASH    2u
#define DPH_TBL_VERIFY   3u
/* 表头那一扇区既不是空白、也不是我们自己的 DPT1 —— 这块地已经有人住了。
 * 擦下去就是不可恢复地毁别人的数据，所以拒写而不是照写。 */
#define DPH_TBL_OCCUPIED 4u

#define DPH_TBL_VERIFY_CHUNK 32u

/* 一个扇区的三种身份。判据只有两条：有没有 DPT1 魔数、是不是全 0xFF。
 *   BLANK   —— 全 0xFF，这块地没人用过
 *   OURS    —— 表头扇区，前 4 字节是 DPT1
 *   FOREIGN —— 既不是空白也不是我们的表头
 * 数据扇区（样点）永远不可能是 OURS：它们没有魔数，只能靠"表头是不是我们的"
 * 来间接认亲。这个区分是下一个函数里那两行判断的全部依据。 */
typedef enum {
    DPH_SECTOR_BLANK = 0,
    DPH_SECTOR_OURS,
    DPH_SECTOR_FOREIGN,
} dph_sector_class_t;

static dph_sector_class_t DPH_ClassifySector(uint32_t addr)
{
    static uint8_t buf[DPH_TBL_VERIFY_CHUNK];
    uint32_t off;
    bool     ours;

    PY25Q16_ReadBufferPhysical(addr, buf, DPH_TBL_VERIFY_CHUNK);
    ours = (addr == DPH_BASE_ADDR) && (memcmp(buf, DPH_MAGIC, 4) == 0);

    for (off = 0u; off < PY25Q16_SECTOR_SIZE; off += DPH_TBL_VERIFY_CHUNK)
    {
        uint16_t i;

        if (off != 0u)
            PY25Q16_ReadBufferPhysical(addr + off, buf, DPH_TBL_VERIFY_CHUNK);
        for (i = 0u; i < (uint16_t)DPH_TBL_VERIFY_CHUNK; i++)
        {
            if (buf[i] != 0xFFu)
                return ours ? DPH_SECTOR_OURS : DPH_SECTOR_FOREIGN;
        }
    }
    return DPH_SECTOR_BLANK;
}

/* FIX(UNLOCK-CREDIT): 闸门规则不变，只多一条"用户显式解锁过"的旁路。
 * 额度只存在 RAM 里、掉电清零 —— 每次上电都要重新解锁一次，避免"解锁过一次
 * 就永久畅通"。表头扇区与数据扇区共用同一份额度：清 16 个扇区要发 16 次擦除，
 * 所以 DPH_UNLOCK_CREDITS 给到 64（4 倍余量，够把整块地擦两遍还有剩）。
 * 扣到 0 之后再遇 FOREIGN 就回到 DPH_TBL_OCCUPIED，行为与以前完全一样。 */
static uint8_t dph_unlock_credits = 0u;

void DPH_UnlockRegion(void)
{
    dph_unlock_credits = (uint8_t)DPH_UNLOCK_CREDITS;
}

uint8_t DPH_UnlockCredits(void)
{
    return dph_unlock_credits;
}

uint8_t DPH_TableErase(uint32_t addr)
{
    /* FIX(TX-GUARD): 擦除是 30~100 ms 的同步阻塞（芯片忙时更久），而 VCP 命令
     * 在 app.c 里比 de-key 判断先执行 —— 帧到达时若正在发射，扇区擦除是在 PA
     * 还 key 着的状态下跑完的。gSerialFlashCountDown_500ms 只挡"以后的 PTT"，
     * 不等于"现在没在发射"。这里直接把擦除挡回去，让 App 重发。 */
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        return DPH_TBL_BADPARAM;

    if ((addr % PY25Q16_SECTOR_SIZE) != 0u)
        return DPH_TBL_BADPARAM;
    if (!DPH_TableRangeOk(addr, PY25Q16_SECTOR_SIZE))
        return DPH_TBL_BADPARAM;

    /* ---- 防呆：这块地要么是我自己的，要么得是空的，否则不擦 ----------
     * 判据用"有没有 DPT1 魔数"而不是"是不是全 0xFF"：
     *   - 表头是 DPT1 → 是我们上次写的表，正常重写，放行（包括它的数据扇区）；
     *   - 表头全 0xFF → 这块地没人用过，放行；
     *   - 表头既没魔数又不是空 → **别人占着**（例如语音包、Sonic 镜像），拒写。
     *
     * FIX(SECTOR-GATE): 以前只在**表头那一扇区**判，数据扇区无条件擦。写表是
     * "先擦一整段、再从头写"，所以表头通过之后，后面每个数据扇区都是闭着眼擦
     * 下去的 —— 只要表区被人切了一块走（真实发生：0x162000 的表区正好压在
     * A-law 语音包上），中间那些扇区就是别人的数据，照样被抹掉。
     * 现在每个扇区都过了这两关：表头不是我们的（空白或外人）时，数据扇区必须
     * **自己也是空白**才放行；表头是我们的，才认为整段数据都是自己的。
     *
     * 仍然挡不住"别人把数据放在我方表区内部、而且我方表头恰好也是 DPT1"
     * 这种情形 —— 那种情况下我们确实拥有那个地址，擦掉的只能是自己的旧样点。
     * 真正的边界保证是文件头部的 _Static_assert（表区够不着别人），这道保证
     * "真伸手前逐个扇区先问一句"。 */
    {
        dph_sector_class_t own     = DPH_ClassifySector(DPH_BASE_ADDR);
        bool               foreign;

        foreign = (own == DPH_SECTOR_FOREIGN);     /* 表头就是别人的 */
        if (own == DPH_SECTOR_BLANK && addr != DPH_BASE_ADDR)
            foreign = (DPH_ClassifySector(addr) == DPH_SECTOR_FOREIGN);

        if (foreign)
        {
            /* FIX(UNLOCK-CREDIT): 用户显式发过 0x0776 才走这条旁路，而且
             * 额度用完立刻回到"一律拒绝"。见 DPH_UnlockRegion 上方的注释。 */
            if (dph_unlock_credits == 0u)
                return DPH_TBL_OCCUPIED;
            dph_unlock_credits--;
        }
    }

    if (!PY25Q16_SectorErasePhysical(addr))
        return DPH_TBL_FLASH;

    /* FIX(ERASE-SWEEP): 以前这里只读**第一个字节**（`ReadBufferPhysical(addr,
     * &probe, 1u)`），注释却写着"任意位置仍非 0xFF"。扇区首字节恰好擦净、
     * 后半截因为掉电或芯片 busy 没擦完的情况，会被判成擦好了；接下来写进去
     * 的表就是新旧混合 —— 那正是 App 侧"写表成功但星历不对"的根源之一。
     * 现在按 32 B 分块扫满整个扇区，遇到第一个非 0xFF 就报 VERIFY(3)。 */
    {
        static uint8_t vbuf[DPH_TBL_VERIFY_CHUNK];
        uint32_t off;

        for (off = 0u; off < PY25Q16_SECTOR_SIZE; off += DPH_TBL_VERIFY_CHUNK)
        {
            uint16_t i;

            PY25Q16_ReadBufferPhysical(addr + off, vbuf, DPH_TBL_VERIFY_CHUNK);
            for (i = 0u; i < (uint16_t)DPH_TBL_VERIFY_CHUNK; i++)
            {
                if (vbuf[i] != 0xFFu)
                    return DPH_TBL_VERIFY;
            }
        }
    }
    return DPH_TBL_OK;
}

uint8_t DPH_TableWrite(uint32_t addr, const uint8_t *pBuffer, uint16_t len)
{
    /* FIX(TX-GUARD): 同 DPH_TableErase —— 页编程也不该跟发射撞在一起。 */
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        return DPH_TBL_BADPARAM;

    if (len == 0u || !DPH_TableRangeOk(addr, len))
        return DPH_TBL_BADPARAM;

    /* FIX(NOR-AND / 幂等重发): NOR 编程只能把 1 写成 0，对已经写过、还没擦的
     * 地址再写一遍，落盘的是 `old & new`。后果分两种：
     *   - old & new != new：下面的回读比对抓成 VERIFY(3)，可此时旧内容已经
     *     被破坏，"重发同一帧"永远失败，只能整扇区重擦；
     *   - old & new == new（new 恰好是 old 的位子集）：比对通过，静默接受一份
     *     语义上错误的数据 —— 这才是最坏的那种。
     * 所以在动手写之前先把目标区间读一遍，按三种情况分流：
     *   全是空白(0xFF)         -> 正常写
     *   已经等于 pBuffer        -> 上一次其实写成功了（回包丢了），直接返回 OK，
     *                             重复的 0x0762 因此变成幂等操作
     *   既非空白又非目标值      -> 脏扇区，返回 BADPARAM 让 App 明白"必须先擦"
     * 把"忘了先擦"从一次不可逆的写坏，变成一条明确可重试的错误码。 */
    {
        static uint8_t pbuf[DPH_TBL_VERIFY_CHUNK];
        uint16_t off = 0u;
        bool need_write = false;

        while (off < len)
        {
            uint16_t n = (uint16_t)(len - off);
            uint16_t i;

            if (n > (uint16_t)DPH_TBL_VERIFY_CHUNK)
                n = (uint16_t)DPH_TBL_VERIFY_CHUNK;

            PY25Q16_ReadBufferPhysical(addr + off, pbuf, n);
            for (i = 0u; i < n; i++)
            {
                if (pbuf[i] == pBuffer[off + i])
                    continue;               /* 已经是目标值（含两边都是 0xFF） */
                if (pbuf[i] != 0xFFu)
                    return DPH_TBL_BADPARAM; /* 脏扇区：必须先擦 */
                need_write = true;
            }
            off = (uint16_t)(off + n);
        }

        if (!need_write)
            return DPH_TBL_OK;              /* 幂等：内容已经在片上了 */
    }

    if (!PY25Q16_WriteBufferPhysical(addr, pBuffer, len))
        return DPH_TBL_FLASH;

    /* FIX(DATA-TRUTH): 写完回读比对。回读走 physical 通道（绕过 sector
     * cache），比的是芯片里的字节而不是内存里的副本。32 B 分块，静态缓冲
     * 只占 32 B RAM，且始终只有 UART 任务一个调用者。 */
    {
        static uint8_t vbuf[DPH_TBL_VERIFY_CHUNK];
        uint16_t off = 0u;

        while (off < len)
        {
            uint16_t n = (uint16_t)(len - off);
            if (n > (uint16_t)DPH_TBL_VERIFY_CHUNK)
                n = (uint16_t)DPH_TBL_VERIFY_CHUNK;

            PY25Q16_ReadBufferPhysical(addr + off, vbuf, n);
            for (uint16_t i = 0u; i < n; i++)
            {
                if (vbuf[i] != pBuffer[off + i])
                    return DPH_TBL_VERIFY;
            }
            off = (uint16_t)(off + n);
        }
    }
    return DPH_TBL_OK;
}

uint8_t DPH_TableRead(uint32_t addr, uint8_t *pBuffer, uint16_t len)
{
    if (len == 0u || !DPH_TableRangeOk(addr, len))
        return DPH_TBL_BADPARAM;
    PY25Q16_ReadBufferPhysical(addr, pBuffer, len);
    return DPH_TBL_OK;
}

/* ------------------------------------------------------------------ */
/* wall clock                                                         */
/* ------------------------------------------------------------------ */

/* Projected time = anchor + counted seconds, corrected by the measured trim.
 * The correction is divided down first so a 32-bit multiply is enough: 86400 s
 * * (trim/100) stays far below 2^31 for any trim below 10 %. */
static uint32_t DPH_ClockSec(void);

/* Live day counter. DPH_ClockSec crossing 86400 means midnight went by; the
 * carry has to land here or every day difference below is off by one. */
static uint32_t DPH_DayNow(void)
{
    if (!clk_valid)
        return clk_days;

    return clk_days + DPH_ClockSec() / 86400u;
}

static uint32_t DPH_ClockSec(void)
{
    uint32_t secs = (SCHEDULER_GetTick10ms() - clk_tick0) / 100u;
    int32_t  adj;

    /* ppm is parts per million, so the divisor is 1e6 - the old code divided
     * the stored value by 100 first, which threw the whole correction away
     * for any trim below 100 ppm. Clamped so the product stays inside int32.
     *
     * 现在 clk_ppm 恒在 ±DPH_PPM_MAX（±76）以内（读/写两条路都钳过），
     * 这两行只是一层防御，正常进不来。时钟矫正与射频矫正用同一个 ppm，
     * 是同一颗晶振的两处消费，故意共用一个值。 */
    if (clk_ppm > 20000)
        clk_ppm = 20000;
    if (clk_ppm < -20000)
        clk_ppm = -20000;

    /* FIX(F-P0-2): 开机满 29.8 h 后 secs*20000 就冲过 2^31，校正量变成随机值，
     * 时钟突然跳几十秒。中间量改用 int64，M0 上每 10 ms 一次 64 位乘法可忽略。 */
    adj = (int32_t)(((int64_t)secs * (int64_t)clk_ppm) / 1000000);

    return clk_base + secs + (uint32_t)adj;
}

/* Days since 2000-01-01. Leap years inside 2000..2099 are the y%4 ones. */
static uint32_t DPH_Days(uint8_t yy, uint8_t mm, uint8_t dd)
{
    static const uint16_t cum[12] = {0, 31, 59, 90, 120, 151,
                                     181, 212, 243, 273, 304, 334};
    uint32_t days;

    if (mm < 1u)
        mm = 1u;
    if (mm > 12u)
        mm = 12u;

    days = (uint32_t)yy * 365u + ((uint32_t)yy + 3u) / 4u;
    days += cum[mm - 1u];
    if (mm > 2u && (yy % 4u) == 0u)
        days += 1u;
    days += dd;

    return days - 1u;   /* days since 2000-01-01, same origin as the host */
}

static uint32_t DPH_BaseDays(void)
{
    /* FIX: 年份兜底要和 DPH_EditClock 同源。hdr.date == 0（表头没写日期、
     * 或者工数写的旧表）时年份取出来是 0，DPH_Days 走到 `return days - 1u`
     * 得 0xFFFFFFFF，于是 AosDelta 差 26 年，DPH_AosLeft 的 while (d < 0)
     * 每拍空转近万次，READY 的倒计时变成假值，DPH_FindNext 退化成恒取最后一行。 */
    uint8_t yy = (uint8_t)((hdr.date >> 9) & 0x7Fu);
    uint8_t mm = (uint8_t)((hdr.date >> 5) & 0x0Fu);
    uint8_t dd = (uint8_t)(hdr.date & 0x1Fu);

    if (yy == 0u)
        yy = DPH_YEAR_FALLBACK;
    if (mm == 0u)
        mm = 1u;
    if (dd == 0u)
        dd = 1u;

    return DPH_Days(yy, mm, dd);
}

static void DPH_ClockSet(uint32_t days, uint32_t sec)
{
    clk_days  = (uint16_t)days;
    clk_base  = sec % 86400u;
    clk_tick0 = SCHEDULER_GetTick10ms();
    clk_valid = true;
}

/* ---- oscillator trim ------------------------------------------------
 * Stored in its own sector so a corrupt record can never take the pass table
 * with it, and a corrupted record simply means "untrimmed". */

/* 把 cal 页量到的 ppm 真的落到 PLL 上。
 * 以前 DPH_SaveCal() 只写 clk_ppm，而 clk_ppm 唯一的消费者是
 * DPH_ClockSec()（时钟），晶振补偿一分钱都没进射频 —— 屏幕上 "CAL 1.0062"
 * 好看，收发频率照旧偏，"校准"对频率等于没作用。
 * BK4819 的 REG_3B 就是这颗 26 MHz 晶振的刻度，一步 0.1923 ppm
 * （CW Keyer / CW Decode 用的是同一把尺，见 apps/cwdecode/cwdecode_app.c:182）。
 * 写入值越大 → 芯片认为晶振越快 → 分频比越大 → 实际频率越低，所以
 * "测得偏快（ppm > 0）"要加正 steps。
 * EEPROM 的 BK4819_XTAL_FREQ_LOW 是操作员在 F_CAL 菜单里的粗调
 * （settings.c:605 的 22656 + 它），这里叠在上面，两项互不覆盖。 */
#define DPH_XTAL_BASE   22656

/* 写 REG_3B 的唯一地方：粗调（F_CAL 菜单那 22656 + value）加上 ppm 的
 * 细调步数，一起落到寄存器。
 *
 * F4：以前这里有两条互不相识的写寄存器路径 —— 校准走 DPH_ApplyXtalTrim()
 * 会叠 ppm steps，而 F_CAL 菜单（menu.c 的 writeXtalFreqCal）直写
 * `22656 + value`，把 ppm 那一份整个盖掉。症状是"校准过 +62 ppm，菜单里
 * 又拧了两格粗调"，拧完粗调 ppm 就悄悄没了：435 MHz 上最多偏 62 ppm ≈
 * 27 kHz，而 $> 和 0x0773 报的还是 62，谁也看不出来。
 * 现在两条路径共用本函数，谁后写都不会把对方扔掉。 */
static void DPH_XtalWrite(int32_t freq_low)
{
    int64_t steps = 0;
    int32_t base;
    /* 施加侧先按 ppm 钳一次，钳的就是保存侧那个同一个常量（DPH_PPM_MAX，
     * 推导见 doppler.h）。以前这里只钳 steps（±400 步），保存侧却放行到
     * ±20000，于是"存 200 用 76"：页面显示 200、flash 里也是 200，
     * 射频只按 76.9 ppm 走。现在两侧同一个数，钳和存不会再打架。 */
    int32_t ppm   = clk_ppm;

    if (ppm > DPH_PPM_MAX)
        ppm = DPH_PPM_MAX;
    else if (ppm < -DPH_PPM_MAX)
        ppm = -DPH_PPM_MAX;

    if (ppm != 0)
    {
        /* ppm / 0.1923 = ppm * 5.2005，四舍五入到最近的步 */
        steps = ((int64_t)ppm * 5201 + (ppm > 0 ? 500 : -500)) / 1000;

        /* 兜底：|ppm| ≤ DPH_PPM_MAX 时最大是 76*5.201 = 395.3 → 395 步，
         * 这里两行永远进不来。留着是防止有人把 DPH_PPM_MAX 往上调大却
         * 忘了 ±400 的硬件极限 —— 宁可少修，不可越界写寄存器。 */
        if (steps > 400)
            steps = 400;
        else if (steps < -400)
            steps = -400;
    }

    base = DPH_XTAL_BASE + freq_low;

    BK4819_WriteRegister(BK4819_REG_3B, (uint16_t)(base + (int32_t)steps));
}

static void DPH_ApplyXtalTrim(void)
{
    DPH_XtalWrite((int32_t)gEeprom.BK4819_XTAL_FREQ_LOW);
}

static void DPH_LoadCal(void)
{
    dph_cal_t c;

    memset(&c, 0, sizeof(c));
    PY25Q16_ReadBufferPhysical(DPH_CAL_ADDR, &c, sizeof(c));

    if (memcmp(c.magic, DPH_CAL_MAGIC, 4) != 0 || c.version != DPH_CAL_VERSION)
    {
        clk_ppm = 0;
        DPH_ApplyXtalTrim();
        return;
    }

    /* FIX(CAL-CRC): 旧写法 `sizeof(c) - sizeof(c.crc)` 算的是 14 字节，可 crc
     * 字段本身落在 offset 12..13 —— 校验把 crc 自己也当成了输入。写入时那两位
     * 还是 memset 出来的 0，读回来时那两位已经是存进去的值，两次结果必然不同
     * （实测写入侧 0x0109、读出侧 0xABB0），于是这条 if 永远成立：
     *   每次开机（SETTINGS_LoadCalibration）和每次进多普勒页（DPH_Enter）
     *   都把 clk_ppm 清 0 并重写 REG_3B —— 校准功能等于从来没生效过。
     * 正解只覆盖 crc 之前的字段：offsetof(dph_cal_t, crc) == 12。 */
    if (c.crc != CRC_Calculate(&c, (uint16_t)offsetof(dph_cal_t, crc)))
    {
        clk_ppm = 0;
        DPH_ApplyXtalTrim();
        return;
    }

    clk_ppm = c.ppm;
    DPH_ApplyXtalTrim();
}

/* 把 ppm 写进外置 flash 并立刻落到 PLL，返回**实际生效**的值。
 *
 * 为什么不静默钳位：主机没有"校准写入"的应答帧（0x076C/0x076E 都是别的事），
 * 所以返回值就是唯一诚实的通道 ——
 *   - 校准页（sub == 2）的 $X 读的是 clk_ppm，也就是这里返回的数；
 *   - 0x0772 命令把它连同上限 DPH_PPM_MAX 一起回给 App，
 *     App 侧按 `ppm == DPH_PPM_MAX` 就能判出"被钳过，请按范围重填"。
 *
 * 旁路清点（想再绕过这个钳位的话只有这几条路）：
 *  1) gEeprom.BK4819_XTAL_FREQ_LOW —— F_CAL 菜单粗调，加在 DPH_XTAL_BASE
 *     上，刻度单位不是 ppm，故意不受 DPH_PPM_MAX 约束，但它是操作员自己
 *     的兜底通道，而且与本记录相加后仍受 ±400 步的物理极限限制。
 *  2) 0x0602 直写 BK4819 寄存器 —— 能在我们背后改 REG_3B，已在 uart.c 的
 *     CMD_0602_WriteBK4819Reg 里拒掉，不再是一条旁路。
 *  3) 旧固件写下的记录（version 1、ppm 可能到 ±20000）—— DPH_LoadCal()
 *     读出来之后 DPH_ApplyXtalTrim() 会按 DPH_PPM_MAX 再钳一次，
 *     所以老数据只会少修，不会把寄存器写飞。 */
static int32_t DPH_SaveCal(int32_t ppm)
{
    dph_cal_t c;

    /* FIX(TX-GUARD): 校准写盘同样是一次擦 + 一次页写，发射中不做。 */
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        return DPH_PPM_NONE;

    /* 与施加侧同一个常量：400 步 / 5.2005 = 76.9 ppm，所以能存进去的
     * 最大偏差就是 DPH_PPM_MAX（推导见 doppler.h）。 */
    if (ppm > DPH_PPM_MAX)
        ppm = DPH_PPM_MAX;
    if (ppm < -DPH_PPM_MAX)
        ppm = -DPH_PPM_MAX;

    memset(&c, 0, sizeof(c));
    memcpy(c.magic, DPH_CAL_MAGIC, 4);
    c.version = (uint8_t)DPH_CAL_VERSION;
    c.ppm     = ppm;
    c.crc     = CRC_Calculate(&c, (uint16_t)offsetof(dph_cal_t, crc));  /* 与 DPH_LoadCal 同一口径 */

    /* FIX(DATA-TRUTH): 校准记录是"上电后射频对不对"的唯一依据，写失败必须
     * 看得见。以前擦/写都不看结果、直接当成功：擦失败 + 旧记录还在 -> 新的
     * ppm 没落盘，但屏幕上已经显示新的 CAL 系数，操作员以为校好了。
     * 现在：擦/写任一失败，或回读与内存副本不一致，就返回 DPH_PPM_NONE
     * （-100000）表示"没存上"，由调用方把屏幕上的 CAL 恢复成"未校"，
     * 而不是继续显示一个没进 flash 的数字。 */
    {
        dph_cal_t back;
        bool ok;

        ok = PY25Q16_SectorErasePhysical(DPH_CAL_ADDR);
        if (ok)
            ok = PY25Q16_WriteBufferPhysical(DPH_CAL_ADDR, &c, sizeof(c));
        if (ok)
        {
            memset(&back, 0, sizeof(back));
            PY25Q16_ReadBufferPhysical(DPH_CAL_ADDR, &back, sizeof(back));
            ok = (memcmp(&back, &c, sizeof(c)) == 0);
        }

        if (!ok)
            return DPH_PPM_NONE;
    }

    clk_ppm = ppm;

    /* 存完立刻落到 PLL：否则操作员输完真实时间、屏幕报 CAL 系数变了，
     * 射频却要等退出重进才动（F_CAL 菜单就是这个感觉）。 */
    DPH_ApplyXtalTrim();

    return ppm;
}

/* ---- transmit -------------------------------------------------------
 * The synthesizer is shared and the radio is half duplex, so the uplink has
 * to be corrected in the opposite direction: a pass that arrives high means
 * the satellite is closing, and our signal must leave low to land on its
 * nominal window. Scaled by /100 on both sides so the 32-bit multiply stays
 * in range for any HF/VHF/UHF pair. */
static int32_t DPH_TxOffset(int32_t off_hz)
{
    int32_t up   = (int32_t)cur.up10 / 100;
    int32_t down = (int32_t)cur.freq10 / 100;

    if (up <= 0 || down <= 0)
        return 0;

    /* 437 MHz downlinks swing past +/-10 kHz on a mid-elevation pass, so the
     * old +/-4000 clamp truncated a third of the uplink correction. 12000
     * still keeps 12000 * 145990 inside int32 (1.75e9 < 2.1e9). */
    if (off_hz > 12000)
        off_hz = 12000;
    if (off_hz < -12000)
        off_hz = -12000;

    /* FIX(F-P0-1): 上面的验算只对 145.99 MHz 上行成立。437.8 MHz 下行时
     * up=437800（kHz），off_hz 一过 4904 Hz 就冲过 2^31，过境中段上行被推偏
     * 几十 kHz，对方完全收不到。中间量用 int64，1250 MHz 上行也不再溢出。 */
    return (int32_t)(((int64_t)off_hz * (int64_t)up) / (int64_t)down);
}

static void DPH_TxApply(int32_t off_hz)
{
    uint32_t up = DPH_Tx10WithOff(off_hz);

    /* FIX: 与 DPH_Tune / DPH_RxShow 走同一道范围校验。以前这里直接
     * BK4819_SetFrequency(up)，而 up 来自过境表里没人校验过的 up10 ——
     * 一条坏表项就能把芯片点到 10 Hz，或者 1.3 GHz 以外。 */
    if (!DPH_Freq10Ok(up))
        return;

    DPH_TxStore(up);
    BK4819_SetFrequency(up);

    /* FIX(P0-TXAPPLY-NOTRACK): 芯片现在停在上行频点上，last_freq 必须跟着走。
     *
     * 少了这一行，松手时那句 DPH_Tune(接收频点) 是拿"发射前那份缓存"去比的：
     * 预听/尾音页传进去的正是进页时刚写过的同一个值（DPH_PreListen 里的
     * DPH_TuneSafe(DPH_Rx10WithOff(hold_off))），于是 DPH_Tune 开头的
     * `if (freq == last_freq) return;` 把这次恢复整个吞掉 —— 接收机永远留在
     * 上行频点上，而屏幕 $F 读的是 pRX、照样写着下行数字，屏对芯片错。
     * DPH_ExtTxApply() 从第一天就有这一行（见它下面那句注释），这里漏了。 */
    last_freq = up;
}

/* 第二套逻辑：按下 PTT 的那一下就把手机给的上行压进两个 VFO 和芯片。
 * 光靠 200 ms 后的下一帧去同步，开头那几帧发的还是上一台的频率；而且
 * 交叉波段关掉时 gCurrentVfo 等于 gRxVfo，写漏它就是屏幕上写着 145.98868、
 * 实际出去的是别的频点 —— 对方一点信号都收不到，还查不出哪里错了。 */
static void DPH_ExtTxApply(void)
{
    if (!ext_ctrl || ext_tx10 == 0u)
        return;

    /* FIX: 走统一封装，别在这里直接写 gRxVfo/gTxVfo —— 那条路上没有
     * radio_saved 判断，将来多一个入口就会重新污染操作员的信道。 */
    if (!DPH_Freq10Ok(ext_tx10))
        return;

    DPH_TxStore(ext_tx10);

    /* 芯片也直接摆正，不必等 VFO 状态机。last_freq 跟着走，松手之后
     * DPH_Tune(接收频点) 才会真的把 PLL 拉回去。 */
    last_freq = ext_tx10;
    BK4819_SetFrequency(ext_tx10);
}

/* 每次接管都要把"已经写进芯片的那一份"作废。少了这一步，第一帧的频率
 * 与上次会话最后一帧相同时会被当成没变化而跳过，芯片停在操作员的信道上，
 * 屏幕已经显示卫星频率了。 */
/* 只作废"已经写进芯片的那一份"，不动本帧的 ext_rx10 / ext_tx10。
 *
 * FIX(D7): 切页那次 reset 发生在 DOPPLER_ExtPush() 里 —— 那时本帧的数值已经
 * 解析进 ext_rx10/ext_tx10 了，再调整个 DPH_ExtSessionReset 会把刚收到的那一帧
 * 清成 0（D1 之后尤其致命：接下来 200 ms 电台没有频率，若手机只推一帧就不再推，
 * 频率永远不落地，屏幕却已经显示卫星数字）。切页需要的是"下一帧别被缓存骗过"，
 * 那就是下面这四行。 */
static void DPH_ExtCacheReset(void)
{
    ext_last_rx10   = 0u;
    ext_last_txfreq = 0u;
    ext_last_txtick = 0u;
    tx_refused      = false;
}

static void DPH_ExtSessionReset(void)
{
    DPH_ExtCacheReset();

    /* FIX(D1): 会话重置必须把上一颗星的上行也清掉。以前只清"已经写进芯片
     * 的那一份"，ext_tx10 留着上一颗星的值，而 DPH_ExtTxApply / 显示 / PTT
     * 判断全看 ext_tx10 非零 —— 手机刚接管、还没推第一帧（或推的第一帧
     * 上行是 0）时按 PTT，出去的是上一颗星的上行频点：对方收不到，屏幕上
     * 却是新卫星的数字。 */
    ext_tx10 = 0u;
    ext_rx10 = 0u;

    /* 接管那一刻必须回到卫星页。READY 页按 8 / 9 会进 CALIBRATE / SET CLOCK
     * 子页，而 UI_DisplayDoppler() 先判 sub，不清的话手机在改频、屏幕上
     * 却是一张编辑页；更糟的是数字键还能输入、MENU 还能提交，等于在过境
     * 途中擦写外置 flash（连带 6 s 锁发射）。 */
    sub       = 0u;
    edit_mode = 0u;
    edit_len  = 0u;
}

/* 值是否在芯片那 50 个亚音里。单独拎出来是为了让 0x0775 能在"不真正写
 * 发射配置"的前提下判断接受/拒绝——DPH_SetTone 会顺带把一路亚音清成 OFF，
 * 只想回答问题的地方不能调它。 */
static bool DPH_ToneInTable(uint16_t tone10)
{
    uint8_t i;

    for (i = 0; i < 50u; i++)
    {
        if (CTCSS_Options[i] == tone10)
            return true;
    }

    return false;
}

/* The uplink tone comes straight from the table; a value that is not in the
 * radio's own list is ignored rather than snapped, so a typo cannot silently
 * put a tone on a bare carrier.
 *
 * 返回值 = 真正装进去的那颗亚音（10 Hz 单位），关掉/不在表里都是 0。
 * 以前这里返回 void，0x0775 只好把 App 发来的值原样回显，于是"手机上显示
 * 67.0 Hz、空中其实一声亚音都没有"这种最需要说清的情况，回包反而说一切正常。
 * 发射配置到底成了什么，现在只有这里说了算，别处别再自己猜。
 *
 * 发射中还要当场把芯片改掉：真正落到 BK4819 的那一句在
 * RADIO_SetTxParametersEx()（radio.c:1194 读 pTX->CodeType），它只在 key-up
 * 那一刻跑一次。只改配置的话，正在发的载波仍是旧音，而同一屏的 $Z 和
 * 0x0775 的 APPLIED 位已经在说"换了" —— 又是本项目反复在杀的"屏上一个数、
 * 空中另一个数"。补的只是 REG_51/REG_07 那一对（SetCTCSSFrequency 自带
 * Enable TxCTCSS，ExitSubAu 关它）；不能整套重开 TX 参数，
 * RADIO_SetTxParameters() 里有 SYSTEM_DelayMs 和 AudioPathOff，
 * 载波中间调它等于自己打断自己。 */
static uint16_t DPH_SetTone(uint16_t tone10)
{
    uint8_t i;
    FREQ_Config_t *pair[2];
    FREQ_Config_t *a;
    FREQ_Config_t *b;
    uint16_t applied = 0u;

    /* 两个 VFO 都要清，不然上一颗星的亚音会留在发射路上：新条目没有亚音、
     * 或者亚音不在表里的时候最明显。FIX: 取"有效的那几份"统一走 DPH_TxCfgs，
     * 别在这里假设 gRxVfo 就是我们要写的对象。 */
    a = DPH_TxCfgs(pair);
    b = pair[1];

    a->CodeType = CODE_TYPE_OFF;
    a->Code     = 0;
    if (b != NULL)
    {
        b->CodeType = CODE_TYPE_OFF;
        b->Code     = 0;
    }

    for (i = 0; i < 50u; i++)
    {
        if (CTCSS_Options[i] == tone10)
        {
            a->CodeType = CODE_TYPE_CONTINUOUS_TONE;
            a->Code     = i;
            if (b != NULL)
            {
                b->CodeType = CODE_TYPE_CONTINUOUS_TONE;
                b->Code     = i;
            }
            applied = CTCSS_Options[i];
            break;
        }
    }

    /* 发射中要立刻落地到芯片，否则屏幕/协议显示新音、空中还是上一颗。
     * 具体写法只在 DPH_ToneApplyChip 一处分叉 —— 以前这里有第二份实现，
     * 改公式的时候漏改一边就是这个 bug 的孪生兄弟。 */
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        DPH_ToneApplyChip();

    return applied;   /* 清成 OFF 也是"实际生效值"：0 就是没有亚音 */
}

/* 手机设置接管期间的上行亚音（0x0774）。tone10 = 0 是"这颗星不用亚音"，
 * 会真的把亚音关掉；不在 CTCSS_Options 里的值被忽略（DPH_SetTone 的行为），
 * 不会静默拍到一个离它最近的音上。
 *
 * 返回 0x0775 回包里的 State 字节（位定义见 doppler.h 的 DOPPLER_TONE_ST_*）。
 * 以前这条命令没有回执可言，Tone10 直接把请求值抄回去，App 那边三个坑全
 * 看不见：
 *   - 值压根不在表里（比如 App 敲了 123.0 Hz 而表里只有 50 个标准音），
 *     固件悄悄按 OFF 出去，回包却说"设好了"；
 *   - 还没接管时（radio_saved == false）只是记下来，回包也不提"暂存"；
 *   - 接管中真写进去了，回包看不出"已经生效"。
 * 现在这三位分开报，App 能自己判断要不要提示操作员换一个音。 */
uint8_t DOPPLER_ExtSetTone(uint16_t tone10)
{
    uint8_t state = 0u;

    ext_tone10   = tone10;
    ext_tone_set = true;

    if (tone10 == 0u || DPH_ToneInTable(tone10))
        state |= DOPPLER_TONE_ST_ACCEPT;
    else
        state |= DOPPLER_TONE_ST_REJECT;

    /* 已经接管了就立刻生效：手机上点"发射"和这条命令之间只隔几十毫秒，
     * 不在这里写进 pTX 的话，第一声很可能还是上一个亚音。 */
    if (radio_saved)
    {
        (void)DPH_SetTone(tone10);
        state |= DOPPLER_TONE_ST_APPLIED;
    }
    else
    {
        /* 没接管时 pTX 还是操作员自己那颗信道，现在动它就是改别人的设置；
         * 记下来等 DPH_SaveRadio() 之后的接管分支去装。 */
        state |= DOPPLER_TONE_ST_PENDING;
    }

    return state;
}

/* 按 1 换亚音：在芯片那 50 颗标准 CTCSS 里往后走一格，走完回到 OFF。
 * 写入仍然只有 DPH_SetTone 这一个入口（0x0774 也走它），这里只管"下一个是谁"。
 *
 * 改的是 RAM 里借来的发射配置，**不回写 cur.ctcss10**：表里那颗才是这一趟的
 * 初始值，换条目或重写表都会把它重新装上（那是它该回到真值的地方），
 * 手动换的这颗只在这一次停留期间有效 —— 和"临时拧一下频率"同一档性质。 */
static void DPH_CycleTone(void)
{
    FREQ_Config_t *pair[2];
    FREQ_Config_t *a = DPH_TxCfgs(pair);
    /* 环 = 67.0 / 74.4 / 141.3 / 关，末尾再按需接一站"写表那颗"，全走 CTCSS：
     * 67.0 / 74.4 / 141.3 是业余卫星上真正会遇到的三颗（SO-50 用 74.4，
     * AO-91/92 一系用 67.0，部分转发器 141.3）。
     * 为什么不再用固定的 4 项表：旧表里"关"后面没有站，141.3 按一下靠一条
     * 特例跳回表值 —— 表值不是这三颗之一时，从 141.3 走**永远落不到"关"**，
     * 真机上就是"哑音关不掉"。现在"关"是环里独立的一站（DH_SetTone(0) 会清
     * CodeType/Code 并让 BK4819 退出亚音，$Z 打 "T--"），表值非 0 且不在环里
     * 时再接成第 5 站：关 → 表值 → 67.0。表值本来就是环里那三颗（或 0）时
     * 不加第 5 站，免得同一个值在环里连着出现两拍。 */
    uint16_t ring[5];
    uint8_t  ring_n = 0u;
    uint16_t cur_tone;
    uint16_t next     = 0u;
    uint8_t  i;

    if (!radio_saved)
    {
        /* 空表页没借到信道：这时候写 pTX 就是直接改操作员存着的信道。 */
        gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
        return;
    }

    /* 以前这里还有一条 `!ext_ctrl && cur.up10 == 0u` 的早退，理由是"没有上行就
     * 没有上行亚音，让键跟着版面走"。实际后果是（E2）：纯接收星上侧键二**永远
     * 只双响**，同一次过境里换到有上行的条目又突然能用，操作员分不出是键坏了
     * 还是这颗星本来就没有 —— 而"键一声响、屏上什么都不说"正是那条早退想避免
     * 的事，它自己制造了一遍。
     * 现在不拦：亚音写的是借来的发射配置（radio_saved 那道闸仍然在，空表页
     * 不会碰操作员的信道），有上行时立刻生效，没有上行时先记在配置上、$Z 那格
     * 也照实显示（DPH_DrawPage 只跳过 $Y 了），操作员按一次就能看到值在变。 */

    /* 现在装着的那颗（OFF 记 0）。DCS 的 CodeType 不是 CONTINUOUS_TONE，
     * 所以 cur_tone 也记 0，正好落进环里的"关"那一站，下一站是表值（或
     * 67.0）—— 第一次按一定会动，不会卡在原地。
     *
     * 这里以前还有一条 `cur_tone == cur.ctcss10 → next = 67.0` 的特例，
     * 目的是"从表值出发，第一下先到 67.0"。真机上它是一条**死键**：表里
     * 写着 67.0 的星（这台机器 0.0772 回包里那颗就是 T67.0）走进去，
     * next 还是 67.0 —— 按一次不换、按十次也不换，屏幕上的 $Z 一动不动，
     * 操作员只能说"侧键二改不了哑音"。下面那个循环本来就覆盖了这个意图：
     * 表值在环里就往下走一颗，不在环里就落到环首 67.0。 */
    cur_tone = (a->CodeType == CODE_TYPE_CONTINUOUS_TONE && a->Code < 50u)
             ? CTCSS_Options[a->Code] : 0u;

    ring[ring_n++] = 670u;
    ring[ring_n++] = 744u;
    ring[ring_n++] = 1413u;
    /* [NEG-CTRL-21] 环里的“关”站被删掉 */
    if (cur.ctcss10 != 0u && cur.ctcss10 != 670u
        && cur.ctcss10 != 744u && cur.ctcss10 != 1413u)
        ring[ring_n++] = cur.ctcss10;          /* 表值单独一站：关之后先回它 */

    next = ring[0];                            /* 兜底：任何异常值都从 67.0 起 */
    for (i = 0u; i < ring_n; i++)
    {
        if (ring[i] == cur_tone)
        {
            next = ring[(uint8_t)((i + 1u) % ring_n)];
            break;
        }
    }

    /* 这里原来有一条"一圈走完回到表值那颗"的特例（next == 0 && 表值非 0 &&
     * cur_tone == 1413 → next = 表值）。它的职责已经由环里的第 5 站承担，
     * 留着只会让"关"永远排在特例之后、从 141.3 按一下直接跳过它。已删。 */

    (void)DPH_SetTone(next);
    gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
    gUpdateDisplay = true;
}

/* Signed seconds to AOS: positive before the rise, negative once it has
 * already happened (within half a day either way). */
static int32_t DPH_AosDelta(void)
{
    int32_t now;
    int32_t aos;
    int32_t d;

    if (!clk_valid)
        return 0;

    now = (int32_t)(DPH_ClockSec() % 86400u);
    aos = (int32_t)cur.aos_min * 2;     /* seconds of the local day, / 2 */

    /* the pass day comes from the table's base date plus this entry's offset,
     * so a pass two days out no longer collapses into "less than a day" */
    d = ((int32_t)(DPH_BaseDays() + (uint32_t)(cur.flags & 0x0Fu)) -
         (int32_t)DPH_DayNow()) * 86400 + (aos - now);

    return d;
}

/* Seconds until this pass rises, or -1 when the clock has not been set.
 * aos_min is a minute of the local day, so a pass after midnight simply
 * wraps. */
static int32_t DPH_AosLeft(void)
{
    int32_t d;

    if (!clk_valid || clk_days == 0u)
        return -1;

    d = DPH_AosDelta();

    /* one definition of "how far to the next rise", shared with the start
     * alignment above so the countdown and the curve cannot disagree */
    /* 过境已经开始（d 落在 -dur_s..0 之间）就返回 0：以前这里无脑加一天，
     * READY 页的倒计时会变成 "23h59m"——刚过 AOS 五秒，屏幕上写还有一天。
     * 真落后一整场的，才按整天往上补（表里不会有超过一周的旧条目）。 */
    if (d >= -(int32_t)cur.dur_s)
        return (d < 0) ? 0 : d;

    while (d < 0)
        d += 86400;

    return d;
}

/* ------------------------------------------------------------------ */
/* table                                                              */
/* ------------------------------------------------------------------ */

static bool DPH_LoadHeader(void)
{
    memset(&hdr, 0, sizeof(hdr));
    PY25Q16_ReadBufferPhysical(DPH_BASE_ADDR, &hdr, sizeof(hdr));

    dph_tbl_err = 0u;

    if (memcmp(hdr.magic, DPH_MAGIC, 4) != 0)
    {
        dph_tbl_err = 1u;          /* 这块 flash 从来没写过表 */
        return false;
    }
    if (hdr.version < DPH_VERSION_MIN || hdr.version > DPH_VERSION)
    {
        dph_tbl_err = 2u;          /* PC 工具与固件的表版本对不上 */
        return false;
    }

    pt_step = DPH_PT_SIZE;
    if (hdr.hdr_size != DPH_HDR_SIZE)
    {
        dph_tbl_err = 3u;
        return false;
    }
    /* FIX(F-P2-6): count 是 u8、DPH_ENTRY_MAX 是 256，后半句恒假，gcc
     * -Wtype-limits 实测报恒假比较。留着只会让人以为这里有上限检查。 */
    /* 条数上限是**条目区**的物理上限（16 + 102*40 = 4,096 = DPH_SAMPLE_OFF），
     * 不是"64 KiB 能塞几趟"—— 后者按每趟真实字节算，由写表方在构表时拒绝。
     * 这里只挡会踩到样点区的表：再多一条条目就写进 +0x1000 之后了。 */
    if (hdr.count == 0u || hdr.count > DPH_PASS_MAX)
    {
        dph_tbl_err = 4u;
        return false;
    }

    /* 样点区必须正好从 DPH_SAMPLE_OFF 起。整表排版是写表方的事，但这个字段
     * 一旦对不上，说明条目里那些绝对地址是另一套排版算出来的，别猜，拒收。 */
    if (hdr.data_off != DPH_BASE_ADDR + DPH_SAMPLE_OFF)
    {
        dph_tbl_err = 5u;
        return false;
    }
    return true;
}

/* Land on the pass that starts soonest. A table can hold three days of
 * history, and opening on row 1 means stepping through passes that already
 * happened before reaching the one in the sky. Without a clock there is
 * nothing to compare against, so row 1 it is. */
static uint8_t DPH_FindNext(void)
{
    uint8_t i;
    uint8_t best    = 0u;
    uint8_t last    = 0u;
    int32_t best_d  = 0x7FFFFFFF;
    int32_t last_d  = -0x7FFFFFFF;
    uint32_t now;
    dph_entry_t e;

    if (!clk_valid || clk_days == 0u || hdr.count == 0u)
        return 0u;

    now = (int32_t)(DPH_ClockSec() % 86400u);

    for (i = 0u; i < hdr.count; i++)
    {
        int32_t t;

        PY25Q16_ReadBufferPhysical(DPH_BASE_ADDR + DPH_HDR_SIZE +
                                   (uint32_t)i * DPH_ENTRY_SIZE,
                                   &e, sizeof(e));
        t = ((int32_t)(DPH_BaseDays() + (uint32_t)(e.flags & 0x0Fu)) -
             (int32_t)DPH_DayNow()) * 86400 + ((int32_t)e.aos_min * 2 - now);
        if (t >= -(int32_t)e.dur_s && t < best_d)
        {
            best_d = t;
            best   = i;
        }
        if (t > last_d)
        {
            last_d = t;
            last   = i;
        }
    }

    /* 表里全是被听过的过境：挑离现在最近的那一趟，别把昨天第一条翻出来。 */
    if (best_d == 0x7FFFFFFF)
        return last;

    return best;
}

/* The name is only copied out of the table when an entry is loaded, so every
 * place that walks the table has to refresh it or the header keeps showing the
 * satellite of the previous slot. */
/* Calendar date of entry `add` days after the table's first pass. */
static void DPH_DateAt(uint8_t add, char *out)
{
    static const uint8_t dim[12] = {31, 28, 31, 30, 31, 30,
                                    31, 31, 30, 31, 30, 31};
    uint8_t y   = (uint8_t)(((hdr.date >> 9) & 0x7Fu) + 2000u);
    uint8_t m   = (uint8_t)((hdr.date >> 5) & 0x0Fu);
    uint8_t day = (uint8_t)(hdr.date & 0x1Fu);

    if (m < 1u || m > 12u || day < 1u || day > 31u)
    {
        snprintf(out, 6, "-- --");
        return;
    }

    while (add--)
    {
        uint8_t lim = dim[m - 1u];

        if (m == 2u && ((y % 4u) == 0u))
            lim = 29u;
        if (++day > lim)
        {
            day = 1u;
            if (++m > 12u)
            {
                m = 1u;
                y++;
            }
        }
    }

    snprintf(out, 6, "%02u-%02u", (unsigned)m, (unsigned)day);
}

static void DPH_TakeName(void)
{
    memcpy(name, cur.name, sizeof(cur.name));
    name[sizeof(cur.name)] = 0;
}

static bool DPH_LoadEntry(uint8_t index)
{
    dph_entry_t tmp;

    if (index >= hdr.count)
        return false;

    /* FIX: 先读到临时结构，全部校验通过再覆盖 cur。以前是 memset(&cur)
     * 之后直接读进来，任何一条校验失败就 return false —— 调用方（UP/DOWN
     * 切条目）只判返回值，于是 cur 停在全 0：READY 页 $F 显示 "0.00000"、
     * $M/$U/$A 全 0、DPH_Tune 被跳过，操作员既看不到真实条目，也回不到上一条。 */
    memset(&tmp, 0, sizeof(tmp));
    PY25Q16_ReadBufferPhysical(DPH_BASE_ADDR + DPH_HDR_SIZE +
                               (uint32_t)index * DPH_ENTRY_SIZE,
                               &tmp, sizeof(tmp));

    if (tmp.pts < 2u || tmp.step_ms == 0u || tmp.dur_s == 0u)
        return false;
    /* 样点间隔下限。容量是按 DPH_STEP_MS_MIN（5 s）栅格算的
     * （_Static_assert 在文件头）；老工具写进来的 1 s 表会把 pts 撑到 5 倍，
     * 一旦被当成合法条目，DPH_FillWindow 就会按 pts*6 B 去读，读出表区。 */
    if (tmp.step_ms < DPH_STEP_MS_MIN)
        return false;
    /* 角度/距离那几个函数里 t_ms * 1000 是 32 位算的，超长"过境"一定是坏
     * 条目；而且 DPH_DUR_S_MAX 也是容量断言的一半，两边必须是同一个数。 */
    if (tmp.dur_s > DPH_DUR_S_MAX)
        return false;
    /* 栅格自洽：pts 必须真的覆盖 dur_s。差太远说明条目被改过或写坏了 ——
     * 少了会提前停在最后一点，多了会读到别人的扇区。允许一个样点的余量。 */
    if ((uint32_t)tmp.pts + 1u < (uint32_t)tmp.dur_s * 1000u / (uint32_t)tmp.step_ms)
        return false;
    if (!DPH_TableRangeOk(tmp.data_off, (uint32_t)tmp.pts * (uint32_t)pt_step))
        return false;

    /* FIX(TX-RANGE): 接收侧一直有闸门（DPH_Tune 里那句 DPH_Freq10Ok），
     * 发射侧一个字没查。下面 1076 行把 cur.up10 原样塞进 pTX，
     * radio.c 按 PTT 时拿 gCurrentVfo->pTX->Frequency 直接
     * BK4819_SetFrequency，中间没有任何一道范围判断。
     *
     * 半截表不是理论：这一轮才刚修完"擦除只验首字节""重复写落 old & new"
     * "缓存谎报扇区已空"三个会造成半截表的路径，而 10-30/10-31 那 11 处
     * 一处都没上真机。一条坏 up10 就能让电台在合法频段外发出去。
     *
     * 口径与接收侧完全一致（29–1300 MHz），up10 == 0 是"只收不发"，合法。
     * BK4819 实际到不了 1300 MHz（约 620 MHz）是另一条已知待办，
     * 这里不趁机改量程，免得三端不同步。 */
    if (!DPH_Freq10Ok(tmp.freq10))
        return false;
    if (tmp.up10 != 0u && !DPH_Freq10Ok(tmp.up10))
        return false;

    cur = tmp;
    hold_off = 0;          /* 换了一颗过境，上一趟手动拧的那点余量不该跟过来 */

    DPH_TakeName();
    DPH_SetTone(cur.ctcss10);

    /* Park the nominal uplink in pTX so pressing PTT from the ready page
     * transmits on the right frequency straight away, not on whatever the
     * channel happened to hold. */
    if (cur.up10 != 0u)
        DPH_TxStore(cur.up10);

    win_off = 0;
    win_n   = 0;

    /* Total sweep, so the ready screen can state how far the tune will travel
     * before the operator commits to a ten minute recording. */
    {
        /* 两端频率差可能超过 int16，而且 -32768 取负会原地溢出；用 32 位
         * 算完再夹一个显示上限（SW 只印成整数 kHz，30 kHz 够用了）。 */
        int32_t d = (int32_t)DPH_Sample(0)
                  - (int32_t)DPH_Sample((uint16_t)(cur.pts - 1u));

        if (d < 0)
            d = -d;
        if (d > 30000)
            d = 30000;
        span_hz = (int16_t)d;
    }

    return true;
}

static void DPH_FillWindow(uint16_t base, uint16_t n)
{
    uint32_t addr = cur.data_off + (uint32_t)base * (uint32_t)pt_step;
    uint16_t i;

    PY25Q16_ReadBufferPhysical(addr, raw, (uint32_t)n * (uint32_t)pt_step);

    for (i = 0; i < n; i++)
    {
        const uint8_t *q = &raw[i * DPH_PT_SIZE];

        win[i]     = (int16_t)(uint16_t)((uint16_t)q[0] | ((uint16_t)q[1] << 8));
        win_el[i]  = q[2];
        win_rng[i] = (uint16_t)((uint16_t)q[3] | ((uint16_t)q[4] << 8));
        win_rat[i] = (int8_t)q[5];
    }

    win_off = base;
    win_n   = (uint8_t)n;
}

static void DPH_NeedWindow(uint16_t i)
{
    uint16_t n;

    if (win_n != 0u && i >= win_off && i < (uint16_t)(win_off + win_n))
        return;

    n = DPH_WIN;
    if (n > (uint16_t)(cur.pts - i))
        n = (uint16_t)(cur.pts - i);

    DPH_FillWindow(i, n);
}

static int32_t DPH_Sample(uint16_t i)
{
    if (i >= cur.pts)
        i = (uint16_t)(cur.pts - 1u);

    DPH_NeedWindow(i);

    return win[i - win_off];
}

static uint8_t DPH_SampleEl(uint16_t i)
{
    if (i >= cur.pts)
        i = (uint16_t)(cur.pts - 1u);

    DPH_NeedWindow(i);

    return win_el[i - win_off];
}

/* Slant range in km and range rate in 0.1 km/s (negative = closing). */
static uint16_t DPH_SampleRange(uint16_t i)
{
    if (i >= cur.pts)
        i = (uint16_t)(cur.pts - 1u);

    DPH_NeedWindow(i);

    return win_rng[i - win_off];
}

static int8_t DPH_SampleRate(uint16_t i)
{
    if (i >= cur.pts)
        i = (uint16_t)(cur.pts - 1u);

    DPH_NeedWindow(i);

    return win_rat[i - win_off];
}

/* FIX(F-P1-3/T-1): 原来四处都是 q = (t_ms * 1000u) / cur.step_ms。t_ms 是
 * elapsed*10，dur_s 允许到 7200，于是 t_ms*1000 在 dur_s > 4295 s（71.6 min）
 * 时溢出 uint32，q 回绕到小值 —— 过境后半段频率/仰角/距离全部跳回表头重放。
 * 改成 64 位中间量的统一入口，四处共用，顺手省掉重复的软件除法（P-3）。 */
static uint32_t DPH_Q1000(uint32_t t_ms)
{
    if (cur.step_ms == 0u)
        return 0u;

    return (uint32_t)(((uint64_t)t_ms * 1000u) / (uint64_t)cur.step_ms);
}

/* Look angle at t ms.  A v2 table carries measured elevation; a v1 table only
 * carries max_el, so a symmetric parabola is the honest fallback. */
static uint8_t DPH_AngleAt(uint32_t t_ms)
{
    uint32_t q, idx, frac;
    int32_t  a, b;

    if (cur.pts < 2u || cur.dur_s == 0u)
        return cur.max_el;

    q    = DPH_Q1000(t_ms);
    idx  = q / 1000u;
    frac = q % 1000u;

    /* 越过最后一个样点就钉在它上面。
     * 以前是 `idx = pts - 2` 而 frac 不管，于是"覆盖之后"的那一小段时间里
     * frac 从 0 重新爬到 999 —— 整段会被**再走一遍**（过境末尾重放一格）。
     * 什么时候会越过：写表方用 n = int(total/step)+1，覆盖率 (n-1)*step ≤
     * 过境时长，只要时长不是步长的整数倍，尾段就有一小截越界。顺带修掉
     * 另一个小毛病：frac == 0 时取的是 pts-2，真正的 LOS 点从来没被精确
     * 显示过。 */
    if (q >= (uint32_t)(cur.pts - 1u) * 1000u)
        return DPH_SampleEl((uint16_t)(cur.pts - 1u));

    if (idx >= (uint32_t)(cur.pts - 1u))
        idx = (uint32_t)(cur.pts - 2u);

    a = (int32_t)DPH_SampleEl((uint16_t)idx);
    b = (int32_t)DPH_SampleEl((uint16_t)(idx + 1u));

    return (uint8_t)(a + ((b - a) * (int32_t)frac) / 1000);
}

/* Slant range and range rate at t ms, straight off the v4 samples. */
static uint16_t DPH_RangeAt(uint32_t t_ms)
{
    uint32_t idx = DPH_Q1000(t_ms) / 1000u;

    /* FIX: 显式钳位，与 DPH_AngleAt / DPH_OffsetAt 对称。以前靠
     * DPH_SampleRange 内部兜到 pts-1，越界那一下的取点规则与插值路径不同，
     * 过境末尾一秒读数会跳一格。 */
    if (cur.pts == 0u)
        return 0u;
    if (idx >= (uint32_t)cur.pts)
        idx = (uint32_t)(cur.pts - 1u);

    return DPH_SampleRange((uint16_t)idx);
}

static int8_t DPH_RateAt(uint32_t t_ms)
{
    uint32_t idx = DPH_Q1000(t_ms) / 1000u;

    if (cur.pts == 0u)
        return 0;
    if (idx >= (uint32_t)cur.pts)
        idx = (uint32_t)(cur.pts - 1u);

    return DPH_SampleRate((uint16_t)idx);
}

/* Linear interpolation of the Doppler offset, in Hz, at t milliseconds. */
static int32_t DPH_OffsetAt(uint32_t t_ms)
{
    uint32_t q, idx, frac;
    int32_t  a, b;

    if (cur.pts < 2u)
        return 0;

    q    = DPH_Q1000(t_ms);
    idx  = q / 1000u;
    frac = q % 1000u;

    /* 同 DPH_AngleAt：越过最后一个样点就钉在它上面，别把尾段再走一遍。
     * 这条以前是"过境末尾频率回放一格"的根因（写表方 n = int(total/step)+1，
     * 覆盖率 (n-1)*step 一般小于过境时长，最后不到一个步长的那截会越界）。 */
    if (q >= (uint32_t)(cur.pts - 1u) * 1000u)
        return DPH_Sample((uint16_t)(cur.pts - 1u));

    if (idx >= (uint32_t)(cur.pts - 1u))
        idx = (uint32_t)(cur.pts - 2u);

    a = DPH_Sample((uint16_t)idx);
    b = DPH_Sample((uint16_t)(idx + 1u));

    return a + ((b - a) * (int32_t)frac) / 1000;
}

/* 发射路径"此刻该补多少"的唯一算法 —— 按下 PTT 的那一下和屏幕上的 $Y
 * 共用它，不许有第二份。预听/尾音用这一页真正停着的 hold_off（含 ▲▼ 拧过
 * 的那几格），READY 由调用方交进 elapsed = 0（也就是 AOS 当刻的样点），
 * RUN 用当前进度查数组。
 * 参数必须是调用方这一帧已经在用的那个 elapsed：同一帧的 $O、$Y 和真发
 * 出去的上行得是同一个数，否则又变成屏和芯片各挪各的。 */
static int32_t DPH_TxOffsetNow(uint32_t elapsed_10ms)
{
    if (phase == DPH_PRE || phase == DPH_POST)
        return hold_off;

    return DPH_OffsetAt(elapsed_10ms * 10u);
}

/* "这一趟跑了多少拍"的唯一算法 —— tick、PTT、屏幕 $… 和 ▲▼ 四处共用。
 *
 * 为什么需要它：原来全文件都是 SCHEDULER_GetTick10ms() - t0_10ms 直接算，
 * 而 t0_10ms 是 uint32。预听页存在的理由就是"折射让信号早于 AOS 出现"，
 * 操作员完全可能在 AOS 之前按 M 开始跟踪；那时 t0 落在未来，减法回绕成一个
 * 四十多亿的大数，DPH_OffsetAt(elapsed*10) 于是查到 47 GHz 的偏移 —— 屏幕
 * 上一个天文数字，芯片被 DPH_Freq10Ok 挡下，实际一按 PTT 就发错频。
 * 现在统一有符号算，负数（还没到 AOS）钉在 0：曲线停在第 0 个样点，
 * 也就是 AOS 那一刻的偏移，这正是准提前开机时该有的样子。 */
static uint32_t DPH_RunElapsed(void)
{
    int32_t  el   = (int32_t)(SCHEDULER_GetTick10ms() - t0_10ms);
    uint32_t total = (uint32_t)cur.dur_s * 100u;

    if (el < 0)
        return 0u;
    if ((uint32_t)el > total)
        return total;

    return (uint32_t)el;
}

/* ------------------------------------------------------------------ */
/* radio                                                              */
/* ------------------------------------------------------------------ */

/* Retune in place. Only the two frequency words (REG_38/REG_39) are written:
 * no squelch reload, no audio-path toggle, no filter re-selection and - most
 * important - no REG_30 kick. REG_30 bit 9 is the AF DAC enable, so zeroing
 * that register (which the spectrum scanner does, because it only wants RSSI)
 * would mute the speaker for a few microseconds on every step and turn the
 * audio into a 10 Hz stutter. The PLL relocks in well under a millisecond,
 * so the demodulated audio keeps flowing into an external recorder. */
/* 手机帧里的 rx10 / tx10 已经是 10 Hz 单位，和 VFO_t.Frequency、BK4819
 * 的 REG_38 / REG_39 是同一把尺子（16255000 就是 162.55 MHz）。所以它
 * 原样送进芯片就好，不能再乘 10：以前这里乘了 10，PLL 落在十倍频上
 * （145.98750 MHz 变成 1459.875 MHz），收不到也发不出去，而屏幕上每个
 * 数字都还是对的 —— 最坏的那种"屏显全对、硬件全错"。
 *
 * 顺手当输入校验用：卫星下行落不到 29–1300 MHz 的帧一律当坏的丢掉，
 * 别让错位帧把 PLL 扔到业余段外。 */
/* 每落一次 PLL 最多挪多少（10 Hz 单位）。1000 = 100 kHz？不，是 100 格
 * × 10 Hz = 1 kHz。取这个数不是拍的：LEO 在 437 MHz 上最猛也就 ~250 Hz/s，
 * App 5 Hz 推帧 → 每帧 ~50 Hz，离 1 kHz 还差 20 倍，所以正常跟踪时这道
 * 平滑**完全不介入**；它只在"换星/切档/断线重连"这种成百上千赫兹的跳变上
 * 生效，把一次硬跳拆成几帧走过去，免得继电器和 PLL 一起"咔"一声。
 * 10 Hz 单位的频率步进本来就有量化噪声，1 kHz 的过渡视觉上也看不出来。 */
#define DPH_EXT_STEP_MAX10 100
/* 超过这个差值就认为不是"平滑"，而是换频/指针错位：直接跳过去，别一帧 1 kHz
 * 慢慢爬（见 DPH_ExtSmooth 里的说明）。4 kHz 远大于过境中段的多普勒变化率
 * （437 MHz @ 中仰角约 ±10 kHz 整趟），又远小于任何一次真实换频。 */
#define DPH_EXT_JUMP_MAX10 400

/**
 * 把目标频率往当前已落盘的频率上"一步一步"挪过去。
 *
 * 只在**接收**侧用：发射侧的写入已经是每秒一次、且从不在发射中做大跳变，
 * 再平滑反而会把上行推歪。
 */
static uint32_t DPH_ExtSmooth(uint32_t want10)
{
    int32_t d;

    if (last_freq == 0u || want10 == 0u)
        return want10;

    d = (int32_t)want10 - (int32_t)last_freq;

    /* FIX(BIG-JUMP): 平滑只该抹掉"星等抖动"量级的差，跨段的差必须直跳。
     * last_freq 会在发射路径里被 DPH_ExtTxApply 改成上行频率，正常情况下
     * 松手时 DPH_Tune(ext_rx10) 把它掰回来；一旦松手事件丢了（PTT 被别的
     * 页面吞、tx_hold 只靠 tick 兜底清），下一帧就会从 145 MHz 的上行频点
     * 起步、按 1 kHz/帧 爬向 437 MHz —— 291810 帧 ≈ 16 小时。 */
    if (d > (int32_t)DPH_EXT_JUMP_MAX10 || d < -(int32_t)DPH_EXT_JUMP_MAX10)
        return want10;

    if (d > (int32_t)DPH_EXT_STEP_MAX10)
        d = (int32_t)DPH_EXT_STEP_MAX10;
    else if (d < -(int32_t)DPH_EXT_STEP_MAX10)
        d = -(int32_t)DPH_EXT_STEP_MAX10;

    return (uint32_t)((int32_t)last_freq + d);
}

static bool DPH_ExtFreq10(uint32_t v, uint32_t *out)
{
    if (v < 2900000u || v > 130000000u)     /* 29 MHz .. 1300 MHz */
        return false;

    *out = v;
    return true;
}

/* 两个判死（帧静默 5 s / 串口掉线 6 s）共用的收尾：真把载波放掉。 */
static void DPH_ExtStopTx(void)
{
    if (gCurrentFunction != FUNCTION_TRANSMIT)
        return;

    APP_EndTransmission();          /* 尾音，置标志 */
    APP_HandleEndTransmission();    /* 标志被读走，才真的回接收 */
}

/* 频率变了，`->Band` 必须跟着变，否则"显示的 dBm"和"芯片真正在收的段"
 * 是两把尺。F3：以前全文件只有 Frequency 被赋值，Band 一直是开机那一刻
 * 抄进来的值（dph_vfo = *gRxVfo），于是：
 *   - $D 拿 dBmCorrTable[gRxVfo->Band] 做修正（BAND2 = -10，400 MHz 段的
 *     BAND5 = -1），追踪一颗 435 MHz 的星却按 145 MHz 的段修正，同一信号
 *     差 9~14 dB，看着像"这颗星特别强"；
 *   - S 表条数跟着这条曲线走，于是条数与 dBm 数字一起错；
 *   - 而静噪/功率那一路（radio.c）每次现算 FREQUENCY_GetBand(pRX->Frequency)，
 *     根本不吃 Band —— 动作对、显示错，最难查。
 * 只在"写频率"这一处同步，别处不要再单独改 Band。
 * radio.c:483 附近还有一条同类修补（它也只算了局部变量），已在那边写回。 */
static void DPH_BandSync(VFO_Info_t *vfo, uint32_t freq10)
{
    if (vfo != NULL)
        vfo->Band = (uint16_t)FREQUENCY_GetBand(freq10);
}

/* 把接收频点写进"我们正在用"的那份 VFO。
 * 借的是 dph_vfo 副本，主信道的 gEeprom.VfoInfo[] 从头到尾不被写过 ——
 * 以前写 saved_vfo（就是主信道那个结构体），主界面立刻显示成卫星频率，
 * 退出时再"恢复"一次，操作员自己的信道就凭空被动了两回。 */
static void DPH_RxStore(uint32_t freq10)
{
    if (radio_saved)
    {
        dph_vfo.pRX->Frequency = freq10;
        DPH_BandSync(&dph_vfo, freq10);
    }
    else
    {
        gRxVfo->pRX->Frequency = freq10;
        DPH_BandSync(gRxVfo, freq10);
    }
}

/* 发射频点写进"我们正在用"的那份 VFO，规则和 DPH_RxStore 一字不差。
 * FIX: 以前 DPH_TxApply / DPH_ExtTxApply 都是直接写 gRxVfo->pTX 与
 * gTxVfo->pTX，靠"调用点一定已经 SaveRadio 过"这条口头约定保命。多一个
 * 入口（比如 READY 页直接按 PTT）就会把操作员的信道改掉，而交还时
 * DPH_AudioRestore 恢复的是 saved_vfo，被污染的那份永远回不来。
 *
 * F3：这里**故意只在收发不是同一份 VFO 时**才动 Band。 VFO_Info_t 只有
 * 一个 Band 字段，而跨段卫星（2 m 上行 / 70 cm 下行）的上行频点在另一个
 * 波段上；接管期间 gRxVfo 与 gTxVfo 都指向 dph_vfo，若拿上行频点去写
 * Band，$D 的 dBmCorrTable 立刻换成上行波段，修正又错回去了。发射侧的
 * 波段本来就由 radio.c 现算（功率表按 pTX 的频点选段），不需要 Band。 */
static void DPH_TxStore(uint32_t freq10)
{
    if (radio_saved)
    {
        dph_vfo.pTX->Frequency = freq10;
        return;
    }

    gTxVfo->pTX->Frequency = freq10;
    if (gRxVfo != gTxVfo)
    {
        gRxVfo->pTX->Frequency = freq10;
        DPH_BandSync(gTxVfo, freq10);
    }
}

/* 当前"发射配置"该写哪一份。亚音这类结构体字段没法走上面的数值封装，
 * 统一从这里取，两条路径就不会再分叉。 */
static FREQ_Config_t *DPH_TxCfgs(FREQ_Config_t *pair[2])
{
    if (radio_saved)
    {
        pair[0] = dph_vfo.pTX;
        pair[1] = NULL;
        return pair[0];
    }

    pair[0] = gRxVfo->pTX;
    pair[1] = (gRxVfo != gTxVfo) ? gTxVfo->pTX : NULL;
    return pair[0];
}

/* 0x0775 的 Tone10：从发射配置里反查现在真正生效的亚音。
 * 不去维护"上次设了多少"的影子变量 —— 影子变量和 pTX 一旦分叉，就又是
 * 一份"说的"和"做的"不一致。这里读的就是 radio.c 发射时会用到的那份
 * FREQ_Config_t。 */
/* 发射配置里此刻真正装的是哪一种亚音 —— 亚音真值的**唯一**读法。
 *
 * 为什么要有这个函数：屏幕的 $Z 和协议的 0x0775 问的是同一件事（"现在带不带
 * 亚音、带的是哪一个"），以前各写一遍"从 FREQ_Config_t 反查"。两份代码今天
 * 结论一致，明天改一份忘另一份就又成了"屏幕说没有、协议说设上了"——那正是
 * 这一轮 0x0775 谎报的同构复现。两边现在都调这里。
 *
 * 返回是否 DCS；*tone10 出参是真正生效的 CTCSS（10 Hz 单位，0 = 没有）。
 * DCS 时 *tone10 也是 0，所以调用方必须看返回值，不能拿 0 当"没亚音"。 */
static bool DPH_TxCssRead(uint16_t *tone10)
{
    FREQ_Config_t *pair[2];
    FREQ_Config_t *a = DPH_TxCfgs(pair);

    *tone10 = (a->CodeType == CODE_TYPE_CONTINUOUS_TONE && a->Code < 50u)
            ? CTCSS_Options[a->Code]
            : 0u;

    return a->CodeType == CODE_TYPE_DIGITAL ||
           a->CodeType == CODE_TYPE_REVERSE_DIGITAL;
}

/* 把结构体里当前的亚音真正写进芯片（不碰 PA、不碰频率）。
 *
 * 供两处用：PTT 按下时"先写音、后开 PA"，以及 DPH_SetTone 的发射分支。
 * 同一个动作只有一个实现 —— 以前 DPH_SetTone 里另抄了一份，两处一旦分叉
 * 就是"侧键二换音"和"手机改音"各自表现不同。 */
static void DPH_ToneApplyChip(void)
{
    uint16_t tone10;

    (void)DPH_TxCssRead(&tone10);

    if (tone10 != 0u)
        BK4819_SetCTCSSFrequency(tone10);
    else
        BK4819_ExitSubAu();
}

uint16_t DOPPLER_ExtToneGet(void)
{
    uint16_t tone10;

    (void)DPH_TxCssRead(&tone10);
    return tone10;
}

/* 接收侧改频的唯一出口：芯片频合和前端 LNA 路径必须一起动。
 *
 * 原来这里全是光杆的 BK4819_SetFrequency()，只写 REG_38/39。前端 LNA 的
 * 供电（GPIO4_PIN32_VHF_LNA / GPIO3_PIN31_UHF_LNA）只在
 * RADIO_SetupRegisters() 里按当时的频点选一次（radio.c:976），之后没有任何
 * 一处再动过它。于是"进多普勒页时机器停在哪个频段"决定了整场的接收路径：
 * 从 V 段进页、再让手机把频率推到 437 MHz，430 的信号会一直从 VHF 的前端
 * 穿过去 —— 强信号照样能收到，S 表却固定少 40 dB（实测同一颗卫星、同一根
 * 天线：U 段进页印 -80，V 段进页印 -120）。
 *
 * 只在跨频段时才重选：5 Hz 地写 GPIO 会把 RSSI 回读搞乱，这正是以前
 * App 0x0602 直写 REG_38/39 踩过的坑。 */
static void DPH_PickFrontEnd(uint32_t freq10)
{
    /* 边界与 bk4829.c:902 的 BK4819_PickRXFilterPathBasedOnFrequency 一致：
     * 单位是 10 Hz，28000000 = 280 MHz。 */
    BK4819_PickRXFilterPathBasedOnFrequency(freq10);
}

/* 前端路径自愈（每 500 ms 一拍）。
 *
 * 只在"频率变了"的时候顺手选一次前端是不够的，这也是上一版修完还偶发
 * -120 的原因：接管期间有一票人会在我们背后改 LNA 供电 ——
 *
 *   · 按 PTT 发射：radio.c:1169 按**上行频率**重选一次。卫星上行普遍在
 *     2m 段的 145 MHz，那一下会把 LNA 切成 VHF；松手后如果接收频率没变，
 *     DPH_Tune 在 `freq == last_freq` 处直接早退，谁也不会把 LNA 掰回来。
 *   · 调音量 / 进菜单 / 松手回接收：走 radio.c:976 RADIO_SetupRegisters()，
 *     它按那一刻的 gRxVfo 频点重选。
 *   · 频谱页、其它 app 各自调 BK4819_PickRXFilterPathBasedOnFrequency()。
 *
 * 所以这里按芯片里真实的 GPIO 影子状态校验（BK4819_ToggleGpioOut 维护的
 * gBK4819_GpioOutState），不一致才掰回来。一致时一个寄存器都不写，不会像
 * 以前 5 Hz 直写 REG_38/39 那样把 RSSI 回读搞乱。 */
static void DPH_FrontEndHeal(uint32_t freq10)
{
    const bool want_uhf = (freq10 >= 28000000u);

    if (BK4819_IsGpioOutSet(BK4819_GPIO3_PIN31_UHF_LNA) == want_uhf
        && BK4819_IsGpioOutSet(BK4819_GPIO4_PIN32_VHF_LNA) == !want_uhf)
        return;

    BK4819_PickRXFilterPathBasedOnFrequency(freq10);
}

/* 一个频点数值是否落在芯片能接受的范围内。
 * FIX: 以前 DPH_Tune 与 DPH_RxShow 各写一遍，DPH_TxApply 干脆没有 —— 坏表项
 * 的 up10（甚至 0、或者 1 这种单位写错的）会被直接送进 BK4819_SetFrequency。 */
static bool DPH_Freq10Ok(uint32_t freq10)
{
    return freq10 >= 2900000u && freq10 <= 130000000u;
}

static void DPH_Tune(uint32_t freq)
{
    /* FIX(F-P2-7): 表里的 freq10 之前完全没有范围校验，一条坏表项（或者 App
     * 写进去的 0）就会把芯片点到 0 Hz 或者 1300 MHz 以外。29~1300 MHz 之外
     * 一律不写，宁可停在原频点上。 */
    if (!DPH_Freq10Ok(freq))
        return;

    if (freq == last_freq)
        return;

    last_freq = freq;

    DPH_PickFrontEnd(freq);
    BK4819_SetFrequency(freq);
    DPH_RxStore(freq);

    tune_count++;
}

/* ---- 频率算术的唯一入口 ---------------------------------------------
 *
 * 以前"这一刻该收多少 / 该发多少"这段算术散在五个地方各写了一遍
 * （RUN 的接收分支、RUN 的发射分支、$F、$Y、交还收尾）。每一份都得自己
 * 记住两件事：偏移是有符号的，而且单位是 Hz 到 10 Hz。漏一个 unsigned
 * 字面量，负偏移就被折成 40 亿 —— 屏幕上出现 "4714.76447" 这种四位数
 * 频率，芯片同时被点到 47 GHz（DPH_Tune 的范围校验替我们挡了一下，
 * 否则连射频都出去了）。发射一按才炸，因为只有发射那一支写错过。
 *
 * 现在只有下面两个函数做这件事，别处一律调用它们。
 */

/* Hz -> 10 Hz 单位，四舍五入。
 * C 的整数除法向零截断：-2825 / 10 得 -282，比真值小 5 Hz；一趟过境
 * 累积下来足够把上行推出对方的滤波器。 */
static int32_t DPH_Hz2Ten(int32_t hz)
{
    return (hz >= 0) ? (hz + 5) / 10 : -((5 - hz) / 10);
}

/* 按给定多普勒偏移（Hz）算出接收频点（10 Hz 单位）。 */
static uint32_t DPH_Rx10WithOff(int32_t off_hz)
{
    return (uint32_t)((int32_t)cur.freq10 + DPH_Hz2Ten(off_hz));
}

/* 按给定多普勒偏移（Hz）算出上行频点（10 Hz 单位），已做反向补偿。
 * up10 为 0（表里没有上行）时返回 0，调用方自己决定要不要动 PTT。 */
static uint32_t DPH_Tx10WithOff(int32_t off_hz)
{
    if (cur.up10 == 0u)
        return 0u;

    return (uint32_t)((int32_t)cur.up10 - DPH_Hz2Ten(DPH_TxOffset(off_hz)));
}

/* 只改"接收频率"这个数值，不碰芯片、不碰 last_freq。
 *
 * 发射中 PLL 绝对不能动（动一次对方就听到一声咔哒），可屏幕上的 RX 和
 * 下游的 $F 又必须跟着过境走。所以发射分支走这里，松手之后 DPH_Tune
 * 发现 freq != last_freq，第一拍就把芯片拉回正确频点。 */
static void DPH_RxShow(uint32_t freq10)
{
    if (!DPH_Freq10Ok(freq10))
        return;

    DPH_RxStore(freq10);
}

/* 相位切换类的调频（进预听/进尾音/开始跟踪/待机页换条目）：发射中只改数字。
 *
 * 收发共用同一组频合寄存器（REG_38/39），所以发射中写 DPH_Tune 等于把**载波**
 * 挪走。DPH_StepKey 里那句"按着 PTT 时不碰 PLL"是这一页从第一天就守着的规矩，
 * 但相位切换这四处一直是光杆 DPH_Tune：按着 PTT 等到 LOS，DPH_FinishRun →
 * DPH_PostListen 会把载波当场挪到下行频点上继续发；待机页按着 PTT 按 ▲▼ 换星，
 * 载波被挪到新那颗星的下行频率。松手分支（DOPPLER_ProcessKeys 的 release 段）
 * 本来就会按 hold_off 把芯片拉回来，所以这里跳过 PLL 不会留下错频。 */
static void DPH_TuneSafe(uint32_t freq10)
{
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        DPH_RxShow(freq10);
    else
        DPH_Tune(freq10);
}

static void DPH_SaveRadio(void)
{
    if (radio_saved)
        return;

    radio_saved    = true;
    /* Remember which VFO we are borrowing: the radio can point gRxVfo at the
     * other one while a QSO is in progress. */
    saved_vfo      = gRxVfo;
    saved_tx_vfo   = gTxVfo;
    orig_freq      = gRxVfo->pRX->Frequency;
    orig_tx        = gRxVfo->pTX->Frequency;
    orig_tx2       = gTxVfo->pTX->Frequency;
    orig_code_type = (uint8_t)gRxVfo->pTX->CodeType;
    orig_code      = gRxVfo->pTX->Code;
    orig_code_type2 = (uint8_t)gTxVfo->pTX->CodeType;
    orig_code2     = gTxVfo->pTX->Code;
    orig_squelch   = gEeprom.SQUELCH_LEVEL;
    orig_backlight = gBacklightCountdown_500ms;
    orig_speaker   = gEnableSpeaker;

    /* FIX(VFO-ISOLATE): 从这里开始，gRxVfo / gTxVfo / gCurrentVfo 全部指向
     * 私有副本 dph_vfo。之后多普勒写频率、写亚音、写上行，改的都是副本：
     *   - 主信道的 gEeprom.VfoInfo[] 保持原样，主界面不会显示卫星频率；
     *   - RADIO_ConfigureChannel() 重填 VFO 时也碰不到副本；
     *   - 交还给操作员时把指针抛掉就行，一个字段都不需要"还原"。 */
    saved_cur_vfo = gCurrentVfo;

    dph_vfo = *gRxVfo;
    /* 值拷贝会把 pRX/pTX 指回原结构体内部，必须重指到副本自己的两个
     * freq_config 上，否则写副本的 pRX 仍然是在改主信道。 */
    dph_vfo.pRX = dph_vfo.FrequencyReverse ? &dph_vfo.freq_config_TX
                                           : &dph_vfo.freq_config_RX;
    dph_vfo.pTX = dph_vfo.FrequencyReverse ? &dph_vfo.freq_config_RX
                                           : &dph_vfo.freq_config_TX;

    gRxVfo      = &dph_vfo;
    gTxVfo      = &dph_vfo;
    gCurrentVfo = &dph_vfo;
}

/* FIX(VFO-ISOLATE): 把指针抢回来。
 *
 * RADIO_SelectVfos()（app.c 里 gFlagReconfigureVfos 分支）会把 gRxVfo 重新
 * 指向 gEeprom.VfoInfo[RX_VFO]，紧随其后的 RADIO_SetupRegisters(true) 就用
 * 主信道的频点去点芯片。而 last_freq 里还记着卫星频点，下一次 DPH_Tune()
 * 判定"频率没变"直接早退 —— 芯片和屏幕从此各说各话，直到整段过境跑完。
 *
 * 每个 10 ms tick 开头对一次指针，是阻挡所有外部重排路径（改设置、切信道、
 * 双守切换、菜单退出）的唯一可靠位置。 */
static void DPH_GuardVfo(void)
{
    if (!radio_saved || gRxVfo == &dph_vfo)
        return;

    gRxVfo      = &dph_vfo;
    gTxVfo      = &dph_vfo;
    gCurrentVfo = &dph_vfo;
    last_freq   = 0;                    /* 逼下一次 DPH_Tune() 真写芯片 */

    /* 发射中不动频合：BK4819 正在出载波，这时候重写频率会把上行推歪，
     * 运气不好还会打断发射（操作员看到的就是"一按 PTT 就出问题"）。
     * 指针抢回来就够了，频率等发射结束由 DPH_Tune() 补。 */
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        return;

    DPH_PickFrontEnd(dph_vfo.pRX->Frequency);
    BK4819_SetFrequency(dph_vfo.pRX->Frequency);
}

static void DPH_AudioOpen(void)
{
    DPH_SaveRadio();

    gEeprom.SQUELCH_LEVEL = 0;                     /* squelch fully open */
    RADIO_ConfigureSquelchAndOutputPower(gRxVfo);
    BK4819_SetupSquelch(gRxVfo->SquelchOpenRSSIThresh,
                        gRxVfo->SquelchCloseRSSIThresh,
                        gRxVfo->SquelchOpenNoiseThresh,
                        gRxVfo->SquelchCloseNoiseThresh,
                        gRxVfo->SquelchCloseGlitchThresh,
                        gRxVfo->SquelchOpenGlitchThresh);

    gEnableSpeaker = true;
    AUDIO_AudioPathOn();
}

static void DPH_AudioRestore(void)
{
    if (!radio_saved)
        return;

    /* FIX(VFO-ISOLATE): 先把指针还给操作员，再谈频率。
     * 下面那些 orig_* 的还原现在是幂等的（主信道根本没被写过），留着是为了
     * 挡住"接管期间外部路径改动过主信道"的历史脏值。 */
    gRxVfo      = saved_vfo;
    gTxVfo      = saved_tx_vfo;
    gCurrentVfo = saved_cur_vfo ? saved_cur_vfo : saved_vfo;

    /* Frequency first: the squelch thresholds come from a per-band table
     * selected by FREQUENCY_GetBand(pRX->Frequency), so restoring them while
     * the VFO still sits on 145.8 MHz would load VHF thresholds for a UHF
     * channel (or vice versa). */
    saved_vfo->pRX->Frequency = orig_freq;
    saved_vfo->pTX->Frequency = orig_tx;
    saved_vfo->pTX->CodeType  = (DCS_CodeType_t)orig_code_type;
    saved_vfo->pTX->Code      = orig_code;

    /* The other VFO is borrowed too: the uplink value and its tone were
     * written into gTxVfo so PTT from any screen transmits correctly, and
     * leaving them there would silently retune the operator's other channel. */
    if (saved_tx_vfo != saved_vfo)
    {
        saved_tx_vfo->pTX->Frequency = orig_tx2;
        /* 两个 VFO 的亚音是各自存的，不能互相顶替：否则交还之后另一个信道
         * 的亚音被悄悄换成这个信道的，对方收不到还以为是自己的问题。 */
        saved_tx_vfo->pTX->CodeType  = (DCS_CodeType_t)orig_code_type2;
        saved_tx_vfo->pTX->Code      = orig_code2;
    }

    /* 芯片必须跟着"刚被还原的那个 VFO"走。跑这段的时候 gRxVfo 可能已经被
     * 切到另一个 VFO 上（交叉波段 / 双守），拿 gRxVfo 的频点去点芯片，等于
     * 把刚恢复好的信道又扔了：屏幕写着 A、实际收在 B，谁也查不出来。 */
    DPH_PickFrontEnd(saved_vfo->pRX->Frequency);
    BK4819_SetFrequency(saved_vfo->pRX->Frequency);

    gEeprom.SQUELCH_LEVEL = orig_squelch;
    RADIO_ConfigureSquelchAndOutputPower(gRxVfo);
    BK4819_SetupSquelch(gRxVfo->SquelchOpenRSSIThresh,
                        gRxVfo->SquelchCloseRSSIThresh,
                        gRxVfo->SquelchOpenNoiseThresh,
                        gRxVfo->SquelchCloseNoiseThresh,
                        gRxVfo->SquelchCloseGlitchThresh,
                        gRxVfo->SquelchOpenGlitchThresh);

    /* 芯片刚刚被跳到恢复后的频率上，缓存必须跟着改，否则下一次
     * DPH_Tune() 可能因为"频率没变"直接返回，芯片和缓存从此错开。 */
    last_freq = saved_vfo->pRX->Frequency;

    gEnableSpeaker            = orig_speaker;
    gBacklightCountdown_500ms = orig_backlight;
    gUpdateStatus             = true;
    radio_saved               = false;
}

/* ------------------------------------------------------------------ */
/* entry helpers                                                      */
/* ------------------------------------------------------------------ */

static uint32_t DPH_EditValue(void)
{
    uint32_t v = 0;
    uint8_t  i;

    for (i = 0; i < edit_len; i++)
        v = v * 10u + edit_buf[i];

    return v;
}

/* HHMMSS -> seconds, or -1 when the field is not a valid time. */
static int32_t DPH_EditTime(void)
{
    uint32_t v;
    uint32_t hh;
    uint32_t mm;
    uint32_t ss;

    if (edit_len != 6u)
        return -1;

    v  = DPH_EditValue();
    hh = v / 10000u;
    mm = (v / 100u) % 100u;
    ss = v % 100u;

    if (hh > 23u || mm > 59u || ss > 59u)
        return -1;

    return (int32_t)(hh * 3600u + mm * 60u + ss);
}

/* MMDDHHMMSS -> day number + seconds of day, -1 when out of range. The clock
 * needs a date now that the countdown can span more than a day. */
static int32_t DPH_EditClock(uint32_t *days_out)
{
    /* FIX: 先把 edit_len 判掉，再读 edit_buf。以前是先读十个字节再判长度，
     * 上一轮只敲了 5 位就退出时，后 5 位是上一轮残留的数字，读出来照样能过
     * 后面的范围检查，日期就静默错成别的日子。 */
    uint8_t mo, dd, hh, mi, ss;

    if (edit_len != 10u)
        return -1;

    mo = (uint8_t)(edit_buf[0] * 10u + edit_buf[1]);
    dd = (uint8_t)(edit_buf[2] * 10u + edit_buf[3]);
    hh = (uint8_t)(edit_buf[4] * 10u + edit_buf[5]);
    mi = (uint8_t)(edit_buf[6] * 10u + edit_buf[7]);
    ss = (uint8_t)(edit_buf[8] * 10u + edit_buf[9]);

    {
        /* FIX: 以前只判 dd ∈ [1,31]，于是 02/31 会被 DPH_Days 的 cum 表顺延成
         * 3 月 3 日，操作员输入的日期与实际存进去的差好几天，倒计时整体偏。
         * 按月份表校验，2 月按闰年给 29。 */
        static const uint8_t mdays[12] = {31, 29, 31, 30, 31, 30,
                                          31, 31, 30, 31, 30, 31};

        if (mo < 1u || mo > 12u)
            return -1;
        if (dd < 1u || dd > mdays[mo - 1u])
            return -1;
    }
    if (hh > 23u || mi > 59u || ss > 59u)
        return -1;

    {
        /* FIX(F-P2-9): 空表的时候 hdr.date 是 0，年份被算成 2000 年；跟手机
         * 对完时之后天数差二十几年，倒计时、深空、日期全跟着错，而且屏幕上
         * 看不出来。表头里没有可用年份时退回编译期年份（DPH_YEAR_FALLBACK）。 */
        uint8_t yy = (uint8_t)((hdr.date >> 9) & 0x7Fu);

        if (yy == 0u)
            yy = DPH_YEAR_FALLBACK;

        *days_out = DPH_Days(yy, mo, dd);
    }

    return (int32_t)(hh * 3600u + mi * 60u + ss);
}

/* One key press of the F+6 power step. The menu offers seven levels plus a
 * user-defined one; skip the user slot so a single key can always walk the
 * whole ladder. */
/* Biggest to smallest. The raw OUTPUT_POWER numbering is not monotonic
 * (LOW1..LOW5 then MID then HIGH), so walking it directly jumps around. */
static const uint8_t power_order[] =
{
    OUTPUT_POWER_HIGH, OUTPUT_POWER_MID, OUTPUT_POWER_LOW1
};

static void DPH_CyclePower(void)
{
    uint8_t cur_p = gRxVfo->OUTPUT_POWER;
    uint8_t i;
    uint8_t p = power_order[0];

    for (i = 0; i < (uint8_t)(sizeof(power_order)); i++)
    {
        if (power_order[i] == cur_p)
        {
            p = power_order[(i + 1u) % (uint8_t)(sizeof(power_order))];
            break;
        }
    }

    gRxVfo->OUTPUT_POWER = p;

    /* Re-run the PA setup so the change takes effect while keyed. */
    if (gCurrentFunction == FUNCTION_TRANSMIT)
        RADIO_SetTxParameters();

    gUpdateStatus  = true;
    gUpdateDisplay = true;
}

/* 3 = 接收带宽。只有两档：25 kHz（BANDWIDTH_WIDE=0）与 12.5 kHz
 * （BANDWIDTH_NARROW=1）。写两份配置再落芯片，理由同 DPH_SetTone：借来的
 * 两个 VFO 都得跟着走，否则发射时 PA 那条路读到的还是旧档。
 * 发射中走 RADIO_SetTxParameters()：它内部会 BK4819_SetFilterBandwidth，
 * 而且会重下 PA 参数，比单独改滤波器更稳（与 6 键的收尾一致）。 */
static void DPH_CycleBandwidth(void)
{
    uint8_t bw;

    /* CHANNEL_BANDWIDTH 挂在 VFO_Info_t 上（不是 FREQ_Config_t），所以这里
     * 改的是两份 VFO —— 借来的 dph_vfo 就在 gRxVfo/gTxVfo 后面，退页时
     * DPH_AudioRestore 把指针还回去，操作员自己那份一个字都没动。
     * 以 gRxVfo 为准：它就是 DPH_GuardVfo 每拍盯着的那一份。 */
    bw = (gRxVfo->CHANNEL_BANDWIDTH == BANDWIDTH_NARROW) ? BANDWIDTH_WIDE
                                                         : BANDWIDTH_NARROW;

    gRxVfo->CHANNEL_BANDWIDTH = bw;
    if (gTxVfo != NULL)
        gTxVfo->CHANNEL_BANDWIDTH = bw;

    if (gCurrentFunction == FUNCTION_TRANSMIT)
    {
        RADIO_SetTxParameters();
    }
    else
    {
        BK4819_SetFilterBandwidth((BK4819_FilterBandwidth_t)bw, false);
    }

    gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
    gUpdateDisplay = true;
}

static const char *DPH_PowerText(void)
{
    /* USER 档（OUTPUT_POWER_USER）的真实功率不是"用户随便定"，而是
     * radio.c 里现查 gSetting_set_pwr 得到的：那条路径
     * `currentPower = pInfo->OUTPUT_POWER; if (currentPower == OUTPUT_POWER_USER)
     *  currentPower = gSetting_set_pwr; else currentPower--;` 再拿它去
     * 0x100D0 + Band*16 + Op*3 的表里取校准值 —— 即 gSetting_set_pwr 的
     * 0..6 直接就是 LOW1..LOW5 / MID / HIGH 的索引。
     * F6：以前这里对 USER 只印 "USER"，屏幕说 USER、机器在发 5 W，
     * 操作员没法知道功率多大。现在按同一张顺序表印实际档位；表顺序照抄
     * ui/main.c 的 pwr_long[]，别在这里另造一套瓦数。 */
    static const char *const pwr_text[7] = {
        "1W", "500m", "250m", "125m", "20m", "2.5W", "5W"
    };
    uint8_t pwr;

    switch (gRxVfo->OUTPUT_POWER)
    {
        case OUTPUT_POWER_HIGH: return "5W";
        case OUTPUT_POWER_MID:  return "2.5W";
        case OUTPUT_POWER_LOW1: return "1W";
        case OUTPUT_POWER_LOW2: return "500m";
        case OUTPUT_POWER_LOW3: return "250m";
        case OUTPUT_POWER_LOW4: return "125m";
        case OUTPUT_POWER_LOW5: return "20m";
        default:                break;
    }

    pwr = gSetting_set_pwr;
    if (pwr > 6u)
        pwr = 6u;

    return pwr_text[pwr];
}

static void DPH_EditCommit(void)
{
    int32_t t;
    uint32_t counted;
    int32_t  real;
    int32_t  ppm;

    /* the clock entry carries a date, the calibration entries do not */
    if (edit_mode == 1u)
    {
        uint32_t days;
        int32_t  ts;

        ts = DPH_EditClock(&days);
        if (ts < 0)
        {
            edit_mode      = 0u;
            edit_len       = 0u;
            gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
            gUpdateDisplay = true;
            return;
        }

        DPH_ClockSet(days, (uint32_t)ts);
        edit_mode      = 0u;
        edit_len       = 0u;
        gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
        gUpdateDisplay = true;
        return;
    }

    t = DPH_EditTime();

    if (t < 0)
    {
        edit_mode      = 0u;
        edit_len       = 0u;
        gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
        gUpdateDisplay = true;
        return;
    }

    if (edit_mode == 2u)
    {
        /* the operator is standing there: record the real start time and
         * start counting against the scheduler ticks, which are derived from
         * the same crystal we are measuring */
        cal_real0 = (uint32_t)t;
        cal_tick0 = SCHEDULER_GetTick10ms();
        cal_run   = true;
        sub       = 2u;
    }
    else if (edit_mode == 3u && cal_run)
    {
        counted = (SCHEDULER_GetTick10ms() - cal_tick0) / 100u;
        real    = t;                /* the operator types how long it really was */

        if (counted >= 60u && real >= 60 && real < 86400)
        {
            /* FIX: 中间量用 int64。|real - counted| 超过 2147 秒时 int32 乘法
             * 冲过 2^31（例：counted=60、操作员输成 00:59:59），溢出后的乱码
             * 被钳到 ±20000 存进 flash，时钟按 2% 漂，校准页报的数与真正生效
             * 的数也不是一回事。 */
            ppm = (int32_t)(((int64_t)real - (int64_t)counted) * 1000000
                            / (int64_t)counted);

            /* 这里原来还有一层 ±100000 的钳位，与 DPH_SaveCal 的钳位重复，
             * 而且两层都不等于硬件真正能修的 ±76 ppm。现在只有一处钳位
             * （DPH_SaveCal 里的 DPH_PPM_MAX），返回值就是实际生效值。
             * FIX(DATA-TRUTH): 返回值是 DPH_PPM_NONE 表示 flash 没写成功 ——
             * 这时不能报"校好了"的双短音，用一个明确不同的单长音告诉操作员
             * "时间校准没存上，重来"。 */
            if (DPH_SaveCal(ppm) == DPH_PPM_NONE)
                gBeepToPlay = BEEP_1KHZ_60MS_OPTIONAL;
            else
                gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
            cal_run = false;
        }
    }

    edit_mode = 0u;
    edit_len  = 0u;
    gUpdateDisplay = true;
}

/* ------------------------------------------------------------------ */
/* state machine                                                      */
/* ------------------------------------------------------------------ */

static void DPH_Enter(void)
{
    last_freq    = 0;
    ui_div       = 0;
    dph_seeded   = false;
    hold_off     = 0;          /* 手动微调不跨条目、不跨进页 */
    /* 这里千万不能清 radio_saved：接管时 SetExtControl 已经先把操作员的
     * 原始信道存好了一份，而从主界面被自动接管的那条路是
     * DOPPLER_Start() -> DPH_Enter()，ExtPush 这会儿可能已经把上行星下
     * 的频点写进 VFO 了。清掉再抓一遍，存下来的就是手机的值，交还时
     * 恢复出来的东西根本不是操作员原来的信道。DPH_AudioRestore() 结束
     * 时会把 radio_saved 归零，正常重进页面照样能重新存一份。 */
    sub          = 0;
    edit_mode    = 0;
    edit_len     = 0;
    auto_armed   = false;
    auto_prepped = false;
    auto_alert   = 0;
    tx_div       = 0;
    tx_hold      = false;
    tx_grace     = 0;
    cal_run      = false;
    RADIO_SignalReset();     /* 上一趟过境的读数不该参与这一趟 */

    DPH_LoadCal();
    table_ok = DPH_LoadHeader();

    if (table_ok)
    {
        /* Must run before LoadEntry: it writes cur.up10 and the tone into
         * pTX, so saving afterwards records the polluted values and the
         * restore on exit becomes a no-op. */
        DPH_SaveRadio();

        sel = DPH_FindNext();
        if (!DPH_LoadEntry(sel))
        {
            table_ok = false;
        }
    }

    phase = table_ok ? DPH_READY : DPH_EMPTY;

    if (table_ok && !ext_ctrl)
        DPH_Tune(cur.freq10);

    gUpdateDisplay = true;
}

/* 主机写完表（0x0760 擦 / 0x0762 写）之后，把 RAM 里的视图重新对准 flash。
 *
 * 以前 DPH_LoadHeader() 全工程只有 DPH_Enter() 一个调用点：PC 端写完、回读
 * 逐字节一致，屏幕上却还是"进页面那一刻"的旧表，必须退页再进才更新 —— 这就
 * 是"写表成功、电台里还是旧星历"的另一半原因（另一半是擦除校验只探 1 字节）。 */
void DOPPLER_ReloadTable(void)
{
    table_ok = DPH_LoadHeader();

    if (!table_ok)
    {
        /* 表头被擦掉或写坏：除了正在跑的那一趟，不要再假装有表。 */
        if (phase == DPH_READY || phase == DPH_DONE || phase == DPH_EMPTY
            || phase == DPH_PRE || phase == DPH_POST)
            phase = DPH_EMPTY;
        gUpdateDisplay = true;
        return;
    }

    /* FIX(信道污染): 页面没开着的时候不能在这里装条目。
     *
     * DPH_LoadEntry 会写发射频点和亚音，而 DPH_TxStore / DPH_RxStore /
     * DPH_SetTone 三个封装都是 `radio_saved ? 写私有副本 : 写 gRxVfo 本体`。
     * gRxVfo 本体就是 gEeprom.VfoInfo[]：操作员主界面的信道当场变成卫星的
     * 上行频点和表里那颗亚音，存一次信道就永久落盘。而 DPH_AudioRestore
     * 因为压根没存过东西，是空操作 —— 没有任何还原路径。
     *
     * DPH_Enter 里那句"必须先 DPH_SaveRadio 再 LoadEntry"就是在防这件事，
     * 当时只有一个入口所以没事；P1-2 加了当场重载，等于开了第二个入口。
     * 同一条注释在 DPH_FinishRun 里也数落过这个洞（原 2095 行附近），
     * 只是换了个触发路径。
     *
     * phase == DPH_OFF 就是"从没进过页面"：这里只更新"有没有表"这一个事实
     * （table_ok 与 dph_tbl_err 都是 DPH_LoadHeader 填的），条目留给下一次
     * DPH_Enter 去装，那条路上第一步就是 SaveRadio。 */
    if (phase == DPH_OFF)
        return;

    /* 过境正在进行（RUN）、人正停在预听/尾音页（PRE/POST），或手机接管中，
     * 都不换 cur：那一趟的 t0、手动拧的 hold_off 和条目是一对，换掉等于半途
     * 跳到另一颗星；接管时 PLL 归手机，固件不该抢。 */
    if (phase == DPH_RUN || phase == DPH_PRE || phase == DPH_POST || ext_ctrl)
    {
        gUpdateDisplay = true;
        return;
    }

    /* 剩下的都是"页面开着"的情况，但开着不等于借到了信道：
     * 空表页（DPH_EMPTY）是 LoadHeader 失败后直接设的，那次 DPH_Enter 里
     * DPH_SaveRadio 被 `if (table_ok)` 整段跳过；DONE 页则在 DPH_AudioRestore
     * 之后 radio_saved 已经归零。这两种状态下接下来要装的条目会写到真信道，
     * 所以先按 DPH_Enter 同一个顺序把信道借过来 —— 它是幂等的
     * （`if (radio_saved) return`），交还路径本来就会调 DPH_AudioRestore 还原。 */
    if (!radio_saved)
        DPH_SaveRadio();

    sel = DPH_FindNext();
    if (!DPH_LoadEntry(sel))
    {
        table_ok = false;
        phase    = DPH_EMPTY;
        gUpdateDisplay = true;
        return;
    }

    if (phase != DPH_EXT)
        phase = DPH_READY;

    /* 回到 READY 就得让屏幕上的频点和芯片对上：last_freq 清掉，逼下一次
     * DPH_Tune 真去写寄存器。发射中不动 PLL。 */
    if (gCurrentFunction != FUNCTION_TRANSMIT)
    {
        last_freq = 0;
        DPH_Tune(cur.freq10);
    }

    gUpdateDisplay = true;
}

static void DPH_BeginRun(void)
{
    /* 已经开始跑了，"武装"这个事实就该在这里归零 —— 放在 table_ok 判断之前，
     * 这样任何调用路径都不会留下一枚还在倒计时的 bit3。原来只有定时那条路
     * 在调用前自己清三个变量，手动按 M 这条路不清，于是提前手动开始时
     * 0x076A 还报"在倒计时"，手机上"电台在等 AOS"就一直挂着。 */
    auto_armed   = false;
    auto_prepped = false;
    auto_alert   = 0;

    if (!table_ok)
        return;

    DPH_AudioOpen();

    last_freq = 0;
    t0_10ms   = SCHEDULER_GetTick10ms();
    ui_div    = 0;
    phase     = DPH_RUN;

    /* Starting the run is a human action, so it is never on the second: if the
     * clock is set and the pass has already begun, slide the origin back by the
     * time that has been missed. Otherwise a start a minute or two late would
     * replay the beginning of the curve and never show the peak, which looks
     * exactly like the table carrying the wrong elevations. */
    {
        int32_t d = DPH_AosDelta();

        if (d < 0 && (uint32_t)(-d) < cur.dur_s)
            t0_10ms -= (uint32_t)(-d) * 100u;
        /* FIX(EARLY-START): 原来只处理"开始晚了"，AOS 之前就按 M 时 t0 落在
         * 未来，而 elapsed 是 uint32 —— 减法回绕成四十多亿，整趟曲线从头开跑：
         * 真 AOS 时已经跑到第 d 秒（437 MHz 上差几 kHz，什么都收不到），LOS
         * 也提前 d 秒收摊。预听页存在的理由恰恰是"折射让信号早到"，所以这条
         * 是"把时间轴摆到真 AOS 上"的一半：把原点**往后**推 d 秒，DPH_RunElapsed
         * 在到达 AOS 之前一直返回 0（停在第 0 个样点 = AOS 当刻的偏移）。
         * 上限用 dur_s：表里隔天的条目 d 是几万秒，推过去等于把整趟跳过。 */
        else if (d > 0 && (uint32_t)d <= cur.dur_s)
            t0_10ms += (uint32_t)d * 100u;
    }

    DPH_TuneSafe(cur.freq10);
    /* 开始跟踪这一跳以前只在调用方（MENU 分支）里响一声，现在两条入口
     * （手动按 M / 定时到点）都从这里出去，响声收到这里来，别各写一份。 */
    gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
    gUpdateDisplay = true;
}

/* A → B：预听。静噪全开、喇叭接通，频点停在**数组第一个样点**（AOS 那一刻的
 * 偏移），多普勒定时器不跑。这一相存在的理由是物理的：大气折射让信号早于
 * 几何 AOS 出现，"时间一到才开始"就少听头几秒到几十秒。
 *
 * 不动 t0_10ms：预听期间手动拧过的频率不该把跟踪的时间轴一起带走。按 M 进
 * RUN 时 DPH_BeginRun 重新起算，并照旧按"AOS 已经过了多少"回退原点。 */
static void DPH_PreListen(void)
{
    if (!table_ok)
        return;

    DPH_AudioOpen();

    hold_off = DPH_Sample(0u);
    DPH_TuneSafe(DPH_Rx10WithOff(hold_off));

    phase          = DPH_PRE;
    gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
    gUpdateDisplay = true;
}

/* B → A：预听页按 EXIT 退回就绪，保住选好的那颗星。
 * 预听页要么是 T-60 s 自动送进来的，要么是提前十几分钟自己长按 M 进来的；
 * 想反悔时如果只有"退页 + 彻底还原"一条路，就得重新 F+0、重新选星、重新
 * 长按 M —— 在剩几十秒的窗口里做这一套是别扭的。
 *
 * 音频通路上来就打开了（DPH_PreListen 里 DPH_AudioOpen），退回去必须收，
 * 否则就绪页在主界面式静噪全开着听底噪。借来的 VFO 则要留住（页面还要用它），
 * 所以照 SetExtControl 交还那处的顺序：先还原、再重存一份基线。 */
static void DPH_BackToReady(void)
{
    DPH_AudioRestore();
    DPH_SaveRadio();

    DPH_SetTone(cur.ctcss10);
    if (cur.up10 != 0u)
        DPH_TxStore(cur.up10);

    hold_off       = 0;
    last_freq      = 0;                    /* 逼下一次 Tune 真写芯片 */
    phase          = DPH_READY;

    /* 武装作废：这一趟已经明确不跟了，留着一个 ARMED 到 AOS 会自己再开跑。 */
    auto_armed     = false;
    auto_prepped   = false;
    auto_alert     = 0;

    DPH_TuneSafe(cur.freq10);
    gBeepToPlay    = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;   /* 与"开跑"的单响区分 */
    gUpdateDisplay = true;
}

/* C → D：尾音保持。数组跑完不等于收完，折射尾巴上的信号还在 LOS 那个偏移
 * 附近。频率停在**最后一个样点**，静噪、喇叭、借来的信道一个都不还原
 * （还原是 DPH_Leave 的事，只有它把信道还给操作员），操作员可以继续 ▲▼
 * 微调、按 PTT 回叫。 */
static void DPH_PostListen(void)
{
    hold_off = DPH_Sample((uint16_t)(cur.pts - 1u));
    DPH_TuneSafe(DPH_Rx10WithOff(hold_off));

    phase          = DPH_POST;
    gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
    gUpdateDisplay = true;
}

/* ▲▼ 的三件事（就绪页里 ▲▼ 选过境，在下面的 switch 里，不走这条）：
 *   预听 / 尾音 → 手动改接收频点，一格 100 Hz
 *   跟踪中     → 整条曲线往前/往后挪 1 s
 *
 * 关于"防抖"：键的抖动在 keyboard.c 的扫描计数器里已经吃掉，app.c 只在
 * **按下沿**和**连发**两种事件上调进来（ProcessKeys 开头还有一道
 * `if (!bKeyPressed) return;`）。所以这里每收到一次调用就是一个明确动作，
 * 不需要、也不应该再加一层自己的计时器 —— 再加一层只会让连发手感变成
 * "时快时慢"，那是主界面调频最难用的毛病。 */
/* 当前 ▲▼ 一格挪多少拍。nudge_s 由数字键 1 在 1/2/5/10 之间循环，
 * 0（还没初始化）按 1 s 处理，免得任何路径上出现"一格 0 拍"的死键。 */
static uint32_t DPH_NudgeTicks(void)
{
    return (uint32_t)((nudge_s == 0u) ? 1u : nudge_s) * 100u;
}

static void DPH_StepKey(KEY_Code_t Key)
{
    /* 方向按操作员的直觉来：**右键（▼）是往前走**，左键（▲）往后退。
     * 原来 ▲ 是 +1，他上手的第一反应是"反了" —— 遥控器上左快退右快进这套
     * 直觉在这儿不成立，跟踪页屏幕左边写着的是"距 LOS 还剩多少"，往右按
     * 就是把这行数字吃掉。只有 RUN 的时间轴用这个符号；就绪页的 ▲▼ 是换
     * 条目，走 ProcessKeys 里另一条分支，跟这里无关。 */
    int32_t dir = (Key == KEY_UP) ? -1 : 1;

    /* 校时/校准/信息子页里 ▲▼ 不是调频键：那几个页面正在用方向键干别的
     * （打字、选字段），偷偷在背后拧芯片是另一种"屏和芯片各说各话"。 */
    if (sub != 0u)
        return;

    if (phase == DPH_RUN)
    {
        uint32_t total = (uint32_t)cur.dur_s * 100u;
        int32_t  step  = (int32_t)DPH_NudgeTicks();
        int32_t  el;

        /* 按晚了 3 s，就把曲线往前挪 3 s；计时晶振残差同理。挪的是原点，
         * 不是频率值 —— 偏移还是按数组查，查的是挪过之后的那个时刻。 */
        el = (int32_t)(SCHEDULER_GetTick10ms() - t0_10ms) + dir * step;

        /* 区间**严格**是 [0, total-1]，两头都不许出界。
         *
         * 上界留最后一格：一按就跳进尾音页太奇怪。
         * 下界是 0：以前这里允许负，理由是"AOS 之前手动开始的那一段，t0 落在
         * 未来，el 本来就是负的"，按一下能把提前量缩一格。代价是操作员能一路
         * 拧到 -100000 s（t0 越推越远，$L 显示成 -10:02 这种比整趟还大的数），
         * 那是块没人会读的屏幕，而且和"距 LOS 还剩多少"这个口径打架。
         * 现在过界就**停住**，不反弹、不跳页：el 到 0 之后再按 ▼ 什么也不做，
         * 到 total-1 之后再按 ▲ 也一样 —— 屏上的数字会停住，这就够了。
         * 代价（操作员已确认接受）：提前开始的那几秒提前量，一按 ▼ 就归零。
         *
         * 必须**有符号**比：(uint32_t)el 在 el 小于 0 时会变成 40 亿级，
         * 恒 >= total，于是被上界钳成 total-1，下一拍 tick 立刻判到点，
         * 直接跳进尾音页 —— 操作员只看到"按一下左右键就退出了"。（E5） */
        if (el >= (int32_t)total)
            el = (int32_t)total - 1;
        if (el < 0)
            el = 0;

        /* 负 el 直接赋给 uint32 是对的：模运算下 now - (uint32_t)el 等于
         * now + |el|，也就是原点被推到未来。 */
        t0_10ms        = SCHEDULER_GetTick10ms() - (uint32_t)el;
        gUpdateDisplay = true;
        return;
    }

    /* 其余相位不响应 ▲▼。预听/尾音就停在 AOS / LOS 那一点上：那一段里
     * 多普勒本身只变化几百赫兹，FM 的捕捉效应足够吃掉，不需要操作员在
     * 倒计时里再拧一个手动偏移。原来那 ±100 Hz/格 的手动档已经删掉 ——
     * 它唯一的用处是"表算歪了"时救场，而那种情况该回就绪页换条目。
     *
     * 就绪页的 ▲▼ 是换条目（count > 1 时），走 ProcessKeys 里另一条分支，
     * 到不了这里；只有一趟过境表时按 ▲▼ 什么也不做，也不响。 */
}

static void DPH_FinishRun(void)
{
    /* 手机还握着频点时不进尾音页：那一页的 ▲▼ 会去拧一个不属于我们的频率。
     * 也**不能**在这里 DPH_AudioRestore()：它末尾把 radio_saved 归零，而
     * DPH_RxStore/DPH_TxStore/DPH_SetTone 三个封装都是
     * `radio_saved ? 写私有副本 : 写 gRxVfo 本体` —— 归零之后每一帧 0x076C
     * 就把手机推的频点直接写进操作员那个信道本体（gRxVfo 指向
     * gEeprom.VfoInfo[]，会被存盘），而且 GuardVfo 因 radio_saved 已假而不再
     * 抢回来。还原交给交还路径（SetExtControl(false) 和 DPH_Leave），
     * 它们本来就会调同一个函数。这条分支保持原样：73! 停 3 s 自动退页。 */
    if (ext_ctrl)
    {
        phase          = DPH_DONE;
        ext_done_until = SCHEDULER_GetTick10ms() + 300u;
        gUpdateDisplay = true;
        return;
    }

    /* FIX(尾音不提前还原信道)：原来这里第一件事就是 DPH_AudioRestore()，
     * 于是 LOS 一到静噪关回去、喇叭断开、信道还给操作员，而操作员这时候
     * 恰恰还在听尾巴。还原只该发生在离开这一页的时候。 */
    DPH_PostListen();
}

static void DPH_Leave(void)
{
    /* 侧键一（SO-50）还按着的时候退页：抬起事件到不了这一页（app.c 只在
     * 多普勒页拦 SIDE1），不在这里收尾就是"整台电台一直发着"。
     * 退页必须先强行把 PTT 当成已松开——否则 DPH_So50Release 会看到
     * ptt_down 还挂着、认为"另一个键还在按"，载波就跟着页面一起退不掉。 */
    ptt_down = false;
    DPH_So50Release();

    DPH_AudioRestore();
    /* 退页就是放弃这一趟：定时开始的三个变量必须跟着归零。
     * armed 分支只认 READY/PRE，phase=OFF 之后它本来就再也不会点火，可
     * DOPPLER_ExtState 的 bit3 是无条件按 auto_armed 报的 —— 不清的话
     * 0x076A/0x0773 会一直对着手机和 PC 说"电台在等 AOS"，而电台已经在主界面
     * 上了。症状与 DPH_BeginRun 注释里那条一模一样，只是换了个入口。
     * 抢屏那条路（tick 里 F-P1-6 的 READY+armed 分支）在调到这里之前就
     * return 了，定时开始不会被侧键作废。 */
    auto_armed   = false;
    auto_prepped = false;
    auto_alert   = 0;
    menu_tap_pending = false;   /* 挂起的短按 M 不带出这一页 */
    /* 不清 ext_ctrl 的话：页面退掉了，可 DOPPLER_ExtActive() 仍然成立，
     * 下一拍 10 ms tick 的自动抢页又把这一页拉回来，表现就是"按 EXIT
     * 退不出去"。ext_page_on 留着，那是 App 自己的偏好。 */
    ext_ctrl = false;
    phase = DPH_OFF;

    /* FIX(KEYLOCK): 进来时替他解开的锁，出去时锁回去。 */
    if (orig_key_lock)
    {
        gEeprom.KEY_LOCK = true;
        orig_key_lock    = false;
    }

    GUI_SelectNextDisplay(DISPLAY_MAIN);
    gUpdateStatus = true;
}

void DOPPLER_Start(void)
{
    /* 进页/回页要区分清楚：下面 nudge_s 复位与"拨到 5 W"只在真正从页外进来时
     * 做。DPH_Enter() 会把 phase 改成 READY/EMPTY，所以必须在它之前定格。 */
    const bool fresh_entry = (phase == DPH_OFF);

    /* A leftover keypad lock swallows every key before it can reach this
     * page, which looks exactly like a frozen radio. This page is all
     * direct keys, so the lock has to be off for it to be usable at all. */
    orig_key_lock = fresh_entry ? gEeprom.KEY_LOCK : orig_key_lock;

    /* 进这一页就把 ▲▼ 步进恢复成出厂值 1 s：上一趟为了抓折射尾巴设成 10 s，
     * 下一颗星一按 ▲ 直接跳过 10 s，那是灾难性的手感（而且没有任何提示）。 */
    if (fresh_entry)
    {
        nudge_s          = 1u;
        menu_tap_pending = false;   /* 上一趟退出时按着没松的 M 不能带进来 */
    }

    if (gEeprom.KEY_LOCK)
    {
        gEeprom.KEY_LOCK = false;
        gUpdateStatus    = true;
    }

    DPH_Enter();

    /* FIX(P1-POWER-LEAK): 拨到最高档 5 W 必须放在 DPH_Enter() **之后**。
     *
     * DPH_Enter() 里的 DPH_SaveRadio() 才把 gRxVfo / gTxVfo 指到借来的
     * dph_vfo 上。这两行放在前面时改的是操作员自己那份
     * gEeprom.VfoInfo[]：而 DPH_SaveRadio() 的 orig_* 里没有 OUTPUT_POWER
     * 这一项，DPH_AudioRestore() 也就无从还原，于是"进一次过境页，这个信道
     * 就永久变成 5 W"（下次在这个信道上发射真的就是 5 W）。原来那句注释
     * 描述的正是现在这个顺序的行为，代码只是执行早了。
     *
     * radio_saved 判断不能省：表无效时 DPH_Enter() 不会调 DPH_SaveRadio()，
     * 指针还指着操作员的信道，那时候写功率就又漏回去了。 */
    if (fresh_entry && radio_saved)
    {
        gRxVfo->OUTPUT_POWER = OUTPUT_POWER_HIGH;
        if (gTxVfo != NULL)
            gTxVfo->OUTPUT_POWER = OUTPUT_POWER_HIGH;
    }

    DPH_StatusRule();          /* this page uses all 7 rows itself */
    gUpdateStatus = false;
    GUI_SelectNextDisplay(DISPLAY_DOPPLER);
}

/* Seconds since local midnight, pushed over USB. Returns false when the value
 * cannot be a time of day. */
bool DOPPLER_SetClock(uint32_t days, uint32_t local_sec)
{
    if (local_sec >= 86400u)
        return false;

    clk_days  = (uint16_t)days;
    clk_base  = local_sec % 86400u;
    clk_tick0 = SCHEDULER_GetTick10ms();
    clk_valid = true;

    if (phase != DPH_OFF)
        gUpdateDisplay = true;

    return true;
}


bool DOPPLER_IsActive(void)
{
    return phase != DPH_OFF;
}

/* 手机占着频率、并且已经要求切页：这时候哪怕电台还停在主界面，
 * 也要让 Tick 跑起来，才有机会把自己送进第二套逻辑。
 *
 * FIX(接管不切页也要有看门狗)：这里原来还 `&& ext_page_on`，于是
 * "接管了但没开推送页"这个状态（App 的 setExtPage 超时失败就会落到这里，
 * 老版本 App 从来没发过 0x076E）下 app.c 的 Tick 闸门三个条件全假，
 * 5 s 帧静默和 6 s 串口判死那段代码**一次都不会执行**：拔掉 USB 或杀掉 App
 * 之后 ext_ctrl 永真、radio_saved 永真、芯片停在手机最后一帧上，只能断电。
 * 页开关只决定要不要抢屏幕，不决定要不要判死。 */
bool DOPPLER_ExtActive(void)
{
#if DPH_EXT_PAGE
    return ext_ctrl;
#else
    return false;
#endif
}

void DOPPLER_Tick10ms(void)
{
    /* FIX(VFO-ISOLATE): 每一拍先确认借来的 VFO 副本还在手里。改设置、切信道、
     * 双守切换、菜单退出都会让 RADIO_SelectVfos() 把 gRxVfo 拉回主信道，
     * 紧接着 RADIO_SetupRegisters() 就拿主信道的频点去点芯片 —— 那正是操作员
     * 看到"多普勒页显示成主信道频率、而且主信道真被改了"的来源。 */
    DPH_GuardVfo();

    /* 前端 LNA 路径周期校验（500 ms）：按 PTT 发射、调音量、进菜单、频谱页
     * 都会在我们背后把它改掉，而"改频那一刻顺手选一次"兜不住这些路径。
     * 发射中跳过 —— 那段时间的路径归 radio.c:1169 的 pTX 频率管。 */
    {
        static uint8_t fe_tick = 0;

        if (++fe_tick >= 50u)
        {
            uint32_t f = last_freq;

            fe_tick = 0;
            if (f == 0u)
                f = gRxVfo->pRX->Frequency;
            if (gCurrentFunction != FUNCTION_TRANSMIT && DPH_Freq10Ok(f))
                DPH_FrontEndHeal(f);
        }
    }

    /* 推帧断了（系统卡顿/切后台）就用斜率外推顶上，最多 2 s。
     * 发射中不动：那时 PLL 正在出载波，重写频率会把上行推歪。 */
#if DPH_EXT_PAGE
    if (ext_ctrl && phase == DPH_EXT && ext_rx10 != 0u && ext_prev_rx10 != 0u
        && gCurrentFunction != FUNCTION_TRANSMIT)
    {
        const uint32_t now_t = SCHEDULER_GetTick10ms();
        const uint32_t gap   = now_t - ext_frame_tick;          /* 断帧时长（10 ms 拍） */
        const uint32_t span  = ext_frame_tick - ext_prev_tick;  /* 两帧间隔 */

        if (gap >= 30u && gap <= 200u && span >= 10u && span <= 500u)
        {
            const int32_t d = (int32_t)ext_rx10 - (int32_t)ext_prev_rx10;

            if (d >= -10000 && d <= 10000)      /* |Δ| > 100 kHz 视为换星，不推 */
            {
                const uint32_t ex = (uint32_t)((int32_t)ext_rx10
                                     + (int32_t)(((int64_t)d * gap) / span));
                uint32_t v;

                /* 节流：外推值每 10 ms（一拍）落一次 PLL。
                 *
                 * 原来是 100 ms（`>= 10u`），理由是"gap 拉长到 2 s 时会变成
                 * 100 Hz 地怼 BK4819，RSSI/功率回读全乱"——那条经验来自以前
                 * App 直接 0x0602 写 REG_38/39 的写法，绕开了芯片状态机。
                 *
                 * 这里走的是 BK4819_SetFrequency()，和表内播放完全同一条路：
                 * 表内也是每 10 ms 一拍写一次频率字，硬件节奏不需要重新证明。
                 * 100 ms 的代价是接管比表内慢十倍，最陡段（10~40 Hz/s）会留下
                 * 1~4 Hz 的台阶。
                 *
                 * 前端选择改用 DPH_FrontEndHeal()：BK4819_PickRXFilterPathBased-
                 * OnFrequency() 不看影子状态，每拍都无条件写 REG_33（一拍两次），
                 * 10 ms 节奏下就是 200 次/秒的无谓寄存器写；带影子守卫的版本只在
                 * 跨 280 MHz 时真写。RSSI 那个坑守的是寄存器写频率，不是 PLL。 */
                if (ex != ext_rx10 && DPH_ExtFreq10(ex, &v) && ex != ext_last_rx10
                    && (uint32_t)(now_t - ext_ex_tick) >= 1u)
                {
                    ext_ex_tick   = now_t;
                    ext_last_rx10 = ex;
                    last_freq     = ex;
                    DPH_RxShow(ex);
                    DPH_FrontEndHeal(ex);
                    BK4819_SetFrequency(ex);
                }
            }
        }
    }
#endif

    /* tx_hold 会经 DOPPLER_ExtState() 的 0x20 位报给 App（"PTT 按下"）。
     * 它平时跟着 bKeyPressed 走，可一旦那一次松手事件丢了（PTT 键机械卡住、
     * 按键被别的页面吃掉、或者发射被 tx_refused 挡住），这个标志就永远挂着：
     * App 一直显示"PTT 按下"，电台却在老老实实接收，用户看到的就是
     * "卡住了、连不上"。页面都不活跃了还留着它没有任何意义，这里兜底清掉。
     * FIX(D5): 原来只在 DPH_OFF 清。READY/RUN/DONE 这几个相位下松手事件丢了
     * 一样永远挂着（0x20 位一直亮），而 EXT 期间的状态由手机自己报，不用这个
     * 兜底 —— 所以条件应该是"不在 EXT"，而不是"必须是 OFF"。 */
    if (tx_hold && phase != DPH_EXT && gCurrentFunction != FUNCTION_TRANSMIT)
        tx_hold = false;

#if DPH_EXT_PAGE
    /* 手机接管了，但电台还停在主界面（phase = OFF）——这是"接管了却什么都
     * 没发生"最常见的样子。这里直接把页面要过来，省得操作员还得先按 F+0。 */
    /* DPH_EMPTY 也算：刚刷完固件、过境表还没写（或者表版本不对被拒收）的时候
     * table_ok = false，页面停在空表页。这时候手机接管如果只认 DPH_OFF，
     * 屏幕一动不动，App 却已经在改频率了 —— 两边看到的是两个世界。 */
    if (ext_ctrl && ext_page_on
        && (phase == DPH_OFF || phase == DPH_EMPTY))
    {
        DOPPLER_Start();
        DPH_AudioOpen();
        ext_have  = false;
        DPH_ExtSessionReset();
        ext_dirty = true;
        phase     = DPH_EXT;
        gUpdateDisplay = true;
        return;
    }
#endif

    uint32_t elapsed;
    int32_t  off;
    int32_t  left;

    /* The radio is free to take the screen away from us: pressing PTT does
     * it, and anything that ends a QSO lands back on the main screen. Serving
     * the pass while keyed is the whole point, but once the radio is back to
     * receive with the page gone nobody drives this state machine any more,
     * so restore the VFO and the squelch instead of leaving them behind. */
    /* ---- 防呆：手机那一侧随时可能消失 ------------------------------
     * USB 被直接拔掉、App 被杀、手机锁屏 —— 任何一种都不能让电台停在
     * 手机最后写下的频率上，更不能在发射中被悄悄改频。这里用两重判据，
     * 谁先到用谁：
     *   1) 串口倒计时归零（拔线后 6 s 内，固件自己的串口状态机给的信号）
     *   2) 5 s 没有数据帧 / 寄存器写心跳（就是下面那句 500 tick）
     * 交还动作本身不写 Flash，所以拔线时掉电也不会留下半截数据。
     */
    /* 心跳判据放宽到 5 s（原来 1.2 s）。1.2 s 是照着"5 Hz 推帧"算的，
     * 可 App 那一侧的推帧是"起线程 + 串口往返"，实测节拍 5 Hz（200 ms 一帧，
     * FIX(T-4)：原注释写 2 Hz 与 App 代码不符，节流窗口别按 2 Hz 算），
     * 发射时 USB 还要和 BK4819 的 SPI 抢总线，偶然两次超时就跨过 1.2 s 了。
     * 结果就是：一按 PTT，过境页直接换成 PASS COMPLETE，看着像"一发射就掉线"。
     * 真正判死的还是串口倒计时（6 s），加上 5 s 的帧静默兜底。 */
    if (ext_ctrl)
    {
        const bool silent = (uint32_t)(SCHEDULER_GetTick10ms() - ext_ctrl_tick) > 500u;
        const bool gone   = !SerialConfigInProgress();

        /* 发射中只收功率，不动页面：QSO 到一半把过境页换成结束页，
         * 操作员只会得出"一发射就断"这个结论，而且频率也没人调了。 */
        if ((silent || gone) && gCurrentFunction == FUNCTION_TRANSMIT)
        {
            DPH_ExtStopTx();                /* carrier down, page stays */
        }
        else if ((silent || gone) && gCurrentFunction != FUNCTION_TRANSMIT)
        {
            DOPPLER_SetExtControl(false);
            gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
        }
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
    {
        /* 屏已经不在我们手上：别人用自己的内容画过 gFrameBuffer，LCD 玻璃上
         * 现在也不是我们那一屏了，可 dph_prev 记的还是我们最后一次推上去的
         * 内容。页面抢回来时，如果这一帧与 dph_prev 相同，差分推送就一行都不
         * 发 —— 屏幕看起来"卡死在主界面"，其实固件以为屏早就是对的。
         * 所以一旦屏不是我们的，就把差分作废，回来时整屏重推一次。 */
        dph_seeded = false;

        if (gCurrentFunction == FUNCTION_TRANSMIT)
        {
            tx_hold  = true;
            tx_grace = 0;

            /* 发射时别的页面会抢屏（GENERIC_Key_PTT 就是要求换页的那个），
             * 抢完必须把过境页要回来，否则整段 QSO 屏幕都停在主界面上。
             * 预听/尾音页也算：那两页同样按 PTT。
             *
             * READY 也必须在列：侧键一（SO-50 激活键）在 app.c 里的拦截条件
             * 是 "gScreenToDisplay == DISPLAY_DOPPLER"，在就绪页按下去照样会
             * 走 GENERIC_Key_PTT 把屏幕换成主界面；如果不抢回来，侧键一抬起
             * 的事件送不到 DOPPLER_KeySide1，载波就一直发着。 */

            if (phase == DPH_RUN || phase == DPH_EXT || phase == DPH_READY
                || phase == DPH_PRE || phase == DPH_POST)
                gRequestDisplayScreen = DISPLAY_DOPPLER;
        }
        else if (tx_hold)
        {
            /* Half a second of grace: pressing PTT moves the display before
             * the PA has actually keyed up, and a refused transmission must
             * not throw the pass away either. */
            if (++tx_grace < 50u)
                return;

            tx_hold  = false;
            tx_grace = 0;
            gRequestDisplayScreen = DISPLAY_DOPPLER;
            return;
        }
        else if (phase == DPH_RUN || phase == DPH_EXT
                 || phase == DPH_PRE || phase == DPH_POST)
        {
            /* Something else is showing while the pass is armed: take the
             * screen back rather than throwing the session away.
             * DPH_EXT 也算同一种情况：发射时别的页面会抢屏幕，抢完得还回来。
             * 预听/尾音也算：操作员在这一页等着信号，别的页面来抢屏不该
             * 把这次收听取消掉 —— 这正是这两相存在的意义。 */
            if (++tx_grace < 30u)
                return;

            tx_grace = 0;
            gRequestDisplayScreen = DISPLAY_DOPPLER;
            return;
        }
        else if (phase == DPH_READY && auto_armed)
        {
            /* FIX(F-P1-6): 武装之后按侧键进菜单，原来下一拍就 DPH_Leave()，
             * phase 变 OFF，整段自动过境作废 —— 到 AOS 也不会启动，而屏幕上
             * 一点交代都没有。武装期间让 tick 继续跑、不去抢屏幕，到 AOS 前
             * 启动分支自己会把页面拉回来。 */
            tx_grace = 0;
            return;
        }
        else
        {
            DPH_Leave();
            return;
        }
    }

    /* the system likes to repaint the status bar; this page owns the whole
     * screen, so swallow it */
    if (gUpdateStatus)
    {
        DPH_StatusRule();
        gUpdateStatus = false;
    }

    /* ---- App control watchdog ----------------------------------------
     * FIX: 这里原来还有一个 15 s 的"硬上限"分支，但同一拍里上面那段 5 s
     * 看门狗已经把 ext_ctrl 清掉了（发射中先 DPH_ExtStopTx，下一拍就落进
     * else 归位），所以 >1500 tick 的条件恒假，整段是死代码，连那个误导人
     * 的宏一起删掉了。判死只留上面那一个入口。 */

    /* Keep the backlight on while the operator is being asked to act (pick a
     * pass / watch the sweep / type a time). */
    if (gScreenToDisplay == DISPLAY_DOPPLER
        && (phase == DPH_READY || phase == DPH_RUN || phase == DPH_EXT
            || phase == DPH_PRE || phase == DPH_POST
            || sub != 0u))
        gBacklightCountdown_500ms = 0x7FFFu;

    /* ---- armed start ------------------------------------------------ */
    /* Never while the App is in control: it decides when the pass starts, and
     * a BeginRun() here would retune, beep and open the audio path under it.
     *
     * 定时开始现在分两跳：T-60 s 先进**预听**（开静噪 + 停在 AOS 偏移，操作员
     * 可以立刻开始听、手动微调），到 AOS 再进**跟踪**。以前是一跳直接进 RUN，
     * 折射提前来的那段信号就只能等。auto_armed 在两跳之间保持为真，所以
     * "定时开始期间别的页面抢屏不作废整趟"那条修复照样成立。 */
    if (sub == 0u && (phase == DPH_READY || phase == DPH_PRE)
        && auto_armed && !ext_ctrl)
    {
        left = DPH_AosLeft();

        if (left < 0)
        {
            auto_armed = false;             /* clock lost underneath us */
        }
        else
        {
            /* open the audio path a minute early: the receiver needs its
             * squelch out of the way before the carrier appears, otherwise
             * the first second of the pass is gated off */
            if (left <= 60 && !auto_prepped)
            {
                auto_prepped = true;
                DPH_PreListen();
            }

            if (left <= 60 && auto_alert == 0)
            {
                auto_alert  = 1;
                gBeepToPlay = BEEP_880HZ_60MS_TRIPLE_BEEP;
            }

            if (left <= 10 && auto_alert == 1)
            {
                auto_alert  = 2;
                gBeepToPlay = BEEP_880HZ_60MS_TRIPLE_BEEP;
            }

            if (left <= 0)
            {
                DPH_BeginRun();      /* 三个 auto_* 由它自己归零 */
                return;
            }
        }
    }

    if (phase != DPH_RUN)
    {
        /* 第二套逻辑：数据到了就画。手机 5 Hz 推帧，10 Hz 无条件重画
         * 有 9/10 是把同一幅画面再画一遍，而 LCD 和 BK4819 共用 SPI——
         * 每多重画一次，发射时那次 PLL 写就被往后推一点。改成帧到即画
         * 后，数字延迟从"最多 50 ms"降到接近 0，刷新量降到数据率本身
         * （约 1/10），发射时的总线争用跟着降。非发射时每 1 s 兜底刷
         * 一次，让 RSSI 那一格和倒计时还活着。 */
        if (phase == DPH_EXT)
        {
            bool due = ext_dirty;

            /* 兜底刷新：发射时放宽到 2 s，接收时 1 s。
             *
             * 以前发射时这一路被整段跳过（条件是 FUNCTION_TRANSMIT），
             * 于是只要手机那几帧没到（发射瞬间 USB 丢字节、或者 App 那边
             * 正卡在等回包），屏幕上的接收频率就冻在按 PTT 之前的数字上，
             * 松手也还是旧的 —— 操作员看到的就是"按着 PTT 接收频率不刷新"。
             * 现在发射时照样刷，只是慢一倍。 */
            if (!due && ++ui_div >=
                ((gCurrentFunction == FUNCTION_TRANSMIT) ? 200u : 100u))
            {
                ui_div = 0;
                due    = true;
            }

            /* 只有真画上去了才清脏：屏幕此刻被别人占着（菜单、主界面）
             * 时把脏位清掉，下一帧数字就不会自己补上来。 */
            if (due && gScreenToDisplay == DISPLAY_DOPPLER)
            {
                ext_dirty = false;
                UI_DisplayDoppler();
            }
            return;
        }

        if (++ui_div >= 50u)
        {
            ui_div = 0;

            /* Paint from here rather than asking the app layer to repaint:
             * this page owns the frame buffer and the diffing blit, and the
             * repaint request is only honoured on some paths. */
            if (gScreenToDisplay == DISPLAY_DOPPLER)
                UI_DisplayDoppler();
        }
        return;
    }

    elapsed = DPH_RunElapsed();

    if (elapsed >= (uint32_t)cur.dur_s * 100u)
    {
        DPH_FinishRun();
        return;
    }

    off = DPH_OffsetAt(elapsed * 10u);

    if (gCurrentFunction == FUNCTION_TRANSMIT)
    {
        /* While keyed only the uplink is corrected, and only once a second:
         * every PLL write costs a few tens of milliseconds of phase
         * disturbance that the station on the other end hears as a click.
         *
         * 频合不能动（载波正在出），但接收那一路的数值要跟着过境走，
         * 否则 $F 冻在按下 PTT 那一刻，松手还要等一拍才追上。 */
        if (!ext_ctrl)
            DPH_RxShow(DPH_Rx10WithOff(off));

        if (!ext_ctrl && ++tx_div >= 100u)
        {
            /* FIX(发错频): 这一拍以前不判 ext_ctrl。手机只接管控频、不接管
             * 页面（0x0768 页开关=0）时 phase 仍是 RUN 而 ext_ctrl 已经是真，
             * 于是 ExtPush 每 200 ms 写一次手机上行，这里每秒再按过境表把
             * pTX 覆盖回去 —— 按着 PTT 发射的实际频率和屏幕上、和手机给的
             * 都不是同一个数，对方收不到。显示频率与实际发射频率不一致，
             * 根就在这一行。 */
            tx_div = 0;
            DPH_TxApply(off);
        }
    }
    else
    {
        tx_div = 0;

        if (!ext_ctrl)
            DPH_Tune(DPH_Rx10WithOff(off));

        /* Keep pTX in step without touching the PLL: the moment PTT is
         * pressed the radio tunes to whatever sits in pTX->Frequency, so a
         * stale value would transmit on the un-corrected uplink. */
        /* 必须带 !ext_ctrl：App 只接管控频、不接管页面时（0x076E=0），
         * 这段每一拍都会把 pTX 覆盖成过境表的上行，和 ExtPush 写进去的
         * 手机上行打架，按 PTT 出去的是谁最后写的全看时序。
         * FIX(反向的洞): 但"接管了却没给上行"（ext_ctrl 真、ext_tx10 还是 0，
         * 例如手机刚接管还没算出行星上行）时原来两边都不写，pTX 停在上一次
         * 的值上——按 PTT 出去的是一个既不是过境表、也不是手机的频率。
         * 这一拍必须有人接手，退回表里的上行。 */
        if (cur.up10 != 0u && (!ext_ctrl || ext_tx10 == 0u))
        {
            uint32_t up = DPH_Tx10WithOff(off);

            /* FIX(TX-STORE-唯一入口): 原来这里裸写 gRxVfo->pTX 与 gTxVfo->pTX，
             * 绕开了 DPH_TxStore —— 而 DPH_TxStore 的注释早写过"多一个入口
             * 就会重新污染操作员的信道"。走封装之后，接管期间写的是私有副本，
             * 没借到信道时才不会悄悄改掉操作员存着的信道。
             * 范围同样过一道闸：off 是手机/表算出来的，钳位不保证不越界。 */
            if (DPH_Freq10Ok(up))
                DPH_TxStore(up);
        }
    }

    /* FIX(P-1): 原来固定 20 Hz 全屏重画。整页 12 项里只有 $D（RSSI）真的需要
     * 这个速率，其余 $S/$N/$T/$W/$U/$B/$M 整个过境都是常量，却每帧重跑一遍
     * vsnprintf + 字模逐像素写 + 全帧 memcmp。降到 10 Hz 视觉上看不出差别，
     * 发射时再降到 5 Hz：那会儿 SPI 忙着搬 PA 和 PLL 的寄存器。 */
    if (++ui_div >= ((gCurrentFunction == FUNCTION_TRANSMIT) ? 20u : 10u))
    {
        ui_div = 0;

        if (gScreenToDisplay == DISPLAY_DOPPLER)
            UI_DisplayDoppler();
    }
}

/* 发射事件的唯一实现：PTT 和 SO-50 激活键（侧键一）都从这里走。
 * 来源不同，但"按下压上行、松手拉回接收"这套动作必须只有一份 ——
 * 各写一遍就是这一页反复踩的那类错（两条路各算各的方向）。 */
static void DPH_PttEvent(bool bKeyPressed)
{
    /* 第二套逻辑的上行只在手机推来的帧里（ext_tx10）。以前这里恒认为
     * 有上行，于是没帧的时候按 PTT 会拿着 VFO 里剩下的频率往空气里发：
     * 屏幕写着 145.98868，实际是别的频点，对方什么都收不到。
     * 现在没有上行就双响一声拒绝，绝不再瞎发。 */
    if (bKeyPressed && phase == DPH_EXT && DPH_EXT_RXONLY())
    {
        if (!tx_refused)
        {
            tx_refused  = true;
            tx_hold     = false;
            ext_dirty   = true;
            gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
        }
        return;
    }

    /* 就绪页按 PTT 不许起发射（交接-31 第五条 E6 的第二半）：那一页还没
     * 进过境，屏上写的是标称频率，按下去会拿 AOS 当刻的偏移往空气里发
     * 一个"看着对、其实没人收"的载波。侧键一在 READY 早就拒了，PTT 这条
     * 后门一直开着 —— 两条路共用同一套准入判据才对称。
     * 拒绝时一声双响，与侧键一同一个反馈，不额外上屏（版面归操作员）。 */
    if (bKeyPressed && phase == DPH_READY)
    {
        if (!tx_refused)
        {
            tx_refused  = true;
            tx_hold     = false;
            ext_dirty   = true;
            gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
        }
        return;
    }

    if (!bKeyPressed)
        tx_refused = false;

    /* 谁按着谁发射：另一个键还按着的时候，松手不算收摊。
     * 侧键一（SO-50 激活）按着、把 PTT 放掉，载波不能跟着掉 —— 亚音还得
     * 继续发够时间，转发器才认得出来。等侧键一抬起时由 DPH_So50Release
     * 判断要不要真的停。 */
    if (!bKeyPressed && so50_tx)
    {
        ptt_down = false;
        return;
    }

    /* 第一套逻辑仍然要求过境表里有上行，否则那是往空气里发射。 */
    const bool haveUp = (phase == DPH_EXT) ? true : (cur.up10 != 0u);

    /* 准入相位里没有 DPH_READY：就绪页只能收发信，上面那道闸门已经先挡了
     * 一次，这里再少一个分支，免得以后有人把闸门挪走。 */
    if ((phase == DPH_RUN || phase == DPH_EXT
         || phase == DPH_PRE || phase == DPH_POST) && haveUp)
    {
        tx_hold   = bKeyPressed;
        ptt_down  = bKeyPressed;
        ext_dirty = true;          /* 三角跟着按键走 */

        /* 按下那一刻就把上行压进两个 VFO 和芯片 */
        if (bKeyPressed)
        {
            /* FIX(TONE-KEYUP): 抢回指针 + 先写亚音，必须在 radio.c 开 PA 之前。
             *
             * app.c:2943 处理 gFlagReconfigureVfos 在 :2959 的 gFlagPrepareTX
             * **之前**：同一拍里 RADIO_SelectVfos 已经把 gCurrentVfo 甩回
             * gEeprom.VfoInfo[]（操作员信道），而 radio.c:1146
             * RADIO_SetTxParametersEx 读的是 gCurrentVfo->pTX —— 于是 key-up
             * 写进 REG_51/REG_07 的是操作员那颗音（或者 OFF），不是侧键二刚
             * 换上去的那颗。屏与 0x0775 读结构体（dph_vfo）说 74.4，空中的
             * 亚音却是别的：这就是本页在追的那条不一致。
             *
             * 顺序 GuardVfo → ToneApplyChip → TxApply/ExtTxApply → GENERIC：
             * GuardVfo 会 BK4819_SetFrequency(接收频)，必须被随后的 TxApply
             * 覆盖；ToneApplyChip 只碰 REG_51/REG_07，与频率无关，放中间安全。
             * radio.c 自己那一份（:1194）随后还会再写一遍，读到的是同一个
             * dph_vfo，写的是同一颗音。 */
            DPH_GuardVfo();
            DPH_ToneApplyChip();

            /* FIX(发错频,另一半): 以前这里要求 phase == DPH_EXT。手机只
             * 接管控频、不接管页面时 phase 停在 RUN，于是即使 ExtPush 已经
             * 把手机上行写进 VFO，按 PTT 还是走 else 分支用固件自己算的
             * 表内上行 —— 屏幕上/手机里写着 145.99000 +1065 Hz，出去的是
             * 固件那份。手机给了上行就以手机为准，与相位无关。 */
            if (ext_ctrl && ext_tx10 != 0u)
            {
                DPH_ExtTxApply();
            }
            else if (cur.up10 != 0u)
            {
                /* FIX(U-F-PTT): 第一套原来按下 PTT 什么都不做，发出去的是
                 * gTxVfo->pTX 里的标称上行 —— 过境中段按下去少补偿十几 kHz，
                 * 而屏幕 $Y 上写的是补偿后的数。这里按当前偏移补一次，
                 * 与 DPH_TxApply 的 1 s 节拍同源；READY 阶段用 AOS 当刻的
                 * 偏移（t=0 那个样点）。 */
                /* 发射补偿用哪一份偏移：跟踪中查数组（按当前进度），
                 * 预听/尾音用这一页真正停着的那个偏移（含手动微调），
                 * 就绪页用 AOS 当刻。三个都必须跟屏幕上的 $O 同一个数，
                 * 否则"屏上写着 -2360、空中发的是别的"又回来了。
                 * 那份判断本身住在 DPH_TxOffsetNow 里 —— 屏幕上的 $Y 现在
                 * 也调它，两条路不可能再各算各的。 */
                DPH_TxApply(DPH_TxOffsetNow((phase == DPH_RUN)
                                            ? DPH_RunElapsed()
                                            : 0u));
            }
        }

        GENERIC_Key_PTT(bKeyPressed);

        /* The generic transmit handler always asks for the main screen.
         * Take it straight back: this page has to keep the VFO, the
         * squelch and the frequency plan for the whole QSO. */
        gRequestDisplayScreen = DISPLAY_DOPPLER;
    }
    else if (!bKeyPressed)
    {
        /* 没被准入（相位不对、表里没有上行）时的松手也得把载波收掉：
         * GENERIC_Key_PTT(false) 以前只写在上面那个 if 里，而 app.c 现在
         * 把发射中的 PTT 抬起也送到这里（E1）—— 准入失败时若不兜这一句，
         * 载波就没人关。松手调它是安全的：GENERIC_Key_PTT 的松手分支只在
         * gCurrentFunction == FUNCTION_TRANSMIT 时动手。 */
        GENERIC_Key_PTT(false);

        /* ptt_down 也要在**所有**松手路径上归零，不只是准入块里那一条：
         * `DOPPLER_KeySide1()` 的 `if (!ptt_down) DPH_PttEvent(true);` 拿它
         * 当"现在没人按着 PTT"的判据，残留一个 true 就是侧键一又只在换
         * 亚音、不起发（E1 的原症状）。准入块自己会写，这里兜的是"松手时
         * 相位/上行已经变了、进不了那个块"的那一半。 */
        ptt_down  = false;
    }

    /* 松手必须无条件清：上面那个 if 要求 haveUp，一旦交还控制权、
     * cur.up10 归零，松手就再也走不进 if，tx_hold 会一直挂着，
     * 屏幕上的三角永远不消失。 */
    if (!bKeyPressed)
    {
        tx_hold   = false;
        ext_dirty = true;

        /* 松手立刻把接收频率拉回来。发射期间芯片停在上行频点上，
         * 而 ExtPush 的接收分支只在 rx10 变了才写芯片（static
         * last_rx10），不在这里主动拉，松手后就会一直收在上行频点上。
         *
         * 预听/尾音页同理，而且更糟：这两页没有 RUN 那个"每拍重算一次
         * DPH_Tune"的兜底，松手不拉就永远停在发射频率上 —— 操作员正在
         * 等的那条尾巴恰恰是收不到的。拉回本页真正停着的 hold_off
         * （含 ▲▼ 拧过的那几格），不是表里的标称频率。 */
        if (phase == DPH_EXT && ext_ctrl && ext_rx10 != 0u)
            DPH_Tune(ext_rx10);
        else if ((phase == DPH_PRE || phase == DPH_POST) && !ext_ctrl)
            DPH_Tune(DPH_Rx10WithOff(hold_off));

        /* FIX(P0-READY-NORESTORE): 就绪页以前根本没有这一支。
         *
         * DPH_PttEvent 是允许在 READY 按 PTT 的（准入相位里有它），按下时走
         * DPH_TxApply 把 PLL 推到上行；可松手时上面那两个分支一个都不命中，
         * 而 READY 相位在 tick 里也没有 RUN 那种"每拍重算一次 DPH_Tune"的兜底
         * （见 3093 起的非 RUN 分支，只重画不调频）。结果就是：在就绪页喊一句、
         * 松手，接收机一直收在上行频点上，屏幕却还是标称频率。
         *
         * 回到 cur.freq10（标称频率）而不是 AOS 偏移：与 DPH_BeginRun /
         * DPH_BackToReady 两处进 RUN、以及 $F 在 READY 的显示口径保持一致，
         * 屏幕上的数字就是芯片上的数字。 */
        else if (phase == DPH_READY && !ext_ctrl)
            DPH_Tune(cur.freq10);
    }
}

/* SO-50 激活键收尾：放掉载波，把操作员原来的亚音装回去。
 * 三条路径共用（侧键抬起、退页、进页重置），因为"按住侧键的同时按 EXIT"
 * 这条路上按键抬起事件根本到不了这一页（app.c 只在多普勒页拦截 SIDE1），
 * 只在 KeySide1(false) 里收尾会让电台一直发着。 */
static void DPH_So50Release(void)
{
    FREQ_Config_t *pair[2];
    uint8_t        i;

    if (!so50_tx)
        return;

    so50_tx = false;

    /* 先把这个载波是谁的记下来再清：下面两条收尾路径的判据全靠它。 */
    const bool own = so50_own;

    so50_own = false;

    /* 直接写结构体字段恢复：原来的亚音可能是 DCS，DPH_SetTone 只认
     * CTCSS_Options 那 50 项，用它还原会把 DCS 变成"没有亚音"。 */
    DPH_TxCfgs(pair);
    for (i = 0u; i < 2u; i++)
    {
        if (pair[i] != NULL)
        {
            pair[i]->CodeType = so50_prev_type[i];
            pair[i]->Code     = so50_prev_code[i];
        }
    }

    /* 谁按着谁发射：PTT 还按着就继续发，只把亚音换回操作员原来那个。
     * 亚音是结构体里改的，芯片不跟着写就等于"还带着 74.4 说话"，所以
     * 发射中必须重新下一次发射参数（CTCSS/DCS 两种都能覆盖）。
     * RADIO_SetTxParameters() 是本文件功率切换那处用的同一招（:2104）。 */
    if (ptt_down && !own)
    {
        if (gCurrentFunction == FUNCTION_TRANSMIT)
            RADIO_SetTxParameters();
    }
    else
    {
        /* 两个键都松了，或者这个载波本来就是侧键一起的 —— 这才真的收摊。
         * own（= 按下侧键一时 ptt_down 还是 false）是关键：按下那颗键会把
         * ptt_down 置 true，只看 ptt_down 就永远走进上面那一支，载波没人关。 */
        if (own)
            ptt_down = false;
        DPH_PttEvent(false);
    }

    gUpdateDisplay = true;
}

/* 给 app.c 的按键拦截用：这个载波现在是不是由侧键一压下来的。
 *
 * 为什么需要它：拦截点的条件是 gScreenToDisplay == DISPLAY_DOPPLER，可按下
 * 侧键一的那一下会走 GENERIC_Key_PTT 把屏幕换到主界面，抢屏是 10 ms 拍上
 * 做的，抬起若正好落在这段窗口里，拦截条件就不成立 —— 抬起事件被别处吃掉，
 * 载波一直发着。so50_tx 一旦为真，就说明"这个键按着"，屏幕在哪都得把它交给
 * DOPPLER_KeySide1 收摊。 */
bool DOPPLER_Side1Held(void)
{
    return so50_tx;
}

/* 侧键二 = 换上行亚音（只在本页生效）。
 *
 * 为什么把它从数字键 1 挪到侧键：亚音是"临时试一下"的操作，过境中手指正忙着
 * 按 ▲▼ 挪进度、按 PTT，能用一个不占数字区、又不用看键盘的键去换，比在
 * 5×4 矩阵里摸 1 稳。它只认按下那一下，长按不连发 —— 51 项表里真正有用的
 * 只有四站（67.0 / 74.4 / 141.3 / OFF + 写表那颗），连发反而会一路滑过去。 */
void DOPPLER_KeySide2(bool bKeyPressed)
{
    if (!bKeyPressed)
        return;

    DPH_CycleTone();
}

/* 侧键一 = SO-50 激活键（只在本页生效；其它页面的侧键一/二手电筒、监听
 * 一个字都没动，拦截点在 app.c 的 ProcessKey）。
 *
 * 为什么做成"按住即以 74.4 Hz 发射"而不是"按一下切成 74.4 亚音"：SO-50 的
 * 转发器要主控**一直发着**这串亚音才开门，开完还得等它应答；分两步按
 * （先切音、再按 PTT）在这台机器上是三根手指的动作，过境里做不到。
 * 松开还原成操作员自己的亚音，所以这个键不改变任何持久状态。 */
void DOPPLER_KeySide1(bool bKeyPressed)
{
    if (bKeyPressed)
    {
        const bool haveUp = (phase == DPH_EXT) ? (ext_tx10 != 0u) : (cur.up10 != 0u);

        if (so50_tx)
            return;

        /* 与 PTT 同一套准入条件：相位不对、表里没有上行、手机只收不发，
         * 一律双响拒绝 —— 按下去什么都不发，比发到空气里强。
         *
         * READY 不在准入里（真机回报：就绪页按侧键一也能发射，而且一按就
         * 收不住）。就绪页的语义是"还没开始跟这一趟"，那里唯一该按的是 PTT
         * 本身；侧键一是过境中的动作，只在预听 / 跟踪 / 尾音三页成立。 */
        if (!(phase == DPH_RUN || phase == DPH_EXT
              || phase == DPH_PRE || phase == DPH_POST)
            || !haveUp || (phase == DPH_EXT && DPH_EXT_RXONLY()))
        {
            gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
            return;
        }

        {
            FREQ_Config_t *pair[2];
            uint8_t        i;

            DPH_TxCfgs(pair);
            for (i = 0u; i < 2u; i++)
            {
                if (pair[i] != NULL)
                {
                    so50_prev_type[i] = (uint8_t)pair[i]->CodeType;
                    so50_prev_code[i] = pair[i]->Code;
                }
            }
        }

        /* 74.4 Hz = CTCSS_Options[3]。写死下标而不是搜表：这是 SO-50 的
         * 物理常数，表改了就该编译期/运行期直接对不上，而不是悄悄换成
         * 别的音发出去。DPH_SetTone 会把两个 VFO 都装好，发射中还会补写
         * 芯片（见那个函数里的 FIX 注释）。 */
        DPH_SetTone(CTCSS_Options[3]);

        so50_tx = true;

        /* 谁按着谁发射：PTT 已经在发，就只换亚音（DPH_SetTone 发射中会
         * 当场写芯片），不再走一遍发射流程——重入一次没有任何好处。 */
        if (!ptt_down)
        {
            /* 这个载波是侧键一自己起的：松手时必须自己收。记下来，别靠
             * 松手那一刻的 ptt_down（它已经被下面这行写成 true 了）。 */
            so50_own = true;
            DPH_PttEvent(true);
        }
        return;
    }

    DPH_So50Release();
}

void DOPPLER_ProcessKeys(KEY_Code_t Key, bool bKeyPressed, bool bKeyHeld)
{
    /* PTT has to reach the normal transmit path or this page would be
     * receive-only. The generic handler also asks for the main screen, so
     * the page puts itself back afterwards. */
    if (Key == KEY_PTT)
    {
        DPH_PttEvent(bKeyPressed);
        return;
    }

    /* F is deliberately inert here: the generic handler refuses to arm it
     * outside the main screen and a long hold toggles the keypad lock, which
     * looks exactly like a dead radio. Everything this page needs is on a
     * direct key. */
    /* 键盘锁在多普勒页自己再挡一道：app.c 那道闸门在发射中是整体放行的
     * （它是给 DTMF 留的口），可这一页按着 PTT 说话时手指最容易误碰数字键，
     * 一碰就改了亚音/带宽/功率。锁着就只认 F（解锁）与 PTT（说话）。 */
    if (gEeprom.KEY_LOCK && Key != KEY_F && Key != KEY_PTT)
        return;

    /* F 键：长按开/关键盘锁，右上角亮起小钥匙。短按照旧吞掉 —— 这一页没有
     * F 组合键，放它下落只会连锁触发别的动作。
     * 不需要额外的去重标志：app.c 的重复档（APP_ProcessKey 里
     * "gDebounceCounter == key_repeat_delay_10ms"）对非 ▲▼ 键只会派发一次
     * bKeyHeld，之后的快重复只对 ▲▼ 生效。 */
    if (Key == KEY_F)
    {
        if (bKeyPressed && bKeyHeld)
        {
            COMMON_KeypadLockToggle();
            DPH_StatusRule();
            /* 立刻推一行状态栏：正常重绘是 10 ms 拍里 100/500 ms 一次，
             * 长按松手那一刻看不见反馈。顺手把 DPH_Blit 的差分缓存同步，
             * 否则下一帧它会以为状态栏没变。 */
            ST7565_BlitStatusLine();
            memcpy(dph_prev_status, gStatusLine, LCD_WIDTH);

            gBeepToPlay    = gEeprom.KEY_LOCK ? BEEP_1KHZ_60MS_OPTIONAL
                                              : BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
            gUpdateDisplay = true;
        }
        return;
    }

    /* ---- 短按 M 在"松手"这一刻才执行 --------------------------------
     * app.c 的派发时序（App/app/app.c:1869 / :1884）决定了必须这样写：
     * 去抖完成那一拍就派发 ProcessKey(Key, true, false) —— 也就是"短按"，
     * 而 bKeyHeld 的 held 要等到 key_repeat_delay_10ms 才来。以前短按分支
     * 在那一拍直接 DPH_BeginRun()，phase 立刻变 RUN，等 held 到达时长按分支
     * 的 (phase == DPH_READY || phase == DPH_PRE) 已经不成立 ——
     * 于是"长按 M 进预听并武装"在真机上一次都进不去，而 auto_armed 只在那块
     * 里置真，连带 T-60/T-10 提醒也一起死。
     * 现在按下的那一拍只挂起，松手才执行；长按一旦生效就把挂起作废。 */
    if (Key == KEY_MENU && !bKeyPressed)
    {
        const bool tap = menu_tap_pending;

        menu_tap_pending = false;
        if (tap && sub == 0u && (phase == DPH_READY || phase == DPH_PRE))
            DPH_BeginRun();

        return;
    }

    if (!bKeyPressed)
        return;

    if (bKeyHeld)
    {
        /* 连发：▲▼ 在预听/尾音里连续改频、在跟踪里连续挪进度。app.c 对
         * 这两个键有专门的快重复档，手感跟主界面调频一致。 */
        if (sub == 0u && (Key == KEY_UP || Key == KEY_DOWN))
        {
            DPH_StepKey(Key);
            return;
        }

        /* 长按 MENU = 进预听页（顺便把这趟武装上）。
         * 分工的理由：短按是"我现在就要跑表"，长按是"我先把耳朵放到 AOS 那个
         * 频点上，等它来" —— 后者不需要盯着屏幕，所以顺带把它挂到定时上：时钟
         * 校过（DPH_AosLeft() 才是非负）就到点自动开跑，没校过就只是停在这一页
         * 等操作员自己按 M。DPH_AosLeft() 在 !clk_valid 时返回 -1，那串判断
         * 就是"时钟可信"的现成口径，不用另找一个标志。 */
        if (Key == KEY_MENU && sub == 0u && (phase == DPH_READY || phase == DPH_PRE))
        {
            /* 长按接管：把按下那一拍挂起的短按作废，否则松手时又会
             * DPH_BeginRun() 把刚建好的预听页顶掉。 */
            menu_tap_pending = false;
            DPH_PreListen();

            /* 武装是"到点它自己会跑"这句承诺。定时开始块（上面 tick 里
             * sub==0 && (READY||PRE) && auto_armed && !ext_ctrl）只要
             * DPH_AosLeft() < 0（时钟不可信）、手机还占着 PLL、或者表坏了
             * 导致 DPH_PreListen() 早退（phase 还停在 READY），就永远走不到
             * DPH_BeginRun()。以前这一支是静默的：预听页的倒计时照走，到零
             * 什么都不发生，操作员只能再短按一次 M —— 现场报的正是这个。
             * 现在三种失败都当场双响拒绝，并在就绪页的提示位印 "NO ARM"。 */
            if (phase == DPH_PRE && !ext_ctrl && DPH_AosLeft() >= 0)
            {
                auto_armed   = true;
                /* 已经停在 AOS 样点上了，T-60 那一跳不必再回一次：
                 * auto_prepped 置真，只用它的"提醒已发过"含义。 */
                auto_prepped = true;
                auto_alert   = 0;
                gUpdateDisplay = true;
            }
            else
            {
                arm_refused_until = SCHEDULER_GetTick10ms() + 200u;   /* 2 s */
                gBeepToPlay    = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
                gUpdateDisplay = true;
            }
        }
        return;
    }

    /* ---- 信息页（sub == 3，dph_layout 的 page 6）-------------------------
     * 按 5 进、再按 5 或 EXIT 出。为什么是 5：sub == 0 时 6/8/9 已经占给了
     * 功率/校准/校时，0~9 的其余数字在下面那段 edit_mode 逻辑里被一律
     * return 掉（那时 sub == 0 会走到 `else { return; }`），只有 5 既不
     * 做任何事又天然是"操作员会去按的数字键"。而校时/校准子页（sub 1/2）
     * 要拿 5 当数字输入，所以进入条件钉死在 sub == 0；退出由下面那段单独
     * 处理 —— 否则在子页里打字会突然跳进信息页。
     *
     * 这一页只读：不调 DPH_Tune / BK4819_*，不动 last_freq / VFO /
     * ext_ctrl，所以过境中（RUN/EXT）按 5 也安全：跟踪照跑，只是屏幕换成
     * 信息页；发射中按 5 等于换一屏显示，PTT 逻辑完全不受影响。 */
    if (sub == 3u)
    {
        /* 信息页里只有 5 和 EXIT 有含义，其余键全部吞掉：不放行的话 6 会
         * 改功率、8/9 会把操作员丢进校准/校时页。UP/DOWN 也吞掉，
         * 免得误触把 sel 挪走（那会改频率，正是这一页不该做的事）。 */
        if (Key == KEY_0 || Key == KEY_EXIT)
        {
            sub            = 0u;
            gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
            gUpdateDisplay = true;
        }
        return;
    }

    if (sub == 0u && Key == KEY_0)
    {
        sub            = 3u;
        edit_mode      = 0u;
        edit_len       = 0u;
        /* 进页立刻画一帧：UI_DisplayDoppler 的 1 s 节流判的是"这一秒画过没
         * 有"，这里把记录值推到下一秒，保证与当前秒不等 -> 第一次必定重绘。 */
        info_sec       = (uint8_t)((SCHEDULER_GetTick10ms() / 100u) + 1u);
        gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
        gUpdateDisplay = true;
        return;
    }

    /* Direct keys on the pass pages, so nothing depends on a modifier:
     *   6 = transmit power, 8 = calibrate, 9 = set the clock.
     * On a sub page the same keys are plain digits instead. */
    if (sub == 0u)
    {
        if (Key == KEY_6)
        {
            DPH_CyclePower();
            return;
        }

        /* 1 = 跟踪中 ▲▼ 一格的步进，1/2/5/10 s 循环（屏上 RUN 页左下 "S$*s"）。
         * 为什么需要可调：过境中段多普勒变化率约 250 Hz/s，1 s 一格很顺手；
         * 末段每秒只剩几十 Hz，一格 1 s 就是把整段尾巴一步跨过去；而折射尾巴
         * 和低仰角出星那两分钟，又恨不得 10 s 一步。1 是出厂值。
         * 亚音改到侧键二之后 1 就空出来了，放在这里与 2、3 相邻的数字区左侧，
         * 摸黑按错的代价只是步长变了，不会改频率、不会改功率。 */
        if (Key == KEY_1)
        {
            switch (nudge_s)
            {
                case 2u:  nudge_s = 5u;  break;
                case 5u:  nudge_s = 10u; break;
                case 10u: nudge_s = 1u;  break;
                default:  nudge_s = 2u;  break;   /* 含 0（未初始化）和 1 */
            }
            gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
            gUpdateDisplay = true;
            return;
        }

        /* 3 = 接收带宽 25k / 12.5k 来回切（屏上 READY 页与 RUN 页印 "BW 25k"）。
         * 为什么放在这里：多普勒偏移本身会把信号推出滤波器（尤其 12k5 档、
         * 末段每秒上百赫兹的时候），操作员得能一边听一边试档位；而 3 就在
         * 数字区正中，单手好够。发射中切换会走 RADIO_SetTxParameters() 重新
         * 下 PA 与滤波器参数，跟 6（功率）同一套收尾。 */
        if (Key == KEY_3)
        {
            DPH_CycleBandwidth();
            return;
        }

        /* 8（校时）/ 9（校准）在跟踪中锁死：摸错一次就把操作员丢进校时或
         * 校准页，跟踪停摆。EXT 也一起锁：接管期间屏幕上没有频率了，校准还
         * 会擦写外置 flash（顺带锁 6 s 发射），而手机那边一直在改频。
         * 功率（6）、步长（1）、带宽（3）故意保持可用。 */
        if (phase != DPH_RUN && phase != DPH_EXT)
        {
            if (Key == KEY_8)
            {
                sub       = 1u;      /* 校时 */
                edit_mode = 0u;
                edit_len  = 0;
                gUpdateDisplay = true;
                return;
            }

            if (Key == KEY_9)
            {
                sub       = 2u;      /* 校准 */
                edit_mode = 0u;
                edit_len  = 0;
                gUpdateDisplay = true;
                return;
            }
        }
    }

    /* Typing straight into a sub page should just work: pick the field from
       where we are instead of demanding another key first. */
    /* FIX(F-P3-11): KEY_0 == 0，`Key >= KEY_0` 恒真（-Wtype-limits 实测）。 */
    if (edit_mode == 0u && Key <= KEY_9)
    {
        if (sub == 1u)
        {
            edit_mode = 1u;
        }
        else if (sub == 2u)
        {
            edit_mode = cal_run ? 3u : 2u;
        }
        else
        {
            return;
        }

        edit_len = 0;
    }

    /* ---- digit entry ------------------------------------------------- */
    if (edit_mode != 0u)
    {
        if (Key <= KEY_9)
        {
            /* edit_mode 1 = MMDDHHMMSS (10 digits), 2/3 = calibration */
            uint8_t limit = (edit_mode == 1u) ? 10u : 6u;

            if (edit_len < limit)
                edit_buf[edit_len++] = (uint8_t)(Key - KEY_0);

            gUpdateDisplay = true;
            return;
        }

        if (Key == KEY_MENU)
        {
            DPH_EditCommit();
            return;
        }

        if (Key == KEY_EXIT)
        {
            edit_mode      = 0u;
            edit_len       = 0u;
            gUpdateDisplay = true;
        }

        return;
    }

    switch (Key)
    {
        case KEY_UP:
        case KEY_DOWN:
            if (sub == 0u && phase == DPH_READY && hdr.count > 1u)
            {
                /* "<" walks back through the table, ">" walks forward: the
                 * arrow on the key is the direction, not the list index. */
                if (Key == KEY_UP)
                    sel = (uint8_t)((sel + hdr.count - 1u) % hdr.count);
                else
                    sel = (uint8_t)((sel + 1u) % hdr.count);

                if (DPH_LoadEntry(sel))
                {
                    DPH_TakeName();
                    DPH_TuneSafe(cur.freq10);
                }
                else
                {
                    /* FIX: 坏条目读不出来，把 sel 退回去。以前这里什么都不做，
                     * 光标停在一个读不出来的条目上，屏幕上却是上一条的残留
                     * 数据，操作员以为切过去了。 */
                    sel = (Key == KEY_UP)
                        ? (uint8_t)((sel + 1u) % hdr.count)
                        : (uint8_t)((sel + hdr.count - 1u) % hdr.count);
                }

                /* a different pass means a different countdown */
                auto_armed   = false;
                auto_prepped = false;
                auto_alert   = 0;

                gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
                gUpdateDisplay = true;
            }
            else
            {
                /* 预听/尾音 = 手动改频；跟踪 = ±1 s 挪进度（就绪页上面已经
                 * 处理过了，StepKey 里也只认这三相） */
                DPH_StepKey(Key);
            }
            break;

        case KEY_MENU:
            if (sub == 1u)
            {
                edit_mode = 1u;
                edit_len  = 0u;
                gUpdateDisplay = true;
            }
            else if (sub == 2u && !cal_run)
            {
                cal_run   = true;
                cal_tick0 = SCHEDULER_GetTick10ms();
                edit_mode = 0u;
                edit_len  = 0u;
                gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
                gUpdateDisplay = true;
            }
            else if (sub == 0u && ext_ctrl)
            {
                /* A plan: while the phone drives the PLL the start key does
                 * nothing, but silence looks like a dead radio. Flash LOCK
                 * for two seconds and beep once so the operator knows the key
                 * was seen and refused, not broken. */
                ext_lock_until = SCHEDULER_GetTick10ms() + 200u;
                gBeepToPlay    = BEEP_1KHZ_60MS_OPTIONAL;
                gUpdateDisplay = true;
            }
            else if (sub == 0u && (phase == DPH_READY || phase == DPH_PRE))
            {
                /* B/C：开跑。短按 M 就是"现在按表跑"，不看时钟也不问 AOS ——
                 * 没校过钟的机器上这是唯一能跟这颗星的路子。早于 AOS 按也安全：
                 * DPH_BeginRun 把原点推到真 AOS 上，DPH_RunElapsed 在此之前
                 * 一直返回 0（停在第 0 个样点）。
                 *
                 * 但**不能在这一拍就开跑**：app.c 在去抖完成时派发的正是
                 * "短按"，长按的 held 还在后面 —— 当场开跑会把长按那条路
                 * （进预听 + 武装）永久堵死，见松手分支顶上的长注释。
                 * 所以这里只挂起，真正的开跑在松手那一刻。 */
                menu_tap_pending = true;
            }
            else if (sub == 0u && phase == DPH_POST)
            {
                /* 尾音页没有"下一步"：M 在这儿不该有动作，但也不能安静地
                 * 吞掉 —— 响一声让操作员知道键收到了、这一页到此为止。 */
                gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
            }
            break;

        case KEY_EXIT:
            gBeepToPlay = BEEP_1KHZ_60MS_OPTIONAL;

            if (edit_mode != 0u)
            {
                edit_mode      = 0u;
                edit_len       = 0u;
                gUpdateDisplay = true;
            }
            else if (sub != 0u)
            {
                sub            = 0u;
                gUpdateDisplay = true;
            }
            else if (cal_run)
            {
                /* FIX: 校准会话放弃时原来不清 cal_run。半小时后误按两位数字，
                 * 那个还没测准的 ppm 就被永久写进 flash，而且没有任何提示。 */
                cal_run        = false;
                gUpdateDisplay = true;
            }
            else if (phase == DPH_PRE)
            {
                /* B → A：预听页 EXIT 只有一层含义 —— 退回就绪页，留住选好的
                 * 这颗星和它的亚音。彻底退页要从就绪页再按一次 EXIT。
                 *
                 * 这里连 bKeyHeld 一起吞：按久一点会先触发一次本分支（相位变
                 * 成 READY），接下来的 held 事件就落到最后那条 else 上，等于
                 * "按久一点直接退出页面"。既然这一页不再有长按第二含义，就把
                 * 连发全部吃掉。 */
                if (!bKeyHeld)
                    DPH_BackToReady();
            }
            else if (phase == DPH_RUN)
            {
                DPH_FinishRun();
            }
            else if (phase == DPH_EXT)
            {
                /* 交还手机占着的频率再退页。只调 DPH_Leave 的话 ext_ctrl /
                 * ext_page_on 仍然是真，下一个 tick 的自动接管立刻把页面
                 * 拉回来，EXIT 按下去像坏了一样。 */
                DOPPLER_SetExtControl(false);
                DPH_Leave();
            }
            else if (ext_ctrl)
            {
                /* App 接管了 PLL 但没要页面（0x076E=0）时的 EXIT：直接
                 * 退页会把操作员丢在主界面上，而频率还在手机手里 ——
                 * 屏幕上写着他的信道，实际收的是卫星下行。先交还再退。 */
                DOPPLER_SetExtControl(false);
                DPH_Leave();
            }
            else
            {
                DPH_Leave();
            }
            break;

        default:
            break;
    }
}

/* ------------------------------------------------------------------ */
/* display                                                            */
/* ------------------------------------------------------------------ */

/* BK4819_GetRSSI_dBm() returns REG_67/2 - 160, i.e. -160 (no signal) up to +95
 * (railed). Compare against the signed value: taking the absolute value first
 * would read a railed strong signal as "2 bars" and an empty channel as
 * "5 bars", which is exactly backwards. */

/* $D 的读数不在这里算。信号表只有一个口径：radio.c 的 RADIO_SignalDbm()
 * （峰值保持 + 频段修正 + RADIO_DBM_FLOOR/CEIL 钳位），主界面 S 表调的是同一个
 * 函数。以前这里自己写过一版 8 次平均，于是同一个信号在过境页与主界面能差
 * 十几 dB —— 那正是本项目反复出事的"同一个量两份算法"。
 * 发射期间要作废保持值（RADIO_SignalReset），否则松手后头几秒挂着发之前的
 * 峰值，那又是另一种"一动不动"。
 */

/* ------------------------------------------------------------------ draw */

/* UI_DrawRectangleBuffer strokes the outline only, so filled elements are
 * painted row by row. */
/* Pass progress: boxed bar with the percentage outside it. */
static void DPH_Progress(uint8_t x0, int16_t y)
{
    uint32_t elapsed;
    uint32_t total;
    uint16_t width;
    int16_t  i;

    /* UI_DrawRectangleBuffer/UI_DrawLineBuffer write straight into
     * gFrameBuffer without bounds checks, so the geometry has to stay inside
     * 128x56 here or a layout dragged too far down corrupts RAM. */
    if (x0 > (uint8_t)(LCD_WIDTH - 89u))
        x0 = (uint8_t)(LCD_WIDTH - 89u);
    if (y > (int16_t)(FRAME_LINES * 8u - 7u))
        y = (int16_t)(FRAME_LINES * 8u - 7u);

    /* 第二套逻辑：进度条画的是手机推上来的百分比，与固件过境表无关。 */
#if DPH_EXT_PAGE
    if (phase == DPH_EXT)
    {
        uint8_t pc = ext_have ? ext_progress : 0u;

        if (pc > 100u)
            pc = 100u;

        width = (uint16_t)(((uint32_t)pc * 86u) / 100u);
    }
    else
#endif
    {
        if (phase != DPH_RUN && phase != DPH_POST)
            return;

        elapsed = DPH_RunElapsed() / 100u;
        total   = cur.dur_s;

        if (total == 0u)
            return;

        if (elapsed >= total)
            elapsed = total;

        width = (uint16_t)((elapsed * 86u) / total);
    }

    UI_DrawRectangleBuffer(gFrameBuffer, (int16_t)x0, y, (int16_t)(x0 + 88), (int16_t)(y + 6), true);

    if (width > 0u)
    {
        for (i = 1; i <= 5; i++)
            UI_DrawLineBuffer(gFrameBuffer, (int16_t)(x0 + 1), (int16_t)(y + i),
                              (int16_t)(x0 + 1 + width), (int16_t)(y + i), true);
    }
}

/* Filled triangle pointing right, 4 px wide by 7 px tall. The glyph tables
 * have no such character and the pointer has to move between two rows, so it
 * is painted directly. */
static void DPH_Tri(int16_t x, int16_t y)
{
    int16_t c;
    int16_t r;

    for (c = 0; c < 4; c++)
    {
        int16_t h = (int16_t)(7 - 2 * c);

        for (r = 0; r < h; r++)
            DPH_Pixel((uint8_t)(x + c), (uint8_t)(y + c + r));
    }
}

/* The pointer follows whatever layout row starts with "RX" or "TX", so it
 * keeps sitting next to the right frequency after the layout is rearranged
 * instead of being nailed to a hard-coded row. */
static void DPH_TriAuto(void)
{
    const char *tag = (gCurrentFunction == FUNCTION_TRANSMIT) ? "TX" : "RX";
    uint8_t i;

    for (i = 0u; i < DPH_ITEM_COUNT; i++)
    {
        const dph_item_t *it = &dph_layout[i];

        if (it->page != 1u)
            continue;

        /* RUN 页上行那一行现在是 "$V $Y"：$V 展开成 TX 或 RX，模板首字母
         * 已经不是 'T' 了。只按模板首字母比，发射时找不到上行行，三角标
         * 整条消失（接收时又找不到 RX 行——"RX $F" 还在，所以只有发射坏，
         * 更难查）。这里把 "$V" 当成上行行的标记。 */
        if (it->text[0] == '$' && it->text[1] == 'V')
        {
            if (tag[0] != 'T')
                continue;
        }
        else if (it->text[0] != tag[0] || it->text[1] != tag[1])
        {
            continue;
        }

        DPH_Tri((it->x > 4u) ? (int16_t)(it->x - 4) : 0, it->y);
        return;
    }
}

static void DPH_StatusRule(void)
{
    /* The status bar is blanked on this page; a single horizontal rule takes
     * its place so the top of the screen is not empty. */
    uint8_t i;

    memset(gStatusLine, 0, sizeof(gStatusLine));

    for (i = 2u; i < LCD_WIDTH - 2u; i++)
        gStatusLine[i] = 0x08u;      /* one pixel, a little below the top edge */

    /* 键盘锁开着就把那把 9x8 的小钥匙盖在右端（F 长按开关，见
     * DOPPLER_ProcessKeys）。主界面的状态栏本来就会画它（ui/status.c），
     * 可这一页被 DPH_StatusRule 换成一条横线、状态栏不再刷新，所以得自己
     * 补上，否则锁了看不见、解锁也没反馈。整行 128 px，钥匙 9 px 刚好贴在
     * 119..127。 */
    if (gEeprom.KEY_LOCK)
        memcpy(&gStatusLine[LCD_WIDTH - (uint8_t)sizeof(gFontKeyLock)],
               gFontKeyLock, sizeof(gFontKeyLock));
}


/* ---- layout table ---------------------------------------------------
 * Every string on this page comes from dph_layout[] (see doppler.h). The
 * table is written by layout_editor.html, so the wording and the positions
 * can be changed without touching this file.
 */
#define DPH_TINY_STEP   4u
#define DPH_SMALL_STEP  7u
#define DPH_BIG_STEP    13u

static void DPH_Pixel(uint8_t x, uint8_t y)
{
    if (x >= LCD_WIDTH || y >= (FRAME_LINES * 8u))
        return;

    gFrameBuffer[y >> 3][x] |= (uint8_t)(1u << (y & 7u));
}

/* 返回 uint16：以前是 uint8，长一点的字符串 n*step 直接回绕，
 * 右对齐的 x = it->x - w 就下溢成一个 250 这样的值。 */
static uint16_t DPH_TextWidth(const char *s, uint8_t font)
{
    uint16_t n = 0;

    while (*s++)
        n++;

    return (uint16_t)(n * (font == 0u ? DPH_TINY_STEP
                         : font == 3u ? DPH_BIG_STEP
                                      : DPH_SMALL_STEP));
}

static void DPH_DrawTiny(const char *s, uint8_t x, uint8_t y)
{
    for (; *s; s++, x += DPH_TINY_STEP)
    {
        uint8_t ch = (uint8_t)*s;
        uint8_t c;

        if (ch < 0x21u || ch > 0x7Eu)
            continue;

        for (c = 0; c < 3u; c++)
        {
            uint8_t bits = gFont3x5[ch - 0x20u][c];
            uint8_t r;

            for (r = 0; r < 6u; r++)
                if ((bits >> r) & 1u)
                    DPH_Pixel((uint8_t)(x + c), (uint8_t)(y + r));
        }
    }
}

static void DPH_DrawSmall(const char *s, uint8_t x, uint8_t y, bool bold)
{
    for (; *s; s++, x += DPH_SMALL_STEP)
    {
        uint8_t ch = (uint8_t)*s;
        uint16_t base;
        uint8_t c;

        if (ch < 0x21u || ch > 0x7Eu)
            continue;

        base = (uint16_t)((ch - 0x21u) * 42u);

        for (c = 0; c < 6u; c++)
        {
            uint8_t r;

            for (r = 0; r < 7u; r++)
            {
                uint16_t i = (uint16_t)(base + c * 7u + r);

                if ((gFontSmallPacked[i >> 3] >> (i & 7u)) & 1u)
                {
                    DPH_Pixel((uint8_t)(x + c), (uint8_t)(y + r));

                    if (bold)
                        DPH_Pixel((uint8_t)(x + c + 1u), (uint8_t)(y + r));
                }
            }
        }
    }
}


/**
 * 追加一段格式化文本，返回新的写入位置。
 *
 * 不能写 `n += snprintf(...)`：snprintf 截断时返回的是“本该写入的长度”，
 * n 会冲过 cap，后面 out[n] = 0 就是越界写（out 是调用方栈上的 40 字节）。
 * 这里统一用 strlen 量实际长度，永远钳在 cap 以内。
 */
static uint8_t DPH_Put(char *out, uint8_t n, uint8_t cap, const char *fmt, ...)
{
    va_list ap;

    if (n >= cap)
        return cap;

    va_start(ap, fmt);
    vsnprintf(out + n, (size_t)(cap - n), fmt, ap);
    va_end(ap);

    out[cap - 1u] = '\0';

    return (uint8_t)strlen(out);
}

static void DPH_Expand(char *out, uint8_t cap, const char *tpl, uint32_t elapsed)
{
    uint8_t n = 0;

    while (*tpl && n + 8u < cap)
    {
        if (*tpl != '$' || tpl[1] == '\0')
        {
            out[n++] = *tpl++;
            continue;
        }

        tpl++;

        /* 第二套逻辑：手机推什么就显示什么，固件的过境表一概不参与。
         * 没有数据（刚接管那一瞬）显示 "--"，不回退到固件自己算的值。 */
#if DPH_EXT_PAGE
        if (phase == DPH_EXT && *tpl != 'Z' && *tpl != 'Q' && *tpl != 'D')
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

                case 'V':
                    /* FIX(T-2): 原来判的是"手机有没有给上行"，于是手机给了
                     * 上行、操作员没按 PTT 时，屏幕写着 TX、电台却在接收，
                     * 而同一屏的三角标按 gCurrentFunction 画在 RX 行 —— 自相
                     * 矛盾。改成与三角标同源：真在发射才写 TX。 */
                    n = DPH_Put(out, n, cap,
                                (gCurrentFunction == FUNCTION_TRANSMIT) ? "TX" : "RX");
                    continue;

                case 'Y':
                    if (DPH_EXT_RXONLY())
                        n = DPH_Put(out, n, cap, "ONLY");
                    else
                        n = DPH_Put(out, n, cap, "%u.%05u",
                                    (unsigned)(ext_tx10 / 100000u),
                                    (unsigned)(ext_tx10 % 100000u));
                    continue;

                /* 手机推来的多普勒偏移，Hz，带符号。
                 *
                 * 原来这一格写的是 'D'，而上面那个 if 明确排除了 'D'（$D 是
                 * 芯片的 dBm，由下面的公共 switch 处理），所以整段是死代码：
                 * 手机推的 ext_dopp 在屏幕上根本没有入口，$O 又落到公共分支
                 * 恒显示 "+0"。现在挪到 'O' 上，$O 在第二套逻辑里就是真值。 */
                case 'O':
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
                    /* FIX(T-5): 这里原来把"时钟"那一格改写成卫星名，接管之后
                     * 操作员就看不到时间了。星名由 $S 承担，这里保持墙钟，
                     * 与第一套逻辑下同一位显示的东西一致。 */
                    if (!clk_valid)
                        n = DPH_Put(out, n, cap, "--:--:--");
                    else
                    {
                        uint32_t t = DPH_ClockSec() % 86400u;

                        n = DPH_Put(out, n, cap, "%02u:%02u:%02u",
                                    (unsigned)(t / 3600u),
                                    (unsigned)((t / 60u) % 60u),
                                    (unsigned)(t % 60u));
                    }
                    continue;

                case 'J':
                    n = DPH_Put(out, n, cap, "APP");
                    continue;

                default:
                    /* 这一格已经把字母吃掉了，退回去让下面的 switch 再读一次，
                     * 否则 $S / $M / $U 这类仍该由固件算的项会错位一格。 */
                    tpl--;
                    break;
            }
        }
#endif

        switch (*tpl++)
        {
            case 'F':
            {
                uint32_t f;

                /* 这一格永远是接收频率，发射时也不许变。
                 *
                 * 原来发射中会改成 gRxVfo->pTX->Frequency，于是上层数字和下层
                 * 的 $Y 发射频率变成同一个数、三角标却已经跳到上行行 ——
                 * 操作员看到的是"两行一模一样"，分不清哪个是收、哪个是发，
                 * 也看不出接收机在这趟里被多普勒推到了哪儿。发射频率本来
                 * 就有自己的一行，这里只报接收。
                 */
                if (phase == DPH_RUN || phase == DPH_PRE || phase == DPH_POST)
                    f = gRxVfo->pRX->Frequency;   /* what the radio really sits on */
                else
                    f = cur.freq10;
                /* f is in 10 Hz units: 1 MHz is 100000 of them, so five
                 * decimals resolve the tuning to 10 Hz. Four decimals used to
                 * quantise a whole Doppler shift into a couple of steps. */
                n = DPH_Put(out, n, cap, "%u.%05u",
                                       (unsigned)(f / 100000u),
                                       (unsigned)(f % 100000u));
                break;
            }

            case 'E':
                n = DPH_Put(out, n, cap, "%u",
                                       (unsigned)(phase == DPH_RUN
                                                  ? DPH_AngleAt(elapsed * 10u)
                                                  : cur.max_el));
                break;

            case 'G':          /* slant range, km */
            {
                uint16_t km = DPH_RangeAt(elapsed * 10u);

                n = DPH_Put(out, n, cap, "%u", km);
                break;
            }

            case 'H':          /* range rate, 0.01 km/s with sign */
            {
                int32_t rate = (int32_t)DPH_RateAt(elapsed * 10u);
                char    sign = '+';

                if (rate < 0)
                {
                    sign = '-';
                    rate = -rate;
                }

                /* F6：这一格和 EXT 页的 $H 是同一个 "km/s"，以前却是两套
                 * 分辨率 —— 这里一位小数（0.1 km/s）、EXT 那支两位（主机
                 * 给的 ext_rate01 就是 0.01）。同一张版面换页数字宽度就变，
                 * 看着像换了台机器。现在统一两位。
                 * 表里的 rate 本身只到 0.1 km/s（表格式就是这一档），所以
                 * 第二位是从它推出来的 0；主机推来的 EXT 那条线是真正的
                 * 0.01。分辨率不撒谎：多了个 0，不是多了个测量值。 */
                n = DPH_Put(out, n, cap, "%c%d.%02d",
                                       sign, (int)(rate / 10),
                                       (int)((rate % 10) * 10));
                break;
            }

            case 'D':
            {
                /* 发射时 BK4819 的 RSSI 读数是无效的：芯片在出载波，
                 * 这一格以前会跳到 -150 或者乱跳，操作员以为灵敏度坏了。
                 * 发射期间直接写 "--"。 */

                if (gCurrentFunction == FUNCTION_TRANSMIT)
                {
                    /* 发射中这一格无效（芯片在出载波），而且**保持值要作废**：
                     * 否则松手后头几秒屏幕上挂着按键之前那一级峰值，操作员
                     * 最想知道"有没有信号"的那几秒反而读到假数。 */
                    RADIO_SignalReset();
                    n = DPH_Put(out, n, cap, "--");
                    break;
                }

                /* 这一格的口径全在 radio.c 的 RADIO_SignalDbm() 里，这里只负责
                 * 印。为什么不再自己算：
                 *
                 * 1) 主界面 S 表与这一格以前各算各的（一个瞬时值、一个平均值），
                 *    同一阵干扰两页能差十几 dB —— 本项目所有严重 bug 都是这种
                 *    "同一个量两份算法"。现在两页调同一个函数。
                 * 2) 芯片给的 REG_67/2-160 是**检波器口**的相对指示（基准固件
                 *    把 `- BK4819_GetRxGain_dB()` 注释掉了），所以只保证同尺与
                 *    跟随，不保证绝对功率；频谱/猎狐/主界面都另加
                 *    dBmCorrTable[band]，这一格以前没加，同一信号两页差一整格。
                 * 3) 上下钳只有 RADIO_ClampDbm 一份：[RADIO_DBM_FLOOR,
                 *    RADIO_DBM_CEIL] = [-139, -53]。下限从 -125 挪到 -139 是
                 *    因为实测这台机器静默本底加完频段修正是 -129/-132 ——
                 *    地板压在本底之上，没信号时整段弱信号区会被夹成同一个数，
                 *    就是用户报的"一动不动"。旧的 `<-125` 封底字符串一并取消。
                 * 4) 响应速度也在同一个函数里定：瞬时采样 → 3 点中位数 → 1.5 dB
                 *    迟滞（详见 radio.c 那段注释）。以前这里是峰值保持 + 2 dB/s
                 *    慢降，撤掉信号后十几秒还在屏幕上挂着，读起来就是"不跟手"。
                 *    强信号侧的 AGC 增益补偿也在那里补，这一格只负责印。 */
                {
                    int16_t v;

                    if (!RADIO_SignalDbm(&v))
                    {
                        /* 连续约 2 s 检波器没有输出 = 没有读数。印 "--"：短，
                         * 不会被误读成某个电平，也不会像旧版那样把整段压进
                         * 一句封底话。 */
                        n = DPH_Put(out, n, cap, "--");
                        break;
                    }

                    n = DPH_Put(out, n, cap, "%d", (int)v);
                }
                break;
            }

            case 'O':
            {
                /* 跟踪中查数组；预听/尾音用这一页真正停着的偏移（含手动
                 * 微调的那几格）；就绪页才是 0。用 0 顶替预听/尾音会显示
                 * "+0"而芯片在 -2000 Hz 上 —— 又是屏与芯片两张皮。 */
                int32_t off = (phase == DPH_RUN)  ? DPH_OffsetAt(elapsed * 10u)
                                : (phase == DPH_PRE || phase == DPH_POST)
                                      ? hold_off : 0;

                n = DPH_Put(out, n, cap, "%+d", (int)off);
                break;
            }

            case 'P':
            {
                uint32_t total = cur.dur_s;
                uint32_t secs  = elapsed / 100u;
                unsigned pct   = (total == 0u) ? 0u
                               : (secs >= total ? 100u : (unsigned)((secs * 100u) / total));

                n = DPH_Put(out, n, cap, "%u", pct);
                break;
            }

            case 'L':
            {
                uint32_t total = cur.dur_s;
                uint32_t left;

                /* 跟踪中这一格必须是**带符号**的距 LOS 时间，不能拿
                 * elapsed（DPH_RunElapsed 已经把负值钳成 0）。
                 *
                 * 真机回报"按 ▲▼ 没有改变进度"就是这里：提前开始那一段
                 * （t0 在未来，el 为负）里 elapsed 恒等于 0，屏幕上永远是
                 * "整趟长度"这个数，按 ▲ 把原点往前挪 1 秒、按 ▼ 往后挪
                 * 1 秒，一个像素都不动 —— 而按 E5 修完之后页面也不跳了，
                 * 于是这颗键看起来彻底死了。
                 * el 为负时 left = total - el > total，正是"距 LOS 还有
                 * 多久"（提前量 + 整趟），按一下就会动。 */
                if (phase == DPH_RUN)
                {
                    int32_t  el    = (int32_t)(SCHEDULER_GetTick10ms() - t0_10ms);
                    uint32_t total10 = (uint32_t)cur.dur_s * 100u;

                    left = (el >= (int32_t)total10)
                         ? 0u
                         : (uint32_t)((int32_t)total10 - el) / 100u;
                }
                else
                {
                    uint32_t secs = elapsed / 100u;

                    left = (total > secs) ? (total - secs) : 0u;
                }

                n = DPH_Put(out, n, cap, "-%u:%02u",
                                       (unsigned)(left / 60u), (unsigned)(left % 60u));
                break;
            }

            case 'U':   /* total length of the pass, not the time already run */
            {
                uint32_t secs = cur.dur_s;

                n = DPH_Put(out, n, cap, "%u:%02u",
                                       (unsigned)(secs / 60u), (unsigned)(secs % 60u));
                break;
            }

            case 'S':
                /* FIX: 接管期间显示手机推来的星名。ext_name 以前解析完就
                 * 没有任何读者，屏幕永远写固件过境表里那颗星的名字 ——
                 * 手机在追 ISS、屏幕上却是 AO-91，而 nameLen 字段成了死数据。 */
                n = DPH_Put(out, n, cap, "%s",
                            (ext_ctrl && ext_have && ext_name[0] != '\0')
                                ? ext_name : name);
                break;

            case 'N':
                n = DPH_Put(out, n, cap, "%u",
                                       (unsigned)(sel + 1u));
                break;

            case 'T':
                n = DPH_Put(out, n, cap, "%u",
                                       (unsigned)hdr.count);
                break;

            case 'M':
                n = DPH_Put(out, n, cap, "%u",
                                       (unsigned)cur.max_el);
                break;

            case 'B':
        {
            char t[6];

            DPH_DateAt((uint8_t)(cur.flags & 0x0Fu), t);
            /* 走 DPH_Put：裸 snprintf 截断时返回的是"本该写入的长度"，
             * n 会冲过 cap，下一次 out+n 就是越界写。 */
            n = DPH_Put(out, n, cap, "%s", t);
            break;
        }

        case 'A':
            {
                uint32_t sec = (uint32_t)cur.aos_min * 2u;

                n = DPH_Put(out, n, cap, "%02u:%02u",
                                       (unsigned)(sec / 3600u),
                                       (unsigned)((sec / 60u) % 60u));
                break;
            }

            case 'W':
                n = DPH_Put(out, n, cap, "%d.%dK",
                                       (int)(span_hz / 1000), (int)((span_hz % 1000) / 100));
                break;

            case 'C':   /* wall clock */
            {
                if (!clk_valid)
                {
                    n = DPH_Put(out, n, cap, "--:--:--");
                }
                else
                {
                    uint32_t t = DPH_ClockSec() % 86400u;

                    n = DPH_Put(out, n, cap, "%02u:%02u:%02u",
                                (unsigned)(t / 3600u),
                                (unsigned)((t / 60u) % 60u),
                                (unsigned)(t % 60u));
                }
                break;
            }

            case 'K':   /* time counted since the calibration was started */
            {
                uint32_t e = cal_run
                           ? ((SCHEDULER_GetTick10ms() - cal_tick0) / 100u)
                           : 0u;

                if (e > 5999u)
                    e = 5999u;

                n = DPH_Put(out, n, cap, "%02u:%02u",
                                       (unsigned)(e / 60u), (unsigned)(e % 60u));
                break;
            }

            case 'X':   /* measured trim as 1.xxxx */
            {
                uint32_t v = (uint32_t)(1000000 + clk_ppm);

                n = DPH_Put(out, n, cap, "%u.%04u",
                                       (unsigned)(v / 1000000u),
                                       (unsigned)((v % 1000000u) / 100u));
                break;
            }

            case 'R':   /* seconds until AOS */
            {
                int32_t l = DPH_AosLeft();

                if (l < 0)
                {
                    n = DPH_Put(out, n, cap, "--:--");
                }
                else if (l < 3600)
                {
                    unsigned m = (unsigned)(l / 60);

                    n = DPH_Put(out, n, cap, "%um",
                                           m ? m : 1u);
                }
                else
                {
                    unsigned m = (unsigned)(l / 60);

                    n = DPH_Put(out, n, cap, "%uh%um",
                                           m / 60u, m % 60u);
                }
                break;
            }

            case 'I':   /* digits typed so far */
            {
                uint8_t j;

                {
                    uint8_t want = (edit_mode == 1u) ? 10u : 6u;

                    for (j = 0; j < want && (uint8_t)(n + 1u) < cap; j++)
                        out[n++] = (j < edit_len) ? (char)('0' + edit_buf[j]) : '-';
                }

                out[n] = '\0';
                break;
            }

            case 'V':   /* 谁在发射。EXT 分支有一份自己的实现，但离线过境页
                         * 走的是这里——少了它屏幕上会原样印出 "$V"。 */
                n = DPH_Put(out, n, cap, "%s",
                            (gCurrentFunction == FUNCTION_TRANSMIT) ? "TX" : "RX");
                break;

            case 'Y':   /* uplink, compensated exactly like the real TX path */
            {
                uint32_t u = cur.up10;

                if (u == 0u)
                {
                    n = DPH_Put(out, n, cap, "--------");
                    break;
                }

                if (gCurrentFunction == FUNCTION_TRANSMIT && gRxVfo->pTX->Frequency != 0u)
                    u = gRxVfo->pTX->Frequency;   /* 真写进芯片的那个值 */
                else
                    /* 上面那句注释说"和真实发射路径一样补偿"，而原来只有 RUN
                     * 一个相位真的补偿：READY/PRE/POST 三页印的是标称上行，
                     * 按下 PTT 出去的是补偿后的（READY 用 AOS 样点、预听尾音
                     * 用 hold_off）。现在四个相位都走 DPH_TxOffsetNow，这一格
                     * 的含义统一成"现在按下去会发在哪个频点上"。 */
                    u = DPH_Tx10WithOff(DPH_TxOffsetNow(elapsed));

                n = DPH_Put(out, n, cap, "%u.%05u",
                                       (unsigned)(u / 100000u), (unsigned)(u % 100000u));
                break;
            }

            case '!':   /* FIX(U-F-ARMED): 武装提示。原来长按 MENU 武装之后
                         * 屏幕上一点变化都没有，操作员不知道该不该再按。
                         *
                         * 现在这一格同时是"M 键怎么用"的提示位：就绪页印
                         * "M RUN  HOLD:PRE"（短按开跑、长按进预听），预听页
                         * 只印 "M RUN"（长按在这里是重复动作，不必再提）。
                         * 武装中一律印 ARMED —— 那时候唯一要紧的信息是
                         * "它到点会自己跑，别乱按"。 */
                if (auto_armed)
                    n = DPH_Put(out, n, cap, "ARMED");
                else if ((int32_t)(SCHEDULER_GetTick10ms() - arm_refused_until) < 0)
                    n = DPH_Put(out, n, cap, "NO ARM");
                else if (phase == DPH_READY)
                    n = DPH_Put(out, n, cap, "M RUN  HOLD:PRE");
                else
                    n = DPH_Put(out, n, cap, "M RUN");
                break;

            case 'Z':   /* uplink sub-audible tone —— 读真正在用的那份发射配置 */
            {
                /* 亚音的真值只报一份：发射配置（dph_vfo 里那份 pTX/pRX）。
                 * 以前这里两支都是骗人的：
                 *  - EXT 恒印 "T--"，注释声称"接管时把亚音关了"。但
                 *    DOPPLER_SetExtControl 做的是**还原操作员原亚音**，信道
                 *    本来带 67.0 Hz 就真的带 67.0 Hz 发出去，屏上却写着没有。
                 *  - 非 EXT 印过境表的 cur.ctcss10，而 DPH_SetTone 遇到不在
                 *    CTCSS_Options 50 项里的值会把 CodeType 留成 OFF，于是屏幕
                 *    印一个芯片里根本没有的亚音。
                 * 真值就是 DPH_TxCssRead 读出来的这一份 —— 也正是 PTT 按下时
                 * DPH_ToneApplyChip 写进芯片的同一份。 */
                uint16_t tone10 = 0u;
                bool     isDcs  = DPH_TxCssRead(&tone10);

                if (isDcs)
                {
                    n = DPH_Put(out, n, cap, "DCS");
                }
                else if (tone10 == 0u)
                {
                    n = DPH_Put(out, n, cap, "T--");
                }
                else
                {
                    n = DPH_Put(out, n, cap, "T%u.%u",
                                           (unsigned)(tone10 / 10u),
                                           (unsigned)(tone10 % 10u));
                }
                break;
            }

            case 'Q':   /* transmit power */
                n = DPH_Put(out, n, cap, "%s",
                                       DPH_PowerText());
                break;

            case '-':   /* 接收带宽：25 kHz / 12.5 kHz（数字键 3 切换）。
                         * READY 页与 RUN 页各印一格 "BW $-"，
                         * 12k5 档时字串变成 "BW 12k"。 */
                n = DPH_Put(out, n, cap, "%s",
                            (gRxVfo->CHANNEL_BANDWIDTH == BANDWIDTH_NARROW)
                                ? "12k" : "25k");
                break;

            case '*':   /* 跟踪中 ▲▼ 一格的步进，单位秒（数字键 1 循环）。
                         * RUN 页左下印成 "S3s"，即"一格 3 秒"。 */
                n = DPH_Put(out, n, cap, "%u",
                                       (unsigned)((nudge_s == 0u) ? 1u : nudge_s));
                break;

            case '@':   /* 空表页：把 LoadHeader 的拒收原因翻成人话 */
                switch (dph_tbl_err)
                {
                    case 1u:
                        n = DPH_Put(out, n, cap, "%s", "NO TABLE");
                        break;
                    case 2u:
                        n = DPH_Put(out, n, cap, "VER %u %s",
                                    (unsigned)hdr.version, "ONLY");
                        break;
                    case 3u:
                        n = DPH_Put(out, n, cap, "%s", "BAD HDR");
                        break;
                    case 4u:
                        n = DPH_Put(out, n, cap, "%s", "BAD COUNT");
                        break;
                    case 5u:
                        n = DPH_Put(out, n, cap, "%s", "BAD LAYOUT");
                        break;
                    default:
                        n = DPH_Put(out, n, cap, "%s", "NO DATA");
                        break;
                }
                break;

            case 'J':   /* who owns the PLL: "", "APP" or a short "LOCK" flash */
            {
                uint32_t now = SCHEDULER_GetTick10ms();

                if (ext_ctrl && (int32_t)(ext_lock_until - now) > 0)
                    n = DPH_Put(out, n, cap, "%s", "LOCK");
                else if (ext_ctrl || (int32_t)(ext_shown_until - now) > 0)
                    n = DPH_Put(out, n, cap, "%s", "APP");
                else
                    n = DPH_Put(out, n, cap, "%s", "");
                break;
            }

            /* ---- 信息页（page 6）专用的非字母占位符 --------------------
             * 26 个字母早被上面的占位符占光了，这里用符号。注意别与布局里
             * "$P%" 的写法混淆：那是 $P 后面跟一个字面百分号，而 "$%" 是
             * 独立的编译日期。EXT 阶段也走得到这里：EXT 那个 switch 的
             * default 会 tpl-- 退回来交给这一段，所以信息页在接管期间照样
             * 显示真实值。 */
            case '#':   /* 固件版本，来自构建期 -include 的 VERSION_STRING */
                n = DPH_Put(out, n, cap, "%s", DPH_FW_TAG);
                break;

            case '%':   /* 编译日期。字符串常量，不占 RAM */
                n = DPH_Put(out, n, cap, "%s", __DATE__);
                break;

            case '&':   /* 编译时间 */
                n = DPH_Put(out, n, cap, "%s", __TIME__);
                break;

            case '?':   /* 当前 phase 号，与 0x076A 回包第 6 字节同一个口径 */
                n = DPH_Put(out, n, cap, "%u", (unsigned)phase);
                break;

            case '=':   /* 电池电压。gBatteryVoltageAverage 的单位是 10 mV */
                /* 单位是 10 mV/LSB（battery.c:146-148 的 `(Voltage*760)/校准值`
                 * 满电 ≈ 828），所以整数位是 /100、小数位是 %100 —— 这里以前
                 * 写的是 /10 与 %10，等于把 100 mV 当整数位、10 mV 当小数位，
                 * 828 被打成 "82.8V"。状态栏（ui/status.c:78）用的是 /100、%100
                 * → 8.28，同一块电池两个页面差 10 倍，还容易被当成"电池坏了"。
                 * 现在与状态栏同口径，并且照旧不引入浮点。 */
                n = DPH_Put(out, n, cap, "%u.%02uV",
                            (unsigned)(gBatteryVoltageAverage / 100u),
                            (unsigned)(gBatteryVoltageAverage % 100u));
                break;

            case '^':   /* 过境表条数 + 表日期（hdr.date = (y-2000)<<9 | m<<5 | d） */
                if (!table_ok || hdr.date == 0u)
                {
                    n = DPH_Put(out, n, cap, "%s", "--");
                }
                else
                {
                    n = DPH_Put(out, n, cap, "%u %02u-%02u-%02u",
                                (unsigned)hdr.count,
                                2000u + (unsigned)((hdr.date >> 9) & 0x7Fu),
                                (unsigned)((hdr.date >> 5) & 0x0Fu),
                                (unsigned)(hdr.date & 0x1Fu));
                }
                break;

            case '<':   /* 本次开机后真正落到芯片上的调谐次数 */
                n = DPH_Put(out, n, cap, "%u", (unsigned)tune_count);
                break;

            case '>':   /* 校准 ppm，带符号；读的就是钳位后的实际生效值 */
            {
                int32_t p = clk_ppm;

                if (p < 0)
                    n = DPH_Put(out, n, cap, "-%u", (unsigned)(-p));
                else
                    n = DPH_Put(out, n, cap, "+%u", (unsigned)p);
                break;
            }

            case '+':   /* 开机时长（10 ms tick 换算） */
            {
                uint32_t s = SCHEDULER_GetTick10ms() / 100u;

                if (s >= 3600u)
                    n = DPH_Put(out, n, cap, "%uh%um",
                                (unsigned)(s / 3600u),
                                (unsigned)((s / 60u) % 60u));
                else
                    n = DPH_Put(out, n, cap, "%um", (unsigned)(s / 60u));
                break;
            }

            default:
                out[n++] = '$';
                break;
        }
    }

    out[n] = '\0';
}

static void DPH_DrawPage(uint8_t page)
{
    /* 页面上"这一趟走到哪儿了"的钟。尾音页要的是跑完的样子（进度条满、
     * 剩余 0:00），所以和 DONE 一样按整趟长度算；预听页还没开跑，0。 */
    uint32_t elapsed = (phase == DPH_RUN)
                     ? DPH_RunElapsed()
                     : ((phase == DPH_DONE || phase == DPH_POST)
                            ? (uint32_t)cur.dur_s * 100u : 0u);
    uint8_t  i;

    for (i = 0; i < DPH_ITEM_COUNT; i++)
    {
        const dph_item_t *it = &dph_layout[i];
        char     buf[40];
        uint16_t w;
        uint8_t  x;

        if (it->page != page)
            continue;

        /* 右下角的 "100%" 和闪出来的 LOCK 是同一格，叠在一起两个都读不出。
         * 闪字只有两秒，这两秒把百分比让开。 */
        if (strstr(it->text, "$P%") != 0
            && (int32_t)(ext_lock_until - SCHEDULER_GetTick10ms()) > 0)
            continue;

        /* A receive-only bird has no uplink: drop the row instead of printing
         * a placeholder, so the space stays empty. */
        /* 只读卫星才没有上行，那一行才留白。第二套逻辑的上行在手机那一帧里
         * （ext_tx10），和过境表的 up10 无关——拿 up10 判断会把整行 TX 藏掉，
         * 于是接管之后屏幕上连发射频率都不显示。
         *
         * $Z（上行亚音）不跟着一起藏：它在这一页是**可以改的**（侧键二），
         * 藏起来就变成"按了键屏幕上什么都不说"，那正是交接-28 E2 报的现象。
         * 没有上行的时候它显示的是借来配置上现在装着的那颗（或 T--）。 */
        if (phase != DPH_EXT && cur.up10 == 0u && strstr(it->text, "$Y") != 0)
            continue;

        if (it->font == 4u)
        {
            DPH_Progress(it->x, it->y);
            continue;
        }

        DPH_Expand(buf, sizeof(buf), it->text, elapsed);

        if (it->font == 3u)
        {
            /* UI_PrintString 内部是 gFrameBuffer[Line] + ofs 直接交给字模，
             * 既不看 ofs 会不会超过 127，也不看 Line+1 还在不在数组里：
             * 字号 8x16 吃两行，Line 取到 6 就是写 gFrameBuffer[7]，整个跑到
             * 数组外面去了。这里三个都自己夹住，布局随便填也踩不到内存。
             * 另外 Start==End 才不会被它那句居中算式（uint8 下溢）带跑。 */
            uint16_t bw = DPH_TextWidth(buf, 3u);
            uint8_t  line = it->y;
            uint8_t  start;

            if (line > (uint8_t)(FRAME_LINES - 2u))
                line = (uint8_t)(FRAME_LINES - 2u);

            if (bw > LCD_WIDTH)
            {
                /* 装不下就砍字。DPH_BIG_STEP 是每个字的步进，砍到能放下为止。 */
                uint16_t maxc = LCD_WIDTH / DPH_BIG_STEP;

                if (maxc == 0u)
                    maxc = 1u;
                buf[maxc] = '\0';
                bw = DPH_TextWidth(buf, 3u);
            }

            if (it->align == 1u)
                start = (uint8_t)((LCD_WIDTH - bw) / 2u);
            else if ((uint16_t)it->x + bw > LCD_WIDTH)
                start = (uint8_t)(LCD_WIDTH - bw);
            else
                start = it->x;

            UI_PrintString(buf, start, start, line, (uint8_t)DPH_BIG_STEP);
            continue;
        }

        w = DPH_TextWidth(buf, it->font);

        /* 右对齐/居中都要先比一下宽度，不然 w 大于 it->x 时 uint8 下溢，
         * x 变成 250 这种值：DPH_Pixel 会逐像素丢掉（不炸内存），但这一行
         * 一个字都看不见，看着像"固件不显示"。 */
        if (it->align == 2u)
            x = (w >= it->x) ? 0u : (uint8_t)(it->x - w);
        else if (it->align == 1u)
            x = (w >= LCD_WIDTH) ? 0u : (uint8_t)((LCD_WIDTH - w) / 2u);
        else
            x = it->x;

        if (it->font == 0u)
            DPH_DrawTiny(buf, x, it->y);
        else
            DPH_DrawSmall(buf, x, it->y, it->font == 2u);
    }
}

/* ---- screen push ----------------------------------------------------
 * The tracking page is refreshed ten times a second; pushing all eight
 * pages every time made the LCD shimmer and, because a page that was
 * cleared but never re-sent stayed on glass, smeared the old digits under
 * the new ones. Compare against what is actually on the panel and send
 * only the pages that changed. The status row is compared too, so the
 * rule can be restored when the firmware repaints the status bar.
 */
static void DPH_Blit(void)
{
    uint8_t line;

    if (!dph_seeded)
    {
        ST7565_BlitFullScreen();
        ST7565_BlitStatusLine();

        memcpy(dph_prev_status, gStatusLine, LCD_WIDTH);

        for (line = 0; line < FRAME_LINES; line++)
            memcpy(dph_prev[line], gFrameBuffer[line], LCD_WIDTH);

        dph_seeded = true;
        return;
    }

    /* memcmp 在 newlib 里是字对齐比较，128 字节一趟比逐字节循环快
     * 好几倍；这段每画一帧跑 7 次，是实打实的热点。 */
    if (memcmp(dph_prev_status, gStatusLine, LCD_WIDTH) != 0)
    {
        ST7565_BlitStatusLine();
        memcpy(dph_prev_status, gStatusLine, LCD_WIDTH);
    }

    for (line = 0; line < FRAME_LINES; line++)
    {
        if (memcmp(dph_prev[line], gFrameBuffer[line], LCD_WIDTH) == 0)
            continue;

        ST7565_BlitLine(line);
        memcpy(dph_prev[line], gFrameBuffer[line], LCD_WIDTH);
    }
}


void UI_DisplayDoppler(void)
{
    /* ---- 信息页（sub == 3）的刷新节流：每秒最多重绘一次 ----------------
     * 为什么是 1 s：ST7565 和 BK4819 共用同一条 SPI，DPH_Tune 改频、PLL 写、
     * RSSI 回读全在那条总线上排队。信息页有三格每个 tick 都可能变（$+ 开机
     * 时长、$= 电池、$< 调谐次数），差分推送"只在变时推"这句话在这里反而
     * 起了坏作用：每帧都有行要推。而 tick 在 READY/EMPTY 下是每 500 ms 来要
     * 一帧、RUN 下每 100 ms（发射中 200 ms）、EXT 下每来一帧数据就要一帧，
     * 跑频/发射正需要总线的时候，UI 以这个节奏插进去，PLL 写就被往后推 ——
     * 耳朵里是发射中"咔"的一下，屏幕上是跟踪突然落后半拍。
     * 1 s 是"人眼看得见数字在动"与"总线占用可忽略"的分界：一秒只画一帧，
     * 真正变化的也就 1~2 行，其余行差分直接跳过。这个节流对 sub == 3 无条件
     * 生效（RUN/EXT/发射中一样），所以跑频期间 UI 最多占 1/10 的总线。
     * 进页那一下不节流：DOPPLER_ProcessKeys 把 info_sec 推后一秒，保证按 5
     * 立刻出画。 */
    if (sub == 3u)
    {
        const uint8_t now_s = (uint8_t)(SCHEDULER_GetTick10ms() / 100u);

        if (now_s == info_sec)
            return;                 /* 这一秒已经画过：保持上一帧，不碰总线 */

        info_sec = now_s;
    }

    UI_DisplayClear();
    DPH_StatusRule();

    if (sub == 1u)
    {
        DPH_DrawPage(4);
    }
    else if (sub == 2u)
    {
        DPH_DrawPage(5);
    }
    else if (sub == 3u)
    {
        /* 信息页：只读快照。与 sub 1/2 同层放在 phase switch 之前，
         * 这样 READY/RUN/EXT/EMPTY 下按 5 都是同一页；
         * 跟踪本身不受影响——DPH_Tick10ms 只管相位，不看 sub。 */
        DPH_DrawPage(6);
    }
    else
    {
        switch (phase)
        {
            case DPH_READY: DPH_DrawPage(0); break;
            case DPH_RUN:   DPH_DrawPage(1); break;
            /* 预听 / 尾音是两张独立版面（page 7/8），不复用 READY：
             * READY 上那些"到 AOS 倒计时 / 第几趟"的格子在这一刻没有意义，
             * 而这两页要的大字提示 READY 上也没有位置放。 */
            case DPH_PRE:   DPH_DrawPage(7); break;
            case DPH_POST:  DPH_DrawPage(8); break;
            /* 第二套逻辑：界面就是 RUN 那一页，一个像素都不改，
             * 变的只是每个数字的来源（见 DPH_Expand）。 */
#if DPH_EXT_PAGE
            case DPH_EXT:   DPH_DrawPage(1); break;   /* 第二套逻辑沿用操作员自己排的 RUN 页 */
#endif
            case DPH_DONE:  DPH_DrawPage(2); break;
            default:        DPH_DrawPage(3); break;
        }
    }

    /* The pointer marks where the radio is listening or talking right now.
     * It sits beside the big receive frequency while receiving and hops down
     * to the uplink row while keyed. */
    /* 三角标的是"现在在看/在发哪一行"。EXT 下即使手机还没给上行，
     * 屏幕上也必须有一个指示，否则整页看着像没接管成功。 */
    if (sub == 0u && phase == DPH_RUN && cur.up10 != 0u)
        DPH_TriAuto();
    if (sub == 0u && phase == DPH_EXT
        && (ext_rx10 != 0u || ext_tx10 != 0u || tx_hold))
        DPH_TriAuto();

    /* 发射时不再往屏幕上盖章。UI_PrintString 画的是 8x16 的大字，压在
     * 频率那一行上就是 TX 变得特别大、三角只剩一半；而这颗三角本来就会
     * 移到 TX 那一行，配上 TX 145.98868 已经把话说清了。 */

    DPH_Blit();
}

/**
 * 当前页面阶段，给 App 的 0x076A 自检用。
 *
 * FIX(F-P2-注释): 这里原来写着"返回 bit0..bit4 位图"，实现却一直是
 * `return (uint8_t)phase`。真正的位图在 DOPPLER_ExtState() 里
 * （0x01 接管 / 0x02 过境中 / 0x04 有表 / 0x08 武装 / 0x10 过境页 /
 * 0x20 PTT / 0x40 发射中 / 0x80 刷写中）。两边口径与 App 对齐：
 * 0x076A 回包里的第 6 字节就是这里返回的阶段号，按数字理解，不要按位拆。
 *
 * 取值：DPH_OFF=0 / DPH_READY=1 / DPH_RUN=2 / DPH_DONE=3 / DPH_EMPTY=4 /
 *       DPH_EXT=5 / DPH_PRE=6 / DPH_POST=7
 *       （6/7 本轮新增，只能往末尾追加：PC 的 probe_fw.PHASE 与
 *       radio_proto.parse_fw_tag 都按这张表读数字）
 *
 * 这些量在 doppler.c 里都是 static，uart.c 看不到，所以只能从这里开个口子。
 * 旧固件没有这条命令，App 发 0x076A 会一直等到超时——这正是区分新旧固件的办法。
 */
uint8_t DPH_PhaseGet(void)
{
    return (uint8_t)phase;
}

/* 主机回读（0x0772 -> 0x0773）。两个都只读，不进状态机。
 * Ppm 返回的是 clk_ppm —— 读写两条路都按 DPH_PPM_MAX 钳过，
 * 所以它同时也是"真正写进 REG_3B 的那个数"，不是用户填的数。 */
const char *DPH_FwTag(void)
{
    return DPH_FW_TAG;
}

int32_t DPH_PpmGet(void)
{
    return clk_ppm;
}

/* F_CAL 菜单（menu.c 的 writeXtalFreqCal）写寄存器走这一支。
 * 参数是菜单里的粗调值，与 EEPROM 的 BK4819_XTAL_FREQ_LOW 同刻度 ——
 * 故意不读 gEeprom：旋钮预览（update_eeprom == false）时 EEPROM 里还是
 * 旧值，读它等于把刚拧的那一格又退回去。 */
void DPH_ApplyXtalFreqLow(int32_t freq_low)
{
    DPH_XtalWrite(freq_low);
}

/* 开机装载走这里：读校准记录 -> DPH_ApplyXtalTrim() -> DPH_XtalWrite()。
 * 三个分支（无记录 / CRC 坏 / 有记录）最后都会落一次 REG_3B，所以调用方
 * 不用再自己写那行裸的 `22656 + 粗调`。 */
void DOPPLER_LoadCal(void)
{
    DPH_LoadCal();
}

bool DOPPLER_ExtPageSet(bool on)
{
    ext_page_on = on;
    /* 关掉页面时如果正停在这一页，必须连控制权一起交还。
     * 只退 phase 的话 ext_ctrl 还是真：接收频率停在手机最后一帧上不动
     * （Tick 里两处 Tune 都被 if (!ext_ctrl) 挡着），屏幕却已经回到 READY
     * 页显示过境表的数字 —— 又是显示与实际不一致，而且只有等串口 6 s
     * 超时才自己好。 */
    if (!on && phase == DPH_EXT)
    {
        DOPPLER_SetExtControl(false);
    }
    return ext_page_on;
}

uint8_t DOPPLER_Proto(void)
{
    /* 刷完固件到底认不认第二套逻辑，以前只能靠"屏幕有没有切页"猜。
     * 现在报 **7**；6 是老口径（第二套逻辑页刚编进去那一版），App 从 v11 起
     * 按 ≥6 判"有第二套逻辑"，所以这里改数字不影响它那条判断。
     * FIX(D4): 这句注释原来说"3 就是这套"，和实际返回值对不上 ——
     * 协议号一旦被注释带错，后面读代码的人会以为 App 认的是 3。 */
    /* 7 起 0x0775 的 State 不再是 DOPPLER_ExtState() 那张位图，而是亚音自己的
     * 四位（ACCEPT/APPLIED/REJECT/PENDING），Tone10 也改成回显真正装进去的值。
     * 6 及以前回的是请求值本身、State 是 ext_ctrl 位图 —— 只靠"回显等不等于
     * 请求"分辨不出来（老固件永远相等），所以必须靠协议号。
     * proto 7 与"第二套逻辑页"无关，DPH_EXT_PAGE 仍然决定 6/2 那条老路。 */
    return DPH_EXT_PAGE ? 7u : 2u;
}

uint8_t DOPPLER_ExtState(void)
{
    uint8_t f = 0u;

    if (ext_ctrl)            f |= 0x01u;
    /* 接管期间 phase 是 DPH_EXT，只看 DPH_RUN 会让 App 整段过境都读到
     * "不在过境"。接管时以手机自己的 flags bit1 为准。
     *
     * 说清楚这一位的性质：EXT 阶段它是**手机自报值的回声**，不是电台的测量。
     * 过境是手机在算的，电台在这个模式下没有独立真相可报；强行只认自己的
     * DPH_RUN，会让 App 在整段追踪里显示"未过境"——那是换一个更难看的假。
     * 所以：任何要拿这一位做**决策**的代码，都不该用它；拿它当"电台认为
     * 现在在过境"的独立确认，是从这里读不出来的。目前 App 只用它显示，
     * 对账看的是 bit0（那是电台自己的 ext_ctrl，是真值）。 */
    if (phase == DPH_RUN
        || (phase == DPH_EXT && (ext_flags & 0x02u) != 0u))
        f |= 0x02u;
    if (table_ok)            f |= 0x04u;
    if (auto_armed)          f |= 0x08u;
    if (ext_page_on)         f |= 0x10u;
    /* 给 App 用的两个实时位：按下 PTT 了没有、芯片到底在不在发。
     * "发不出去"和"没按到"在屏幕上是一模一样的，只能靠这两位分开。 */
    if (tx_hold)             f |= 0x20u;
    if (gCurrentFunction == FUNCTION_TRANSMIT) f |= 0x40u;
    /* 0x80 = 手机正在刷写 flash/eeprom，这 6 秒里 PTT 是故意被吞掉的。
     * App 看到这一位就不用再怀疑固件，等刷写完再按即可。 */
    if (SerialFlashInProgress())              f |= 0x80u;

    return f;
}

/**
 * 第二套逻辑的数据帧（UART 0x076C）。
 *
 * 载荷（小端）：
 *   u32 rx10, u32 tx10, i16 dopp, u16 dist, i16 remain,
 *   i16 el01, i16 rate01, u8 progress, u8 flags, u8 nameLen, name[nameLen]
 *
 * 这一帧本身就是心跳。App 实测节拍 5 Hz（200 ms 一帧，见 MainScreen.kt），
 * 所以判死用的是 5 s 帧静默 + 串口 6 s 倒计时，谁先到用谁（见 Tick）。
 */
void DOPPLER_ExtPush(const uint8_t *p, uint8_t len)
{
    uint8_t  k = 0u;
    uint8_t  nameLen;
    uint32_t now;
    /* 上一帧的快照，用来判断这一帧到底有没有新东西 */
    const uint32_t o_rx = ext_rx10, o_tx = ext_tx10;
    const uint16_t o_di = ext_dist;
    const int16_t  o_dp = ext_dopp, o_rm = ext_remain;
    const int16_t  o_el = ext_el01, o_ra = ext_rate01;
    const uint8_t  o_pg = ext_progress, o_fl = ext_flags;
    const bool     o_hv = ext_have;
    char           o_nm[9];

    memcpy(o_nm, ext_name, sizeof(o_nm));

    /* 帧头固定 21 字节（见下面 p[0..20] 的偏移），名字段可有可无。
     * FIX(LEN): 以前这里写死 len < 28 就整帧丢弃，可"ISS"这种短名字算出来
     * 只有 24 字节 —— 帧被静默扔掉、回包只说"没接管"，两边都看不出原因；
     * App 那边为了绕开它专门把帧补零到 28。门槛改成真实布局的下限 21，
     * 名字长度再按实际收到的 len 收紧（3629 行那句）。补过零的老帧照样收。 */
    if (p == 0 || len < 21u)
        return;

    /* 外推用的历史：上一帧的"值 + 到达时刻"。必须在覆盖 ext_rx10 之前取。 */
    const uint32_t prev_rx10   = ext_rx10;
    const uint32_t prev_frame  = ext_frame_tick;

    ext_rx10   = (uint32_t)p[0]  | ((uint32_t)p[1]  << 8)
               | ((uint32_t)p[2]  << 16) | ((uint32_t)p[3] << 24);
    ext_tx10   = (uint32_t)p[4]  | ((uint32_t)p[5]  << 8)
               | ((uint32_t)p[6]  << 16) | ((uint32_t)p[7] << 24);
    {
        uint32_t v;

        if (!DPH_ExtFreq10(ext_rx10, &v))
            ext_rx10 = 0u;          /* 越界就是坏帧，下游的 != 0 判断会挡掉 */
        if (!DPH_ExtFreq10(ext_tx10, &v))
            ext_tx10 = 0u;
    }

    /* 只有"这一帧接收频率有效"时才更新外推历史：坏帧（ext_rx10 被置 0）
     * 不该污染斜率，否则下一拍会从 0 往外推。 */
    if (ext_rx10 != 0u && prev_rx10 != 0u)
    {
        ext_prev_rx10 = prev_rx10;
        ext_prev_tick = prev_frame;
    }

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
    ext_name[nameLen] = '\0';

    /* 接收频率也由这一帧决定，而且改由**固件自己去写芯片**。
     *
     * 以前是 App 直接 0x0602 写 REG_38/39，5 Hz 地怼 BK4819：芯片的 RSSI /
     * 功率回读全跟着乱，操作员看到的就是"信号表 -150 dB、功率乱跳"。
     * 固件写就走 BK4819_SetFrequency()，绕过的是芯片状态机，不是别的。 */
    if (ext_ctrl && ext_rx10 != 0u)
    {
        /* 每帧都要写回 VFO，不能只写芯片。
         *
         * 双守（gEeprom.DUAL_WATCH）的换台路径、以及所有走
         * RADIO_SetupRegisters() 的路径（改音量、进菜单、切交叉波段、
         * 松手回接收）都会拿 gRxVfo->pRX->Frequency 重新点一次芯片。
         * 那个值在接管期间一直是操作员进门之前的过境表频点，于是接收机
         * 会一声不响地跳回去，而屏幕上还写着手机推来的数字 —— 正是这一路
         * 一直在消灭的那类"显示与实际不一致"。只有等手机下一帧的频率和上
         * 一帧不同才会自己好，静止卫星上可以错一整场。
         *
         * 只写 gRxVfo：gTxVfo->pRX 是操作员另一个信道，交还时的
         * DPH_AudioRestore() 不还原它，写了就是悄悄改掉别人的信道。
         *
         * 发射中也照样写：这里只是数值，发射用的是 pTX。以前整段被
         * FUNCTION_TRANSMIT 挡掉，按着 PTT 的时候接收频率既不刷新、交还后
         * 也拿不到最新值，松手那一下会跳回按 PTT 之前的频点。 */
        /* 屏幕上的数必须等于芯片里的数：平滑之后芯片走的是一格一格的中间值，
         * 所以屏上印的也得是那个中间值，不能印手机推来的目标值 ——
         * 否则大跳变的那几百毫秒里，屏幕先说"已经到 145.80000"、实际还在
         * 半路上，这正是本项目要消灭的那类"显示和实际不一致"。
         * 发射中不平滑（不碰频合），那就照原值印。 */
        {
            const uint32_t shown = (gCurrentFunction != FUNCTION_TRANSMIT)
                                 ? DPH_ExtSmooth(ext_rx10) : ext_rx10;

            DPH_RxShow(shown);

            /* 发射中不碰频合：BK4819 正在出载波，重写频率会把上行推歪。 */
            /* FIX(平滑不收敛): 原来的闸门是"手机推的目标变了没有"
             * （ext_rx10 != ext_last_rx10），可芯片落的是平滑后的中间值 shown。
             * 于是一旦目标不动（过境两端按 10 Hz 量化，相邻几帧同值很常见），
             * 屏幕每帧继续往目标爬、芯片停在第一步，两者差最多 4 kHz 且不自愈。
             * 这正是本项目一直在消灭的那类"屏上全对、硬件全错"。
             *
             * 改成比对**真正写进芯片的那个数**：shown != last_freq 才落 PLL。
             * ext_last_rx10 跟着改记"已落盘的中间值"，与 tick 里斜率外推那段
             * 的用法一致（那边 ext_last_rx10 装的就是上一次写进芯片的值）。 */
            if (gCurrentFunction != FUNCTION_TRANSMIT && shown != last_freq)
            {
                ext_last_rx10 = shown;
                /* 同步 DPH_Tune 的缓存：这里是直接写芯片，绕过 last_freq。
                 * 不同步的话，交还时 DPH_Tune(cur.freq10) 可能正好等于旧缓存
                 * 而被直接 return，芯片停在手机最后一帧的频率上，屏幕却显示
                 * 表里的频点 —— 又一次"显示和实际不一致"。 */
                last_freq = shown;
                DPH_PickFrontEnd(shown);
                BK4819_SetFrequency(shown);
            }
        }
    }

    /* 手机说了算：发射频率也同步进 VFO，PTT 时固件写芯片用的就是它。
     * 必须带 ext_ctrl：App 是「连上就一直推帧」，不管有没有接管、交还之后
     * 也照推。不门控的话，每一帧都在改操作员自己信道的发射频率，而这件
     * 事屏幕上一点提示都没有 —— 按 PTT 发到 145.98 去了还以为信道坏了。 */
    if (ext_ctrl && ext_tx10 != 0u)
    {
        /* 两个 VFO 都要写。交叉波段关闭时 gCurrentVfo 就是 gRxVfo，
         * 而 RADIO_PrepareTX 读的是 gCurrentVfo->pTX->Frequency ——
         * 只写 gTxVfo 的话，出去的频率和屏幕上写的不是一个数。
         * FIX: 走 DPH_TxStore，隔离规则与接收侧一致。 */
        DPH_TxStore(ext_tx10);

        /* 发射中 PLL 也得跟着手机走。上行多普勒在整段 QSO 里一直在变，
         * 只在按下 PTT 那一瞬间写一次，聊两分钟就偏几十赫兹。
         * 每秒最多写一次、值没变不写——和第一套逻辑 DPH_TxApply 的节奏一致，
         * 免得 5 Hz 地怼 BK4819 把 RSSI 回读再搞乱。 */
        if (gCurrentFunction == FUNCTION_TRANSMIT)
        {
            uint32_t want = ext_tx10;
            uint32_t tk   = SCHEDULER_GetTick10ms();

            if (want != ext_last_txfreq && (uint32_t)(tk - ext_last_txtick) >= 100u)
            {
                ext_last_txfreq = want;
                ext_last_txtick = tk;
                last_freq = want;   /* 让交还时的 DPH_Tune 不被缓存骗过 */
                BK4819_SetFrequency(want);
            }
        }
    }

    ext_have       = true;
    now            = SCHEDULER_GetTick10ms();
    ext_ctrl_tick  = now;
    ext_frame_tick = now;

    /* 只有内容真的变了才要求重画。心跳帧（数值没动）不画：屏幕上的
     * 数字最多晚 200 ms（一帧的间隔），但重画次数降到数据率本身。 */
    if (!o_hv || o_rx != ext_rx10 || o_tx != ext_tx10 || o_di != ext_dist
        || o_dp != ext_dopp || o_rm != ext_remain || o_el != ext_el01
        || o_ra != ext_rate01 || o_pg != ext_progress || o_fl != ext_flags
        || memcmp(o_nm, ext_name, sizeof(o_nm)) != 0)
    {
        ext_dirty = true;
    }

#if DPH_EXT_PAGE
    if (ext_page_on && ext_ctrl
        && (phase == DPH_READY || phase == DPH_RUN || phase == DPH_DONE
            || phase == DPH_EMPTY || phase == DPH_PRE || phase == DPH_POST))
    {
        /* 接管可能发生在主界面上（那会儿 phase=OFF），操作员随后才按 F+0
         * 进页面；切页是在这一帧里发生的，所以音频也得在这里补开一次。 */
        DPH_AudioOpen();
        ext_done_until = 0u;
        ext_dirty      = true;
        /* 只清缓存，不能清本帧数值：见 DPH_ExtCacheReset 的注释（D7）。 */
        DPH_ExtCacheReset();
        phase          = DPH_EXT;
        gUpdateDisplay = true;
    }
#endif
}

/**
 * 外部控频开关。
 *
 * 打开后固件不再向芯片写频率（RX 每 100 ms、TX 每秒那两次都不做了），
 * 频率完全由 App 通过 0x0602 写 REG_38/39 决定；关掉时把频率交还给
 * 固件自己的 VFO 状态，避免停留在 App 留下的最后一个频点上。
 */
bool DOPPLER_SetExtControl(bool on)
{
    uint32_t elapsed;
    static bool was_on;
    bool     from_ext = false;
    /* "这一拍才是真的交还"。App 收尾时是先 setExtPage(false)、再
     * releaseControl()，两次都会走到这里；不做这个判定，第二次会把
     * 刚恢复好的操作员信道又调回过境表频点。 */
    const bool released = (!on && was_on);

    /* 交还时必须无条件还原：App 完全可以在电台还停在主界面（phase=OFF）
     * 的时候就接管、并且一路改频率。以前这里只认 phase == DPH_EXT，那种
     * 情况下 release 什么都不做：ext_ctrl 变假、屏幕回到主界面，芯片却还
     * 停在手机最后一帧的频点上 —— 又一次"显示与实际不一致"，而且只有
     * 下次进过境页才会被发现。 */
    if (released)
    {
        const bool was_ext_page = (phase == DPH_EXT);

        if (was_ext_page)
        {
        /* 交还时**不要**弹第一套逻辑的 73 页：那一页画的是过境表里的
         * DUR / MAX EL / SW，和刚才这次手机会话没有任何关系——上次实测
         * 屏幕上就跳出 "DUR 0:56  MAX EL:12  SW 16.5M"，纯属张冠李戴。
         * 直接回 READY，操作员看到的是"交还给固件了"，数字也不再骗人。 */
            ext_done_until = 0u;
            phase          = table_ok ? DPH_READY : DPH_EMPTY;
        }
        else if (phase == DPH_DONE)
        {
            /* 没开推送页就接管（ext_page_on == 0，App 的 pushPage 失败或
             * 老版本根本没发过 0x076E）时，相位可能一直停在 RUN/PRE/POST，
             * 也可能在接管期间正好跑完了这一趟，落在 DONE 上。
             * DONE 是个只有接管才认得的状态：它那 3 s 自动退页的窗口在
             * tick 里要求 ext_ctrl，交还之后窗口永远不会到，屏幕就一直
             * 冻在"完成"页、按什么都没反应。收回到表还在的 READY。 */
            ext_done_until = 0u;
            phase          = table_ok ? DPH_READY : DPH_EMPTY;
        }

        from_ext       = was_ext_page;
        DPH_AudioRestore();

        /* 会话结束，手机设过的亚音作废：下一颗星不一定用同一个音，留着就是
         * 让"手机还没说话"的那几十毫秒沿用上一颗星的亚音发射。 */
        ext_tone_set   = false;
        ext_tone10     = 0u;

        /* 交还之后如果操作员还停在过境页上（交还只回 READY，不退页面），
         * 必须把页面自己的那份 VFO 重新接回来 —— 否则屏幕写着"ISS 145.800
         * 亚音 67.0"，按 PTT 出去的却是操作员原信道的频率和亚音：DPH_TxStore
         * / DPH_RxStore 在 radio_saved == false 时写的是 gRxVfo 本体，等于
         * 一边显示卫星一边往人家自己的信道里写卫星频率。
         *
         * 这也是"接管完退出来、表里的亚音就没了"的根因：接管前页面用 dph_vfo
         * （亚音来自表），交还后指针一交回操作员信道，页面就彻底失去了亚音，
         * 直到重新进页面为止。这里重存一份基线和表里的亚音、上行，等于把
         * 页面恢复到"手机接管之前"的样子。 */
        if (table_ok
            && (phase == DPH_READY || phase == DPH_RUN
                || phase == DPH_PRE || phase == DPH_POST))
        {
            DPH_SaveRadio();                /* 基线是刚还原好的操作员信道 */
            DPH_SetTone(cur.ctcss10);
            if (cur.up10 != 0u)
                DPH_TxStore(cur.up10);
            last_freq = 0;                  /* 逼下一次 Tune 真写芯片 */

            /* 各相位该停在哪一点，仍由 DPH_TxOffsetNow 一份判定说了算：
             * 跟踪中按当前进度算偏移、预听/尾音用这一页的 hold_off、
             * 就绪页是 0。发射中不写 PLL（DPH_TuneSafe 会转成只改数字），
             * 等松手那一下再落到芯片上。 */
            DPH_TuneSafe(DPH_Rx10WithOff(DPH_TxOffsetNow(DPH_RunElapsed())));
        }

        gUpdateDisplay = true;
    }

    was_on        = on;
    ext_ctrl      = on;
    ext_ctrl_tick = SCHEDULER_GetTick10ms();
    ext_frame_tick = ext_ctrl_tick;

    if (on)
    {
        DPH_ExtSessionReset();

        /* Capture the operator's VFO *before* anything here can overwrite it:
         * the pushed uplink frequency is written into gTxVfo, and without this
         * the hand-back would restore the phone's value instead of the
         * channel the operator was actually on. */
        DPH_SaveRadio();

        /* Switch to the second-logic page right away, even before the first
         * data frame arrives, so pressing KEY_M or looking at the screen never
         * shows the old READY page while the phone already owns the PLL. */
#if DPH_EXT_PAGE
        if (ext_page_on
            && (phase == DPH_READY || phase == DPH_RUN || phase == DPH_DONE
                || phase == DPH_EMPTY || phase == DPH_PRE || phase == DPH_POST))
        {
            /* 第二套逻辑没有"开始过境"这一步，音频和静噪得在这里自己开：
             * 不开的话接管之后整机是聋的（静噪关着、喇叭没通、音频路径没切），
             * 看着就像"接管把电台弄哑了"。 */
            DPH_AudioOpen();
            ext_have       = false;
            ext_done_until = 0u;
            ext_dirty      = true;
            phase          = DPH_EXT;
            gUpdateDisplay = true;
        }
#endif

        /* The App owns the PLL from now on. Cancel the arming countdown so
         * nothing here starts a pass, opens the audio path, beeps or writes a
         * frequency behind its back; the two Tune() call sites are already
         * gated on ext_ctrl, so staying in READY is enough. */
        auto_armed   = false;
        auto_prepped = false;
        auto_alert   = 0;

        /* 实时接管的上行亚音。
         *
         * 手机推的帧里没有 CTCSS 字段，以前这里干脆把亚音还原成"进页面之前
         * 那一组"——那多半是 OFF，于是接管期间按 PTT 出去的是裸载波：像
         * SO-50 这种要 67.0 Hz 才能开门的星，对方永远听不到；退出之后表里
         * 那条的亚音也跟着一起消失了，因为备份值和表值被混成了一回事。
         *
         * 正确的来源只有两个，按优先级：手机刚发来的 0x0774（它知道自己在
         * 哪颗星上），否则就是过境表里当前这条自己的 ctcss10。两者都没有
         * 就是"这颗星不用亚音"，DPH_SetTone(0) 会把上一次的残留清干净。 */
        DPH_SetTone(ext_tone_set ? ext_tone10
                                 : (table_ok ? cur.ctcss10 : 0u));

        /* One short beep the moment control is taken. The screen sometimes is
         * not being watched (the operator is pointing an antenna), and "did
         * the phone actually grab it?" was the one question that could not be
         * answered on the radio side. Single beep = taken, double = released. */
        gBeepToPlay = BEEP_1KHZ_60MS_OPTIONAL;

        /* Keep the APP badge up for a moment even if the link dies instantly. */
        ext_shown_until = SCHEDULER_GetTick10ms() + 3000u;
    }
    else if (released && phase != DPH_OFF && !from_ext)
    {
        /* 从第二套逻辑交还时不在这里调频：DPH_AudioRestore() 已经把操作员
         * 自己的信道写回芯片了，再 DPH_Tune(cur.freq10) 等于把人踢到过境表
         * 里的下一个频点上，而他刚才只是按了一下 EXIT。 */
        DPH_PickFrontEnd(gRxVfo->pRX->Frequency);
        BK4819_SetFrequency(gRxVfo->pRX->Frequency);

        if (phase == DPH_RUN)
        {
            /* Hand back without a jump: retune to where the pass is *now*,
             * not to the un-corrected carrier. */
            elapsed = DPH_RunElapsed();
            DPH_Tune(DPH_Rx10WithOff(DPH_OffsetAt(elapsed * 10u)));
        }
        else if (phase == DPH_READY && cur.freq10 != 0u)
        {
            /* 只在 READY 页上才把电台带回表里的频点——那一页的屏幕上写着
             * 这个频率，做的事和看到的一致。
             *
             * DONE：刚结束的那趟已经过去了，再调过去只是把操作员从自己的
             * 信道上又踢开一次（屏幕上连频率都不显示，他看不到这一跳）。
             * EMPTY：cur 从没被 LoadEntry 填过，cur.freq10 是 0，这一调就是
             * BK4819_SetFrequency(0)——没有过境表时交还控制权，电台直接被
             * 调到一个 0 Hz 的频点上。 */
        }
    }

    return true;
}

void DOPPLER_ExtHeartbeat(void)
{
    /* Called from the 0x0602 handler. Writing any BK4819 register is what the
     * App does instead of a keep-alive, so a write is the keep-alive.
     * FIX(D8)：但"只写寄存器、不推帧"不能让接管永远挂在那儿。手机卡在
     * "心跳线程还在、推帧线程死了"时，5 s 帧静默兜底以前永远不响，电台
     * 就停在最后一帧的频率上，屏幕上还是过境页 —— 只有拔数据线才回得去。
     * 现在心跳只在"最近 5 s 内真收到过数据帧"时才算续命。 */
    if (ext_ctrl
        && (uint32_t)(SCHEDULER_GetTick10ms() - ext_frame_tick) <= 500u)
        ext_ctrl_tick = SCHEDULER_GetTick10ms();
}
