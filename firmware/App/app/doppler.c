/* Doppler auto-tune page (satellite pass tracking) for v7.0.0 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

#include "app/doppler.h"
#include "app/action.h"
#include "app/app.h"
#include "app/generic.h"
#include "audio.h"
#include "driver/bk4819.h"
#include "driver/bk4819-regs.h"
#include "driver/py25q16.h"
#include "driver/st7565.h"
#include "external/printf/printf.h"
#include "frequencies.h"
#include "functions.h"
#include "helper/battery.h"
#include "misc.h"
#include "radio.h"
#include "settings.h"
#include "ui/helper.h"
#include "ui/ui.h"

/* ---- Static state ------------------------------------------------------- */

static dph_phase_t  phase          = DPH_PHASE_OFF;
static bool         active         = false;
static bool         ext_ctrl       = false;
static bool         ext_page       = false;
static bool         radio_saved    = false;

static dph_header_t hdr;
static bool         hdr_valid      = false;
static dph_entry_t  cur_entry;
static uint8_t      cur_idx        = 0;

/* Timing & step */
static int32_t      elapsed_ms     = 0;
static int32_t      step_ms_acc    = 0;
static uint32_t     tune_idle_ms   = 0;
static uint32_t     last_freq      = 0;
static uint32_t     tune_count     = 0;
static uint32_t     uptime_10ms    = 0;
static uint32_t     clk_days       = 0;
static uint32_t     clk_sec        = 0;
static uint16_t     clk_sub_10ms   = 0;

/* TX / PTT / Side1 interlock */
static bool         ptt_down       = false;
static bool         so50_tx        = false;
/* Bug 4: edge latch for DOPPLER_KeySide1() — a held key must fire once */
static bool         side1_down     = false;
/* Bug 4b: same latch for DOPPLER_KeySide2() — the tone ring must step once per press */
static bool         side2_down     = false;
static uint16_t     ext_tone10     = 0;
static uint8_t      saved_power    = 0;
static uint32_t     saved_rx_freq  = 0;
static uint32_t     saved_tx_freq  = 0;
static uint8_t      saved_tx_code_type = 0;
static uint8_t      saved_tx_code  = 0;

/* Flash unlock credits (0x0776) */
static uint8_t      unlock_credits = 0;

/* Calibration (14-digit YYYYMMDDHHMMSS) */
static int32_t      cal_ppm        = 0;
static bool         cal_loaded     = false;
static bool         cal_mode       = false;
static uint8_t      cal_digits[14];
static uint8_t      cal_digit_cnt  = 0;

/* Menu, Auto-arm, Info, Post-timeout, Squelch */
static bool         menu_tap_pending = false;
static bool         auto_armed       = false;
static bool         clock_set        = false;
static uint16_t     cur_tone10       = 0;
static bool         info_mode        = false;
static uint32_t     post_idle_10ms   = 0;
static uint32_t     step_override_ms = 0;
static bool         sql_open         = false;

/* Ext heartbeat */
static uint32_t     ext_hb_10ms    = 0;

/* ---- Helpers ------------------------------------------------------------ */

static uint16_t crc16_ccitt(const uint8_t *data, uint32_t len)
{
    uint16_t crc = 0xFFFFu;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (uint8_t b = 0; b < 8; b++) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static uint32_t DPH_Tx10WithOff(int32_t off_hz);

static void dph_set_squelch(bool open)
{
    if (open == sql_open)
        return;
    sql_open = open;
    if (open) {
        gEnableSpeaker = true;
        AUDIO_AudioPathOn();
        BK4819_SetAF(BK4819_AF_FM);
    } else {
        gEnableSpeaker = false;
        AUDIO_AudioPathOff();
    }
}

static void dph_set_freq(uint32_t freq10)
{
    if (freq10 == 0 || freq10 == last_freq)
        return;
    BK4819_SetFrequency(freq10);
    last_freq = freq10;
    tune_idle_ms = 0u;
    tune_count++;
}

/* Bug 2: a phase-change retune must not touch the PLL while this page holds the
   carrier. gCurrentFunction alone is not enough: on the release path, inside the
   DTMF window and during side1 SO-50 the radio may not report FUNCTION_TRANSMIT
   yet, and a PLL write there drags the carrier off the up-link. Every release
   branch re-tunes by phase afterwards, so skipping here never leaves a wrong freq. */
static void dph_tune_safe(uint32_t freq10)
{
    if (ptt_down || so50_tx || gCurrentFunction == FUNCTION_TRANSMIT)
        return;
    dph_set_freq(freq10);
}

/* Periodic PLL retune: retune immediately when Doppler drifts >= 100 Hz
 * (10 x 10 Hz, ~1 Hz/s on UHF near TCA), or at least once per sample period
 * step_ms on slow/peak segments so PLL never lags behind the curve. */
static void dph_tune_periodic(uint32_t freq10)
{
    if (last_freq != 0u) {
        int32_t df = (int32_t)freq10 - (int32_t)last_freq;
        uint32_t max_idle = cur_entry.step_ms ? cur_entry.step_ms : DPH_STEP_MS_MIN;
        if (df > -10 && df < 10 && tune_idle_ms < max_idle)
            return;
    }
    dph_tune_safe(freq10);
}

static bool dph_tx_allowed(void)
{
    if (cur_entry.up10 == 0)
        return false;
    return (phase == DPH_PHASE_RUN ||
            phase == DPH_PHASE_EXT ||
            phase == DPH_PHASE_PRE ||
            phase == DPH_PHASE_POST);
}

static void dph_save_radio(void)
{
    if (radio_saved)
        return;
    if (gTxVfo) {
        saved_power        = gTxVfo->OUTPUT_POWER;
        saved_rx_freq      = gTxVfo->freq_config_RX.Frequency;
        saved_tx_freq      = gTxVfo->freq_config_TX.Frequency;
        saved_tx_code_type = gTxVfo->freq_config_TX.CodeType;
        saved_tx_code      = gTxVfo->freq_config_TX.Code;
        gTxVfo->OUTPUT_POWER = OUTPUT_POWER_HIGH;
    } else if (gRxVfo) {
        saved_power        = gRxVfo->OUTPUT_POWER;
    }
    if (gRxVfo)
        gRxVfo->OUTPUT_POWER = OUTPUT_POWER_HIGH;
    radio_saved = true;
}

static void dph_restore_radio(void)
{
    if (!radio_saved)
        return;
    if (gTxVfo) {
        gTxVfo->OUTPUT_POWER              = saved_power;
        gTxVfo->freq_config_RX.Frequency  = saved_rx_freq;
        gTxVfo->freq_config_TX.Frequency  = saved_tx_freq;
        gTxVfo->freq_config_TX.CodeType   = saved_tx_code_type;
        gTxVfo->freq_config_TX.Code       = saved_tx_code;
        RADIO_ConfigureSquelchAndOutputPower(gTxVfo);
    }
    if (gRxVfo) {
        gRxVfo->OUTPUT_POWER              = saved_power;
        if (gRxVfo != gTxVfo)
            RADIO_ConfigureSquelchAndOutputPower(gRxVfo);
    }
    BK4819_ExitSubAu();
    if (saved_rx_freq != 0u)
        dph_set_freq(saved_rx_freq);
    gFlagReconfigureVfos              = true;
    radio_saved                       = false;
    last_freq                         = 0;
}

static uint8_t dph_pt_size(void);

/* 表项自检：坏 1 bit 的表项不许把采样指针带出 64 KiB 表区。
 * PC 侧 validate_table() 在写入前做同一组判据；这里补的是"表在 flash 里自己坏掉"
 * 的那条路（写表中断、SPI 位翻转、别人覆盖半扇区）。表项不合格就整表按 BAD TABLE
 * 处理（与 App 的 TableParser.validate 同口径），不跳过坏项继续跑——否则操作员
 * 会拿到一条看不出错的错误轨迹。 */
static bool dph_entry_valid(const dph_entry_t *e)
{
    const uint32_t psz = (uint32_t)dph_pt_size();
    const uint32_t span = (uint32_t)e->pts * psz;
    if (e->pts == 0u || e->pts > DPH_PTS_MAX)
        return false;
    if (e->freq10 == 0u)
        return false;
    if (e->data_off < DPH_BASE_ADDR + DPH_SAMPLE_OFF || e->data_off >= DPH_REGION_END)
        return false;
    if (span > DPH_REGION_SIZE || e->data_off + span > DPH_REGION_END)
        return false;
    return true;
}

static bool dph_load_entry(uint8_t idx)
{
    memset(&cur_entry, 0, sizeof(cur_entry));
    if (!hdr_valid || idx >= hdr.count)
        return false;
    uint32_t addr = DPH_BASE_ADDR + DPH_HDR_SIZE + (uint32_t)idx * DPH_ENTRY_SIZE;
    PY25Q16_ReadBuffer(addr, &cur_entry, sizeof(cur_entry));
    if (!dph_entry_valid(&cur_entry)) {
        memset(&cur_entry, 0, sizeof(cur_entry));
        hdr_valid = false;
        phase = DPH_PHASE_EMPTY;
        return false;
    }
    if (cur_entry.step_ms < DPH_STEP_MS_MIN)
        cur_entry.step_ms = DPH_STEP_MS_MIN;
    if (cur_entry.dur_s > DPH_DUR_S_MAX)
        cur_entry.dur_s = DPH_DUR_S_MAX;
    cur_tone10 = cur_entry.ctcss10;
    return true;
}

static uint8_t dph_pt_size(void)
{
    return (hdr.version >= 6u) ? DPH_PT_SIZE_V6 : DPH_PT_SIZE_V5;
}

static int32_t dph_sample_off_hz(uint16_t idx)
{
    if (!hdr_valid || cur_entry.pts == 0)
        return 0;
    if (idx >= cur_entry.pts)
        idx = (uint16_t)(cur_entry.pts - 1u);
    uint8_t pt[8];
    uint8_t psz = dph_pt_size();
    PY25Q16_ReadBuffer(cur_entry.data_off + (uint32_t)idx * psz, pt, psz);
    return (int32_t)(int16_t)((uint16_t)pt[0] | ((uint16_t)pt[1] << 8));
}

static int32_t dph_sample_offset(uint16_t idx)
{
    return dph_sample_off_hz(idx) / 10;
}

static int32_t dph_decode_field(const uint8_t *pt, uint8_t field)
{
    switch (field) {
        case 0: return (int32_t)(int16_t)((uint16_t)pt[0] | ((uint16_t)pt[1] << 8));
        case 1: return (int32_t)pt[2];
        case 2: return (int32_t)((uint16_t)pt[3] | ((uint16_t)pt[4] << 8));
        case 3: return (int32_t)(int8_t)pt[5];
        default: return (int32_t)((uint16_t)pt[6] | ((uint16_t)pt[7] << 8));
    }
}

/* Unified linear interpolation for sample fields (0=off_hz, 1=el, 2=rng, 3=rate, 4=az). */
static int32_t dph_sample_field(int32_t el_ms, uint8_t field)
{
    if (!hdr_valid || cur_entry.pts == 0)
        return (field == 1u) ? (int32_t)cur_entry.max_el : 0;
    if (field == 4u && hdr.version < 6u)
        return 0;
    if (el_ms < 0) el_ms = 0;
    uint8_t psz = dph_pt_size();
    uint32_t step = cur_entry.step_ms ? cur_entry.step_ms : DPH_STEP_MS_MIN;
    uint32_t idx = (uint32_t)el_ms / step;
    uint32_t rem = (uint32_t)el_ms % step;
    uint8_t buf[16];
    if (idx >= (uint32_t)(cur_entry.pts - 1u)) {
        idx = (uint32_t)(cur_entry.pts - 1u);
        PY25Q16_ReadBuffer(cur_entry.data_off + idx * psz, buf, psz);
        return dph_decode_field(buf, field);
    }
    PY25Q16_ReadBuffer(cur_entry.data_off + idx * psz, buf, (uint16_t)(psz * 2u));
    int32_t a = dph_decode_field(buf, field);
    if (rem == 0u)
        return a;
    int32_t b = dph_decode_field(buf + psz, field);
    int32_t d = b - a;
    if (field == 4u) {
        if (d > 180) d -= 360;
        else if (d < -180) d += 360;
    }
    if (step > 16384u) {
        rem >>= 2;
        step >>= 2;
    }
    int32_t v = a + (d * (int32_t)rem) / (int32_t)step;
    if (field == 4u) {
        if (v < 0) v += 360;
        else if (v >= 360) v -= 360;
    }
    return v;
}

static uint8_t  dph_sample_el(int32_t el_ms)   { return (uint8_t)dph_sample_field(el_ms, 1u); }
static uint16_t dph_sample_rng(int32_t el_ms)  { return (uint16_t)dph_sample_field(el_ms, 2u); }
static int8_t   dph_sample_rate(int32_t el_ms) { return (int8_t)dph_sample_field(el_ms, 3u); }
static uint16_t dph_sample_az(int32_t el_ms)   { return (uint16_t)dph_sample_field(el_ms, 4u); }

static int32_t dph_cur_off_hz(void)
{
    if (!hdr_valid || cur_entry.pts == 0)
        return 0;
    if (phase == DPH_PHASE_PRE)
        return dph_sample_off_hz(0);
    if (phase != DPH_PHASE_RUN && phase != DPH_PHASE_POST)
        return 0;
    return dph_sample_field(elapsed_ms, 0u);
}

static uint32_t dph_rx_freq_at(int32_t el_ms)
{
    if (!hdr_valid || cur_entry.pts == 0)
        return cur_entry.freq10;
    int32_t off_hz = (el_ms <= 0) ? dph_sample_off_hz(0) : dph_sample_field(el_ms, 0u);
    return (uint32_t)((int32_t)cur_entry.freq10 + (off_hz / 10));
}

static uint32_t dph_ymd_to_days(uint32_t yr, uint32_t mo, uint32_t dy)
{
    static const uint16_t mdays[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    uint32_t y = (yr >= 2000u) ? (yr - 2000u) : 0u;
    uint32_t days = y * 365u + ((y + 3u) / 4u);
    if (mo >= 1u && mo <= 12u)
        days += mdays[mo - 1u];
    if (dy >= 1u)
        days += (dy - 1u);
    if (mo > 2u && (yr % 4u) == 0u)
        days++;
    return days;
}

static int32_t dph_aos_left_sec(void)
{
    if (!clock_set || !hdr_valid)
        return -1;
    int32_t day_diff = 0;
    if (hdr.date != 0u && clk_days > 0u) {
        uint32_t yr = 2000u + ((hdr.date >> 9) & 0x7Fu);
        uint32_t mo = (hdr.date >> 5) & 0x0Fu;
        uint32_t dy = hdr.date & 0x1Fu;
        if (mo >= 1u && mo <= 12u && dy >= 1u && dy <= 31u) {
            uint32_t pass_day = dph_ymd_to_days(yr, mo, dy) + (uint32_t)(cur_entry.flags & 0x0Fu);
            day_diff = (int32_t)pass_day - (int32_t)clk_days;
            if (day_diff > 20000) day_diff = 20000;
            if (day_diff < -20000) day_diff = -20000;
        }
    }
    int32_t aos_s = (int32_t)((uint32_t)cur_entry.aos_min * 2u);
    return day_diff * 86400 + (aos_s - (int32_t)clk_sec);
}

static void dph_save_cal(int32_t ppm)
{
    if (ppm > DPH_PPM_MAX) ppm = DPH_PPM_MAX;
    if (ppm < -DPH_PPM_MAX) ppm = -DPH_PPM_MAX;
    cal_ppm = ppm;
    dph_cal_t cal;
    memset(&cal, 0, sizeof(cal));
    memcpy(cal.magic, DPH_CAL_MAGIC, 4);
    cal.version = DPH_CAL_VERSION;
    cal.ppm = ppm;
    cal.crc = crc16_ccitt((const uint8_t *)&cal, offsetof(dph_cal_t, crc));
    PY25Q16_SectorErase(DPH_CAL_ADDR);
    PY25Q16_WriteBuffer(DPH_CAL_ADDR, (const uint8_t *)&cal, sizeof(cal), false);
    DPH_ApplyXtalFreqLow(gEeprom.BK4819_XTAL_FREQ_LOW);
}

/* ---- Flash Table API ---------------------------------------------------- */

bool DPH_TableRangeOk(uint32_t addr, uint32_t len)
{
    if (addr < DPH_BASE_ADDR || len == 0)
        return false;
    if (addr >= DPH_REGION_END)
        return false;
    return (len <= (DPH_REGION_END - addr));
}

void DPH_UnlockRegion(void)
{
    unlock_credits = DPH_UNLOCK_CREDITS;
}

uint8_t DPH_UnlockCredits(void)
{
    return unlock_credits;
}

uint8_t DPH_TableErase(uint32_t addr)
{
    if ((addr & 0xFFFu) != 0 || !DPH_TableRangeOk(addr, 4096u))
        return 1u;

    /* Check if sector is blank or DPT1, otherwise require unlock credit */
    uint8_t buf[16];
    PY25Q16_ReadBuffer(addr, buf, sizeof(buf));
    bool blank = true;
    for (uint8_t i = 0; i < sizeof(buf); i++) {
        if (buf[i] != 0xFFu) {
            blank = false;
            break;
        }
    }
    bool is_dpt1 = (memcmp(buf, DPH_MAGIC, 4) == 0);
    if (!blank && !is_dpt1 && addr == DPH_BASE_ADDR) {
        if (unlock_credits == 0)
            return 1u;
        unlock_credits--;
    }

    PY25Q16_SectorErase(addr);
    return 0u;
}

uint8_t DPH_TableWrite(uint32_t addr, const uint8_t *pBuffer, uint16_t len)
{
    if (!pBuffer || !DPH_TableRangeOk(addr, len))
        return 1u;

    PY25Q16_WriteBuffer(addr, pBuffer, len, false);

    /* Verify readback */
    uint8_t chk[64];
    uint16_t off = 0;
    while (off < len) {
        uint16_t chunk = (uint16_t)((len - off) > sizeof(chk) ? sizeof(chk) : (len - off));
        PY25Q16_ReadBuffer(addr + off, chk, chunk);
        if (memcmp(chk, pBuffer + off, chunk) != 0)
            return 3u;
        off = (uint16_t)(off + chunk);
    }
    return 0u;
}

uint8_t DPH_TableRead(uint32_t addr, uint8_t *pBuffer, uint16_t len)
{
    if (!pBuffer || !DPH_TableRangeOk(addr, len))
        return 1u;
    PY25Q16_ReadBuffer(addr, pBuffer, len);
    return 0u;
}

void DOPPLER_ReloadTable(void)
{
    PY25Q16_ReadBuffer(DPH_BASE_ADDR, &hdr, sizeof(hdr));
    hdr_valid = (memcmp(hdr.magic, DPH_MAGIC, 4) == 0 &&
                 hdr.version >= DPH_VERSION_MIN &&
                 hdr.version <= DPH_VERSION &&
                 hdr.hdr_size == DPH_HDR_SIZE &&
                 hdr.data_off == (DPH_BASE_ADDR + DPH_SAMPLE_OFF) &&
                 hdr.count > 0 &&
                 hdr.count <= DPH_PASS_MAX);

    if (!hdr_valid) {
        phase = DPH_PHASE_EMPTY;
        memset(&cur_entry, 0, sizeof(cur_entry));
        return;
    }

    if (cur_idx >= hdr.count)
        cur_idx = 0;
    dph_load_entry(cur_idx);
    if (hdr_valid && (phase == DPH_PHASE_EMPTY || phase == DPH_PHASE_OFF))
        phase = DPH_PHASE_READY;
}

/* ---- Calibration -------------------------------------------------------- */

void DOPPLER_LoadCal(void)
{
    dph_cal_t cal;
    PY25Q16_ReadBuffer(DPH_CAL_ADDR, &cal, sizeof(cal));
    if (memcmp(cal.magic, DPH_CAL_MAGIC, 4) == 0 &&
        cal.version == DPH_CAL_VERSION &&
        cal.ppm >= -DPH_PPM_MAX &&
        cal.ppm <= DPH_PPM_MAX &&
        cal.crc == crc16_ccitt((const uint8_t *)&cal, offsetof(dph_cal_t, crc))) {
        cal_ppm = cal.ppm;
    } else {
        cal_ppm = 0;
    }
    cal_loaded = true;
    DPH_ApplyXtalFreqLow(gEeprom.BK4819_XTAL_FREQ_LOW);
}

void DPH_ApplyXtalFreqLow(int32_t freq_low)
{
    if (!cal_loaded)
        DOPPLER_LoadCal();

    /* 1 ppm ~= 5.2005 steps, clamped to +-400 steps */
    int32_t steps = (cal_ppm * 5201 + (cal_ppm >= 0 ? 500 : -500)) / 1000;
    if (steps > 400) steps = 400;
    if (steps < -400) steps = -400;

    int32_t reg_val = 22656 + freq_low + steps;
    if (reg_val < 0) reg_val = 0;
    if (reg_val > 65535) reg_val = 65535;
    BK4819_WriteRegister(BK4819_REG_3B, (uint16_t)reg_val);
}

const char *DPH_FwTag(void)
{
    return DPH_FW_TAG;
}

int32_t DPH_PpmGet(void)
{
    return cal_ppm;
}

/* ---- Lifecycle & State Machine ------------------------------------------ */

void DOPPLER_Start(void)
{
    active = true;
    cur_idx = 0;
    cal_mode = false;
    info_mode = false;
    auto_armed = false;
    menu_tap_pending = false;
    post_idle_10ms = 0;
    step_override_ms = 1000u;
    sql_open = false;
    /* Bug 5: a carrier left over from the previous visit leaves ptt_down/so50_tx set,
       so side1 only rewrites the sub-tone and the radio stays keyed. Drop it before
       dph_save_radio() so the saved channel is the clean RX state. */
    if (ptt_down || so50_tx) {
        ptt_down = false;
        so50_tx  = false;
        GENERIC_Key_PTT(false);
    }
    /* Bug 4: the edge latch must not survive a page visit. A press rejected on READY
       (no carrier, both flags stay false) and never released here would otherwise
       swallow the next real press on the rebuilt page. Safe to clear unconditionally:
       any latch that still matters was accompanied by a carrier, released just above. */
    side1_down = false;
    side2_down = false;
    DOPPLER_LoadCal();
    dph_save_radio();
    if (gTxVfo)
        gTxVfo->OUTPUT_POWER = OUTPUT_POWER_HIGH;
    if (gRxVfo)
        gRxVfo->OUTPUT_POWER = OUTPUT_POWER_HIGH;
    DOPPLER_ReloadTable();
    if (hdr_valid) {
        phase = ext_ctrl ? DPH_PHASE_EXT : DPH_PHASE_READY;
        elapsed_ms = 0;
        /* Bug 2: entry can land while the radio still reports FUNCTION_TRANSMIT (the
           carrier dropped above, or a DTMF tail). Never move the carrier there; the
           zeroed last_freq forces the next retune to hit the PLL for real. */
        last_freq = 0;
        dph_tune_safe(cur_entry.freq10);
    } else {
        phase = DPH_PHASE_EMPTY;
    }
    gRequestDisplayScreen = DISPLAY_DOPPLER;
    gUpdateDisplay = true;
}

bool DOPPLER_IsActive(void)
{
    return active;
}

bool DOPPLER_ExtActive(void)
{
    return ext_ctrl;
}

uint8_t DPH_PhaseGet(void)
{
    return (uint8_t)phase;
}

/* ---- Keys & Unified TX Admission Gate ----------------------------------- */

static void dph_handle_tx(bool pressed, bool is_so50)
{
    if (pressed) {
        if (!dph_tx_allowed()) {
            AUDIO_PlayBeep(BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL);
            return;
        }
        uint16_t active_tone10 = cur_tone10;
        if (is_so50) {
            so50_tx = true;
            active_tone10 = (cur_tone10 > 0) ? cur_tone10 : 670u;
            if (gTxVfo) {
                gTxVfo->freq_config_TX.CodeType = CODE_TYPE_CONTINUOUS_TONE;
                uint8_t code = 0;
                for (uint8_t i = 0; i < 50u; i++) {
                    if (CTCSS_Options[i] == active_tone10) {
                        code = i;
                        break;
                    }
                }
                gTxVfo->freq_config_TX.Code = code;
            }
        } else {
            ptt_down = true;
            if (gTxVfo) {
                if (cur_tone10 > 0) {
                    gTxVfo->freq_config_TX.CodeType = CODE_TYPE_CONTINUOUS_TONE;
                    uint8_t code = 0;
                    for (uint8_t i = 0; i < 50u; i++) {
                        if (CTCSS_Options[i] == cur_tone10) {
                            code = i;
                            break;
                        }
                    }
                    gTxVfo->freq_config_TX.Code = code;
                } else {
                    gTxVfo->freq_config_TX.CodeType = CODE_TYPE_OFF;
                    gTxVfo->freq_config_TX.Code     = 0;
                }
            }
        }
        if (active_tone10 > 0)
            BK4819_SetCTCSSFrequency(active_tone10);
        else
            BK4819_ExitSubAu();
        uint32_t tx_f = DPH_Tx10WithOff(dph_cur_off_hz());
        if (tx_f == 0u) tx_f = cur_entry.up10;
        if (gTxVfo) {
            gTxVfo->freq_config_TX.Frequency = tx_f;
            RADIO_ConfigureSquelchAndOutputPower(gTxVfo);
        }
        dph_set_freq(tx_f);
        GENERIC_Key_PTT(true);
    } else {
        uint32_t rx_f = (phase == DPH_PHASE_PRE || phase == DPH_PHASE_RUN || phase == DPH_PHASE_POST)
                        ? dph_rx_freq_at(phase == DPH_PHASE_PRE ? 0 : elapsed_ms)
                        : cur_entry.freq10;
        if (is_so50) {
            so50_tx = false;
            if (!ptt_down) {
                GENERIC_Key_PTT(false);
                gMonitor = false;
                gRxTimerCountdown_500ms = 0;
                last_freq = 0;
                dph_set_freq(rx_f);
                if (sql_open) {
                    gEnableSpeaker = true;
                    AUDIO_AudioPathOn();
                    BK4819_SetAF(BK4819_AF_FM);
                }
            }
        } else {
            ptt_down = false;
            if (!so50_tx) {
                GENERIC_Key_PTT(false);
                gMonitor = false;
                gRxTimerCountdown_500ms = 0;
                last_freq = 0;
                dph_set_freq(rx_f);
                if (sql_open) {
                    gEnableSpeaker = true;
                    AUDIO_AudioPathOn();
                    BK4819_SetAF(BK4819_AF_FM);
                }
            }
        }
        gUpdateDisplay = true;
    }
}

void DOPPLER_KeySide1(bool bKeyPressed)
{
    /* Bug 4: app.c swallows the first auto-repeat only; a key held past that window
       still delivers bKeyPressed over and over, and a press that was never released
       on this page replays as a fresh one. Act on the edge, ignore repeats. */
    if (bKeyPressed == side1_down)
        return;
    side1_down = bKeyPressed;
    dph_handle_tx(bKeyPressed, true);
}

void DOPPLER_KeySide2(bool bKeyPressed)
{
    /* Bug 4b: the key stack replays bKeyPressed (auto-repeat past the first window, plus
       a press that was never released on this page). The ring steps on every delivery, so
       it would walk a full lap by itself. Act on the edge only. */
    if (bKeyPressed == side2_down)
        return;
    side2_down = bKeyPressed;
    if (!bKeyPressed || !hdr_valid)
        return;
    static const uint16_t ring[] = { 670u, 744u, 1413u, 0u };
    uint8_t n = 4u;
    uint16_t base = cur_entry.ctcss10;
    bool in_ring = (base == 670u || base == 744u || base == 1413u || base == 0u);
    int idx = -1;
    for (uint8_t i = 0; i < n; i++) {
        if (cur_tone10 == ring[i]) {
            idx = (int)i;
            break;
        }
    }
    if (idx < 0) {
        cur_tone10 = ring[0];
    } else if (idx + 1 < (int)n) {
        cur_tone10 = ring[idx + 1];
    } else {
        cur_tone10 = in_ring ? ring[0] : base;
    }
    gUpdateDisplay = true;
}

bool DOPPLER_Side1Held(void)
{
    return so50_tx;
}

void DOPPLER_ProcessKeys(KEY_Code_t Key, bool bKeyPressed, bool bKeyHeld)
{
    if (Key == KEY_PTT) {
        dph_handle_tx(bKeyPressed, false);
        return;
    }

    if (Key == KEY_MENU && !bKeyPressed && !bKeyHeld) {
        if (menu_tap_pending) {
            menu_tap_pending = false;
            if (hdr_valid && !cal_mode && !info_mode) {
                if (phase == DPH_PHASE_READY) {
                    phase = DPH_PHASE_RUN;
                    elapsed_ms = 0;
                    auto_armed = false;
                    post_idle_10ms = 0;
                    dph_set_squelch(true);
                    dph_tune_safe(dph_rx_freq_at(0));
                } else if (phase == DPH_PHASE_RUN || phase == DPH_PHASE_PRE || phase == DPH_PHASE_POST) {
                    phase = DPH_PHASE_READY;
                    auto_armed = false;
                    post_idle_10ms = 0;
                    dph_set_squelch(false);
                    dph_tune_safe(cur_entry.freq10);
                }
                gUpdateDisplay = true;
            }
        }
        return;
    }

    if (!bKeyPressed)
        return;

    if (info_mode) {
        if (Key == KEY_EXIT || Key == KEY_0) {
            info_mode = false;
            gUpdateDisplay = true;
        }
        return;
    }

    if (cal_mode) {
        if (Key == KEY_EXIT) {
            cal_mode = false;
            cal_digit_cnt = 0;
            gUpdateDisplay = true;
            return;
        }
        if (Key == KEY_MENU && !bKeyHeld && cal_digit_cnt == 14) {
            uint32_t yr = (uint32_t)cal_digits[0] * 1000u + (uint32_t)cal_digits[1] * 100u + (uint32_t)cal_digits[2] * 10u + cal_digits[3];
            uint32_t mo = (uint32_t)cal_digits[4] * 10u + cal_digits[5];
            uint32_t dy = (uint32_t)cal_digits[6] * 10u + cal_digits[7];
            uint32_t hh = (uint32_t)cal_digits[8] * 10u + cal_digits[9];
            uint32_t mm = (uint32_t)cal_digits[10] * 10u + cal_digits[11];
            uint32_t ss = (uint32_t)cal_digits[12] * 10u + cal_digits[13];
            if (yr >= 2020u && mo >= 1u && mo <= 12u && dy >= 1u && dy <= 31u && hh < 24u && mm < 60u && ss < 60u) {
                DOPPLER_SetClock(dph_ymd_to_days(yr, mo, dy), hh * 3600u + mm * 60u + ss);
            }
            cal_mode = false;
            cal_digit_cnt = 0;
            gUpdateDisplay = true;
            return;
        }
        if (Key >= KEY_0 && Key <= KEY_9 && cal_digit_cnt < 14) {
            cal_digits[cal_digit_cnt++] = (uint8_t)(Key - KEY_0);
            gUpdateDisplay = true;
            return;
        }
        if (Key == KEY_STAR && cal_digit_cnt > 0) {
            cal_digit_cnt--;
            gUpdateDisplay = true;
            return;
        }
        return;
    }

    if (Key == KEY_EXIT) {
        if (phase == DPH_PHASE_RUN) {
            phase = DPH_PHASE_DONE;
            auto_armed = false;
            post_idle_10ms = 0;
            dph_set_squelch(false);
            gUpdateDisplay = true;
            return;
        }
        if (phase == DPH_PHASE_PRE || phase == DPH_PHASE_POST || phase == DPH_PHASE_DONE) {
            phase = DPH_PHASE_READY;
            auto_armed = false;
            post_idle_10ms = 0;
            dph_set_squelch(false);
            dph_tune_safe(cur_entry.freq10);
            gUpdateDisplay = true;
            return;
        }
        if (ptt_down || so50_tx) {
            ptt_down = false;
            so50_tx  = false;
            GENERIC_Key_PTT(false);
        }
        side1_down = false; /* Bug 4: side1 release will never reach this page again */
        side2_down = false; /* Bug 4b: same for the ring key */
        dph_set_squelch(false);
        ext_ctrl = false;
        ext_page = false;
        ext_hb_10ms = 0;
        dph_restore_radio();
        active = false;
        phase  = DPH_PHASE_OFF;
        gRequestDisplayScreen = DISPLAY_MAIN;
        return;
    }

    if (Key == KEY_0 && !bKeyHeld) {
        info_mode = true;
        gUpdateDisplay = true;
        return;
    }

    if (Key == KEY_1 && !bKeyHeld) {
        if (step_override_ms == 1000u) step_override_ms = 2000u;
        else if (step_override_ms == 2000u) step_override_ms = 5000u;
        else if (step_override_ms == 5000u) step_override_ms = 10000u;
        else step_override_ms = 1000u;
        gUpdateDisplay = true;
        return;
    }

    if (Key == KEY_3 && !bKeyHeld) {
        if (gRxVfo) {
            gRxVfo->CHANNEL_BANDWIDTH = (gRxVfo->CHANNEL_BANDWIDTH == BANDWIDTH_WIDE)
                                        ? BANDWIDTH_NARROW : BANDWIDTH_WIDE;
            if (gTxVfo && gTxVfo != gRxVfo)
                gTxVfo->CHANNEL_BANDWIDTH = gRxVfo->CHANNEL_BANDWIDTH;
            BK4819_SetFilterBandwidth(gRxVfo->CHANNEL_BANDWIDTH, false);
            gUpdateDisplay = true;
        }
        return;
    }

    if (Key == KEY_6 && !bKeyHeld) {
        if (gTxVfo) {
            uint8_t pwr = gTxVfo->OUTPUT_POWER;
            if (pwr == OUTPUT_POWER_HIGH) pwr = OUTPUT_POWER_MID;
            else if (pwr == OUTPUT_POWER_MID) pwr = OUTPUT_POWER_LOW1;
            else pwr = OUTPUT_POWER_HIGH;
            gTxVfo->OUTPUT_POWER = pwr;
            if (gRxVfo) gRxVfo->OUTPUT_POWER = pwr;
            RADIO_ConfigureSquelchAndOutputPower(gTxVfo);
            gUpdateDisplay = true;
        }
        return;
    }

    if (Key == KEY_STAR && !bKeyHeld && phase == DPH_PHASE_RUN) {
        if (step_override_ms == 1000u) step_override_ms = 2000u;
        else if (step_override_ms == 2000u) step_override_ms = 5000u;
        else if (step_override_ms == 5000u) step_override_ms = 10000u;
        else step_override_ms = 1000u;
        gUpdateDisplay = true;
        return;
    }

    if (Key == KEY_9 && phase == DPH_PHASE_READY) {
        cal_mode = true;
        cal_digit_cnt = 0;
        gUpdateDisplay = true;
        return;
    }

    if (Key == KEY_MENU && hdr_valid) {
        if (bKeyHeld) {
            menu_tap_pending = false;
            if (phase == DPH_PHASE_READY || phase == DPH_PHASE_EXT) {
                if (!clock_set || ext_ctrl) {
                    gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;
                } else {
                    auto_armed = true;
                }
                if (!ext_ctrl) {
                    phase = DPH_PHASE_PRE;
                    dph_set_squelch(true);
                    dph_tune_safe(dph_rx_freq_at(0));
                }
            }
        } else {
            menu_tap_pending = true;
        }
        gUpdateDisplay = true;
        return;
    }

    if (Key == KEY_UP || Key == KEY_DOWN) {
        if (phase == DPH_PHASE_READY && hdr_valid) {
            if (Key == KEY_UP) {
                cur_idx = (cur_idx == 0) ? (uint8_t)(hdr.count - 1) : (uint8_t)(cur_idx - 1);
            } else {
                cur_idx = (uint8_t)((cur_idx + 1) % hdr.count);
            }
            if (dph_load_entry(cur_idx))
                dph_tune_safe(cur_entry.freq10);
            gUpdateDisplay = true;
        } else if (phase == DPH_PHASE_RUN && hdr_valid) {
            /* KEY_DOWN moves forward (+1), KEY_UP moves backward (-1), signed clamp [0, total-1] */
            int32_t dir = (Key == KEY_UP) ? -1 : 1;
            int32_t step_ms = step_override_ms ? (int32_t)step_override_ms : 1000;
            int32_t total_ms = (int32_t)cur_entry.dur_s * 1000;
            int32_t next_ms = elapsed_ms + dir * step_ms;
            if (next_ms < 0) next_ms = 0;
            if (total_ms > 0 && next_ms > total_ms - 1) next_ms = total_ms - 1;
            elapsed_ms = next_ms;
            step_ms_acc = 0;
            dph_tune_safe(dph_rx_freq_at(elapsed_ms));
            gUpdateDisplay = true;
        } else if (phase == DPH_PHASE_POST && Key == KEY_UP && hdr_valid) {
            int32_t step_ms = step_override_ms ? (int32_t)step_override_ms : 1000;
            elapsed_ms = (elapsed_ms > step_ms) ? (elapsed_ms - step_ms) : 0;
            step_ms_acc = 0;
            post_idle_10ms = 0;
            phase = DPH_PHASE_RUN;
            dph_set_squelch(true);
            dph_tune_safe(dph_rx_freq_at(elapsed_ms));
            gUpdateDisplay = true;
        }
    }
}

void DOPPLER_Tick10ms(void)
{
    dph_set_squelch(phase == DPH_PHASE_PRE || phase == DPH_PHASE_RUN || phase == DPH_PHASE_POST);
    uptime_10ms++;
    if (++clk_sub_10ms >= 100u) {
        clk_sub_10ms = 0;
        clk_sec++;
        if (clk_sec >= 86400u) {
            clk_sec = 0;
            clk_days++;
        }
    }

    if (ext_ctrl && ext_hb_10ms > 0) {
        ext_hb_10ms--;
        if (ext_hb_10ms == 0) {
            DOPPLER_SetExtControl(false);
        }
    }

    if (!active || !hdr_valid)
        return;

    if ((uptime_10ms % 20u) == 0u && !cal_mode && !info_mode)
        gUpdateDisplay = true;

    if ((phase == DPH_PHASE_PRE && auto_armed) || phase == DPH_PHASE_READY) {
        if (clock_set && !ext_ctrl) {
            int32_t left = dph_aos_left_sec();
            if (left <= 0 && left >= -(int32_t)cur_entry.dur_s) {
                /* Bug 3: an open sub page (clock entry / calibrate / info) used to hold
                   the whole countdown suspended, so the pass never started. The countdown
                   now keeps running and the sub page is closed when the pass really starts. */
                cal_mode = false;
                cal_digit_cnt = 0;
                info_mode = false;
                auto_armed = false;
                phase = DPH_PHASE_RUN;
                elapsed_ms = (-left) * 1000;
                post_idle_10ms = 0;
                last_freq = 0;
                dph_set_squelch(true);
                dph_tune_safe(dph_rx_freq_at(elapsed_ms));
                gUpdateDisplay = true;
            } else if (left < -(int32_t)cur_entry.dur_s) {
                /* Bug 3: the AOS window is already gone (clock jumped, page was armed for
                   an earlier pass). Drop the arm instead of staying armed forever. */
                auto_armed = false;
            }
        }
    }

    if (phase == DPH_PHASE_RUN) {
        elapsed_ms += 10;
        step_ms_acc += 10;
        tune_idle_ms += 10u;
        int32_t total_ms = (int32_t)cur_entry.dur_s * 1000;
        if (total_ms > 0 && elapsed_ms >= total_ms) {
            elapsed_ms = total_ms - 1;
            phase = DPH_PHASE_POST;
            post_idle_10ms = 0;
            dph_tune_safe(dph_rx_freq_at(elapsed_ms));
            gUpdateDisplay = true;
        } else if (step_ms_acc >= 200) {
            step_ms_acc = 0;
            dph_tune_periodic(dph_rx_freq_at(elapsed_ms));
            gUpdateDisplay = true;
        }
    } else if (phase == DPH_PHASE_POST) {
        post_idle_10ms++;
        if (post_idle_10ms >= 30000u) { /* 5 minutes */
            post_idle_10ms = 0;
            phase = DPH_PHASE_READY;
            auto_armed = false;
            dph_set_squelch(false);
            dph_tune_safe(cur_entry.freq10);
            gUpdateDisplay = true;
        }
    }
}

/* ---- External Control & UART Protocol (proto 7) ------------------------- */

bool DOPPLER_SetExtControl(bool on)
{
    ext_ctrl = on;
    if (on) {
        dph_save_radio();
        ext_hb_10ms = 3000u; /* 30 s watchdog */
        if (active)
            phase = DPH_PHASE_EXT;
    } else {
        ext_hb_10ms = 0;
        if (active)
            phase = hdr_valid ? DPH_PHASE_READY : DPH_PHASE_EMPTY;
        else
            dph_restore_radio();
        if (active && hdr_valid) {
            /* Bug 1: the phone pushed rx10/tx10 straight into cur_entry while it had
               control, so a bare phase flip leaves READY parked on the last AOS sample.
               Reload the flashed entry (operator's cur_idx untouched), drop the
               timeline and re-tune the nominal downlink. */
            if (dph_load_entry(cur_idx)) {
                elapsed_ms = 0;
                step_ms_acc = 0;
                post_idle_10ms = 0;
                last_freq = 0;
                dph_tune_safe(cur_entry.freq10);
            }
            gUpdateDisplay = true;
        }
    }
    return true;
}

uint8_t DOPPLER_ExtState(void)
{
    uint8_t st = 0;
    if (ext_ctrl) st |= 0x01u;
    if (phase == DPH_PHASE_RUN) st |= 0x02u;
    if (hdr_valid) st |= 0x04u;
    if (auto_armed) st |= 0x08u;
    return st;
}

uint8_t DOPPLER_Proto(void)
{
    return 7u;
}

bool DOPPLER_ExtPageSet(bool on)
{
    ext_page = on;
    if (on && !active) {
        DOPPLER_Start();
    } else if (!on && active && phase == DPH_PHASE_EXT) {
        phase = hdr_valid ? DPH_PHASE_READY : DPH_PHASE_EMPTY;
        gUpdateDisplay = true;
    }
    return true;
}

void DOPPLER_ExtPush(const uint8_t *p, uint8_t len)
{
    if (p && len >= 8u) {
        uint32_t rx10 = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        uint32_t tx10 = (uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
        if (rx10 >= 1800000u && rx10 <= 130000000u) {
            cur_entry.freq10 = rx10;
            /* Bug 2: the phone can push while the radio is keyed by something this page
               does not track (DTMF tail, FUNCTION_TRANSMIT from another path). dph_tune_safe
               already covers ptt_down / so50_tx, so it is the single guard here. */
            dph_tune_safe(rx10);
        }
        if (tx10 >= 1800000u && tx10 <= 130000000u)
            cur_entry.up10 = tx10;
        gUpdateDisplay = true;
    }
    ext_hb_10ms = 3000u;
}

uint8_t DOPPLER_ExtSetTone(uint16_t tone10)
{
    ext_tone10 = tone10;
    cur_tone10 = tone10;
    uint8_t st = DOPPLER_TONE_ST_ACCEPT;
    if (radio_saved) {
        if (tone10 > 0)
            BK4819_SetCTCSSFrequency(tone10);
        else
            BK4819_ExitSubAu();
        st |= DOPPLER_TONE_ST_APPLIED;
    } else {
        st |= DOPPLER_TONE_ST_PENDING;
    }
    gUpdateDisplay = true;
    return st;
}

uint16_t DOPPLER_ExtToneGet(void)
{
    return cur_tone10;
}

void DOPPLER_ExtHeartbeat(void)
{
    if (ext_ctrl)
        ext_hb_10ms = 3000u;
}

bool DOPPLER_SetClock(uint32_t days, uint32_t local_sec)
{
    clk_days     = days;
    clk_sec      = local_sec % 86400u;
    clk_sub_10ms = 0;
    clock_set    = true;
    return true;
}

/* ---- UI Rendering (table-driven via doppler_layout.h) ----------------- */

#include "app/doppler_layout.h"

static uint32_t DPH_Tx10WithOff(int32_t off_hz)
{
    if (cur_entry.up10 == 0u) return 0u;
    int32_t d10 = (off_hz >= 0) ? (off_hz + 5) / 10 : (off_hz - 5) / 10;
    return (uint32_t)((int32_t)cur_entry.up10 - d10);
}

static uint8_t DPH_ProgressPct(void)
{
    if (!hdr_valid || cur_entry.dur_s == 0)
        return 0;
    int32_t total_ms = (int32_t)cur_entry.dur_s * 1000;
    if (elapsed_ms <= 0)
        return 0;
    if (elapsed_ms >= total_ms)
        return 100;
    return (uint8_t)((elapsed_ms * 100) / total_ms);
}

static void DPH_Progress(uint8_t x0, int16_t y)
{
    if (x0 > (uint8_t)(LCD_WIDTH - 89u))
        x0 = (uint8_t)(LCD_WIDTH - 89u);
    if (y < 0)
        y = 0;
    if (y > (int16_t)(FRAME_LINES * 8u - 7u))
        y = (int16_t)(FRAME_LINES * 8u - 7u);
    if (phase == DPH_PHASE_RUN || phase == DPH_PHASE_POST) {
        uint8_t pct = DPH_ProgressPct();
        uint8_t fill = (uint8_t)((pct * 85u) / 100u);
        int16_t x1 = (int16_t)(x0 + 88u);
        int16_t y1 = (int16_t)(y + 6);
        UI_DrawRectangleBuffer(gFrameBuffer, x0, y, x1, y1, true);
        PutPixel(x0, (uint8_t)y, false);
        PutPixel((uint8_t)x1, (uint8_t)y, false);
        PutPixel(x0, (uint8_t)y1, false);
        PutPixel((uint8_t)x1, (uint8_t)y1, false);
        for (uint8_t dx = 0; dx < fill; dx++) {
            UI_DrawLineBuffer(gFrameBuffer, (int16_t)(x0 + 2u + dx), y + 2, (int16_t)(x0 + 2u + dx), y + 4, true);
        }
    }
}

static void DPH_Expand(const char *fmt, char *out, size_t sz)
{
    size_t oi = 0;
    char tmp[24];
    for (size_t i = 0; fmt[i] != '\0' && oi + 1 < sz; i++) {
        if (fmt[i] != '$' || fmt[i + 1] == '\0') {
            out[oi++] = fmt[i];
            continue;
        }
        char code = fmt[++i];
        tmp[0] = '\0';
        switch (code) {
            case 'S': sprintf(tmp, "%.16s", cur_entry.name); break;
            case 'N': sprintf(tmp, "%u", (unsigned)(cur_idx + 1u)); break;
            case 'T': sprintf(tmp, "%u", (unsigned)hdr.count); break;
            case 'F': {
                uint32_t f = (phase == DPH_PHASE_RUN || phase == DPH_PHASE_PRE || phase == DPH_PHASE_POST)
                             ? dph_rx_freq_at(phase == DPH_PHASE_PRE ? 0 : elapsed_ms)
                             : cur_entry.freq10;
                sprintf(tmp, "%u.%05u", (unsigned)(f / 100000u), (unsigned)(f % 100000u));
                break;
            }
            case 'Y': {
                int32_t off = (phase == DPH_PHASE_RUN || phase == DPH_PHASE_PRE || phase == DPH_PHASE_POST)
                              ? dph_cur_off_hz() : 0;
                uint32_t tx10 = DPH_Tx10WithOff(off);
                if (tx10 == 0u) sprintf(tmp, "RX-ONLY");
                else sprintf(tmp, "%u.%05u", (unsigned)(tx10 / 100000u), (unsigned)(tx10 % 100000u));
                break;
            }
            case 'Z':
                if (cur_tone10 > 0)
                    sprintf(tmp, "T%u.%u", (unsigned)(cur_tone10 / 10u), (unsigned)(cur_tone10 % 10u));
                else
                    sprintf(tmp, "T--");
                break;
            case 'E': {
                uint8_t el = (phase == DPH_PHASE_RUN || phase == DPH_PHASE_POST)
                             ? dph_sample_el(elapsed_ms)
                             : cur_entry.max_el;
                sprintf(tmp, "%u", (unsigned)el);
                break;
            }
            case 'M': sprintf(tmp, "%u", (unsigned)cur_entry.max_el); break;
            case 'U': sprintf(tmp, "%us", (unsigned)cur_entry.dur_s); break;
            case 'L': {
                int32_t rem = (int32_t)cur_entry.dur_s - (elapsed_ms / 1000);
                if (rem < 0) rem = 0;
                sprintf(tmp, "%d", (int)rem);
                break;
            }
            case 'P': sprintf(tmp, "%u", (unsigned)DPH_ProgressPct()); break;
            case 'Q': {
                uint8_t pwr = gTxVfo ? gTxVfo->OUTPUT_POWER : OUTPUT_POWER_HIGH;
                sprintf(tmp, "%s", pwr == OUTPUT_POWER_LOW1 ? "LOW" : (pwr == OUTPUT_POWER_MID ? "MID" : "HIGH"));
                break;
            }
            case '*': {
                uint32_t s = step_override_ms ? (step_override_ms / 1000u) : (cur_entry.step_ms / 1000u);
                sprintf(tmp, "%u", (unsigned)s);
                break;
            }
            case 'x': sprintf(tmp, "%s", ptt_down || so50_tx ? "TX" : "RX"); break;
            case 'C': {
                if (clock_set) {
                    sprintf(tmp, "%02u:%02u",
                            (unsigned)((clk_sec / 3600u) % 24u),
                            (unsigned)((clk_sec / 60u) % 60u));
                } else {
                    sprintf(tmp, "--:--");
                }
                break;
            }
            case '!': sprintf(tmp, "%s", auto_armed ? "ARMED" : "M:RUN"); break;
            case '>': sprintf(tmp, "%s%d", cal_ppm >= 0 ? "+" : "", (int)cal_ppm); break;
            case '#': sprintf(tmp, "%s", DPH_FW_TAG); break;
            case '%': sprintf(tmp, "%s", __DATE__); break;
            case '&': sprintf(tmp, "%s", __TIME__); break;
            case '+': sprintf(tmp, "%us", (unsigned)(uptime_10ms / 100u)); break;
            case '-': sprintf(tmp, "%s", (gRxVfo && gRxVfo->CHANNEL_BANDWIDTH == BANDWIDTH_WIDE) ? "25K" : "12.5K"); break;
            case 'r': sprintf(tmp, "%s", (ptt_down || so50_tx) ? " " : ">"); break;
            case 't': sprintf(tmp, "%s", (ptt_down || so50_tx) ? ">" : " "); break;
            case '<': sprintf(tmp, "%u", (unsigned)tune_count); break;
            case '=': {
                uint16_t mv = gBatteryVoltageAverage;
                sprintf(tmp, "%u.%uV", (unsigned)(mv / 100u), (unsigned)((mv / 10u) % 10u));
                break;
            }
            case '?': sprintf(tmp, "%u", (unsigned)phase); break;
            case '@': sprintf(tmp, "NO TABLE"); break;
            case '^': sprintf(tmp, "%u", (unsigned)hdr.count); break;
            case 'A': {
                if (phase == DPH_PHASE_RUN || phase == DPH_PHASE_POST) {
                    uint16_t az = dph_sample_az(elapsed_ms);
                    sprintf(tmp, "%u", (unsigned)az);
                } else {
                    uint32_t aos_s = (uint32_t)cur_entry.aos_min * 2u;
                    sprintf(tmp, "%02u:%02u", (unsigned)((aos_s / 3600u) % 24u), (unsigned)((aos_s / 60u) % 60u));
                }
                break;
            }
            case 'B': {
                uint16_t yr = (uint16_t)(2000u + ((hdr.date >> 9) & 0x7Fu));
                uint16_t mo = (uint16_t)((hdr.date >> 5) & 0x0Fu);
                uint16_t dy = (uint16_t)(hdr.date & 0x1Fu);
                uint8_t add = (uint8_t)(cur_entry.flags & 0x0Fu);
                if (mo >= 1u && mo <= 12u && dy >= 1u && dy <= 31u) {
                    static const uint8_t dpm[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
                    while (add > 0u) {
                        uint8_t md = dpm[mo - 1u];
                        if (mo == 2u && (yr % 4u) == 0u) md = 29u;
                        dy++;
                        if (dy > md) {
                            dy = 1u;
                            mo++;
                            if (mo > 12u) { mo = 1u; yr++; }
                        }
                        add--;
                    }
                }
                sprintf(tmp, "%02u/%02u", (unsigned)mo, (unsigned)dy);
                break;
            }
            case 'D': {
                int16_t dbm = RADIO_ClampDbm(BK4819_GetRSSI_dBm() + (gRxVfo ? dBmCorrTable[gRxVfo->Band] : 0));
                sprintf(tmp, "%d", (int)dbm);
                break;
            }
            case 'G': sprintf(tmp, "%u", (unsigned)dph_sample_rng(elapsed_ms)); break;
            case 'H': {
                int8_t rt = dph_sample_rate(elapsed_ms);
                int16_t abs_rt = (rt < 0) ? (int16_t)(-rt) : (int16_t)rt;
                sprintf(tmp, "%s%d.%d", (rt < 0) ? "-" : "+", (int)(abs_rt / 10), (int)(abs_rt % 10));
                break;
            }
            case 'I': sprintf(tmp, "------"); break;
            case 'J': sprintf(tmp, "DPH"); break;
            case 'K':
                if (clk_sec > 0u)
                    sprintf(tmp, "%02u:%02u:%02u", (unsigned)((clk_sec / 3600u) % 24u), (unsigned)((clk_sec / 60u) % 60u), (unsigned)(clk_sec % 60u));
                else
                    sprintf(tmp, "--:--:--");
                break;
            case 'O': {
                int32_t off = dph_cur_off_hz();
                sprintf(tmp, "%s%d", off >= 0 ? "+" : "", (int)off);
                break;
            }
            case 'R': {
                int32_t left = dph_aos_left_sec();
                if (!clock_set) {
                    sprintf(tmp, "--:--");
                } else if (left <= 0) {
                    sprintf(tmp, "0s");
                } else if (left < 60) {
                    sprintf(tmp, "%ds", (int)left);
                } else if (left < 3600) {
                    sprintf(tmp, "%02d:%02d", (int)(left / 60), (int)(left % 60));
                } else {
                    int32_t h = left / 3600;
                    int32_t m = (left % 3600) / 60;
                    if (h > 99) h = 99;
                    sprintf(tmp, "%dh%02d", (int)h, (int)m);
                }
                break;
            }
            case 'W': {
                if (!hdr_valid || cur_entry.pts == 0u) {
                    sprintf(tmp, "0.0K");
                } else {
                    int32_t o0 = dph_sample_off_hz(0u);
                    int32_t om = dph_sample_off_hz((uint16_t)(cur_entry.pts / 2u));
                    int32_t o1 = dph_sample_off_hz((uint16_t)(cur_entry.pts - 1u));
                    int32_t lo = o0, hi = o0;
                    if (om < lo) lo = om;
                    if (om > hi) hi = om;
                    if (o1 < lo) lo = o1;
                    if (o1 > hi) hi = o1;
                    uint32_t span_100 = (uint32_t)(hi - lo + 50) / 100u;
                    sprintf(tmp, "%u.%uK", (unsigned)(span_100 / 10u), (unsigned)(span_100 % 10u));
                }
                break;
            }
            case 'X': sprintf(tmp, "%d", (int)cal_ppm); break;
            default:  sprintf(tmp, "-"); break;
        }
        for (size_t j = 0; tmp[j] != '\0' && oi + 1 < sz; j++)
            out[oi++] = tmp[j];
    }
    out[oi] = '\0';
}

static void DPH_TriAuto(void)
{
    bool tx = (ptt_down || so50_tx);
    uint8_t rx_y = 4, tx_y = 12;
    uint8_t rx_f = 2, tx_f = 0;
    for (size_t i = 0; i < DPH_ITEM_COUNT; i++) {
        const dph_item_t *it = &dph_layout[i];
        if (it->page != 1) continue;
        if (strstr(it->text, "$F") != NULL) { rx_y = it->y; rx_f = it->font; }
        else if (strstr(it->text, "$Y") != NULL) { tx_y = it->y; tx_f = it->font; }
    }
    uint8_t target_y = tx ? tx_y : rx_y;
    uint8_t target_f = tx ? tx_f : rx_f;
    uint8_t top_y = (target_f >= 1) ? (uint8_t)((target_y / 8u) * 8u + 1u) : target_y;
    for (uint8_t r = 0; r < 5; r++) {
        uint8_t w = (r <= 2) ? (r + 1) : (5 - r);
        for (uint8_t c = 0; c < w; c++) {
            PutPixel(0 + c, top_y + r, true);
        }
    }
}

static void DPH_InvertTopBar(void)
{
    for (uint8_t x = 0; x < LCD_WIDTH; x++) {
        gFrameBuffer[0][x] ^= 0x7Fu;
    }
}

static void DPH_DrawChrome(uint8_t page)
{
    switch (page) {
        case 0: /* READY */
            DPH_InvertTopBar();
            UI_DrawLineBuffer(gFrameBuffer, 0, 27, 127, 27, true);
            UI_DrawLineBuffer(gFrameBuffer, 0, 46, 127, 46, true);
            break;
        case 1: /* RUN */
            UI_DrawLineBuffer(gFrameBuffer, 0, 19, 127, 19, true);
            break;
        case 2: /* DONE */
            DPH_InvertTopBar();
            UI_DrawLineBuffer(gFrameBuffer, 0, 25, 127, 25, true);
            UI_DrawLineBuffer(gFrameBuffer, 0, 46, 127, 46, true);
            break;
        case 3: /* EMPTY */
            DPH_InvertTopBar();
            UI_DrawLineBuffer(gFrameBuffer, 0, 46, 127, 46, true);
            break;
        case 7: /* PRE-LISTEN */
        case 8: /* POST-LISTEN */
            DPH_InvertTopBar();
            UI_DrawLineBuffer(gFrameBuffer, 0, 26, 127, 26, true);
            UI_DrawLineBuffer(gFrameBuffer, 0, 46, 127, 46, true);
            break;
        default:
            break;
    }
}

static void DPH_DrawPage(uint8_t page)
{
    char buf[48];
    if (page == 1) {
        DPH_TriAuto();
    }
    for (size_t i = 0; i < DPH_ITEM_COUNT; i++) {
        const dph_item_t *it = &dph_layout[i];
        if (it->page != page)
            continue;
        if (it->font == 4) {
            DPH_Progress(it->x, (int16_t)it->y);
            continue;
        }
        if (cur_entry.up10 == 0u && strstr(it->text, "$Y") != NULL)
            continue;
        DPH_Expand(it->text, buf, sizeof(buf));
        uint8_t len = (uint8_t)strlen(buf);
        if (it->font == 0) {
            uint8_t w = (uint8_t)(len * 4u);
            uint8_t x = it->x;
            if (it->align == 2) x = (x >= w) ? (uint8_t)(x - w) : 0u;
            else if (it->align == 1) x = (x >= w / 2u) ? (uint8_t)(x - w / 2u) : 0u;
            GUI_DisplaySmallest(buf, x, it->y, false, true);
        } else {
            uint8_t line = (uint8_t)(it->y / 8u);
            if (it->font == 3) {
                UI_DisplayFrequency(buf, it->x, line, it->align == 1);
            } else {
                uint8_t w = (uint8_t)(len * 7u);
                uint8_t x = it->x;
                if (it->align == 2) x = (x >= w) ? (uint8_t)(x - w) : 0u;
                else if (it->align == 1) x = (x >= w / 2u) ? (uint8_t)(x - w / 2u) : 0u;
                if (line < FRAME_LINES) {
                    if (it->font == 2) {
                        UI_PrintStringSmallBold(buf, x, 0, line);
                    } else {
                        UI_PrintStringSmallNormal(buf, x, 0, line);
                    }
                }
            }
        }
    }
    DPH_DrawChrome(page);
}

static void DPH_DrawCal(void)
{
    char buf[24];
    UI_PrintStringSmallBold("TIME CALIBRATE", 0, 127, 0);
    DPH_InvertTopBar();
    UI_DrawRectangleBuffer(gFrameBuffer, 10, 13, 117, 42, true);
    char d[15];
    for (uint8_t i = 0; i < 14; i++)
        d[i] = (i < cal_digit_cnt) ? (char)('0' + cal_digits[i]) : '_';
    d[14] = 0;
    sprintf(buf, "%.4s-%.2s-%.2s", d, d + 4, d + 6);
    UI_PrintStringSmallBold(buf, 0, 127, 2);
    sprintf(buf, "%.2s:%.2s:%.2s", d + 8, d + 10, d + 12);
    UI_PrintStringSmallBold(buf, 0, 127, 4);
    UI_DrawLineBuffer(gFrameBuffer, 0, 46, 127, 46, true);
    GUI_DisplaySmallest("*:DEL  M:OK  EXIT:ESC", 22, 49, false, true);
}

static void DPH_DrawInfo(void)
{
    UI_PrintStringSmallBold("SimpleDoppler", 0, 127, 0);
    DPH_InvertTopBar();
    UI_PrintStringSmallNormal("Dev: BG0FPJ", 0, 127, 2);
    UI_PrintStringSmallNormal("Base: F4HWN v7", 0, 127, 3);
    GUI_DisplaySmallest("Built: " __DATE__, 28, 36, false, true);
    UI_DrawLineBuffer(gFrameBuffer, 0, 46, 127, 46, true);
    GUI_DisplaySmallest("EXIT / 0: BACK", 36, 49, false, true);
}

void UI_DisplayDoppler(void)
{
    UI_DisplayClear();

    if (info_mode) {
        DPH_DrawInfo();
        ST7565_BlitFullScreen();
        return;
    }

    if (cal_mode) {
        DPH_DrawCal();
        ST7565_BlitFullScreen();
        return;
    }

    switch (phase) {
        case DPH_PHASE_READY: DPH_DrawPage(0); break;
        case DPH_PHASE_RUN:   DPH_DrawPage(1); break;
        case DPH_PHASE_DONE:  DPH_DrawPage(2); break;
        case DPH_PHASE_EMPTY: DPH_DrawPage(3); break;
        case DPH_PHASE_EXT:   DPH_DrawPage(1); break;
        case DPH_PHASE_PRE:   DPH_DrawPage(7); break;
        case DPH_PHASE_POST:  DPH_DrawPage(8); break;
        default:              DPH_DrawPage(3); break;
    }

    ST7565_BlitFullScreen();
}
