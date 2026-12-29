/* Doppler auto-tune page (satellite pass tracking) for v7.0.0 */

#ifndef APP_DOPPLER_H
#define APP_DOPPLER_H

#include <stdbool.h>
#include <stdint.h>
#include "driver/keyboard.h"

/* External Flash layout (v7.0.0):
 * - Calibration sector: 0x001B9000..0x001B9FFF (4 KiB, inside APP RESERVE)
 * - Pass table region:  0x001BA000..0x001C9FFF (64 KiB, 16 sectors)
 */
#define DPH_CAL_ADDR        0x001B9000u
#define DPH_BASE_ADDR       0x001BA000u
#define DPH_REGION_SIZE     0x00010000u
#define DPH_REGION_END      (DPH_BASE_ADDR + DPH_REGION_SIZE)
#define DPH_SAMPLE_OFF      0x00001000u

#define DPH_CAL_MAGIC       "DPC1"
#define DPH_CAL_VERSION     1u
#define DPH_PPM_MAX         76
#define DPH_PPM_NONE        (-100000)

#ifdef VERSION_STRING
    #define DPH_FW_TAG      VERSION_STRING
#else
    #define DPH_FW_TAG      "v7.0.0"
#endif

#ifdef AUTHOR_STRING
    #define DPH_FW_BASE     AUTHOR_STRING
#else
    #define DPH_FW_BASE     "F4HWN"
#endif

#define DPH_FW_DEV          "BG0FPJ"
#define DPH_FW_NAME         "SimpleDoppler V4"

#define DPH_MAGIC           "DPT1"
#define DPH_VERSION         6u
#define DPH_VERSION_MIN     5u
#define DPH_YEAR_FALLBACK   26u
#define DPH_HDR_SIZE        16u
#define DPH_ENTRY_SIZE      40u
#define DPH_ENTRY_MAX       255u
#define DPH_PASS_MAX        102u
#define DPH_STEP_MS_MIN     5000u
#define DPH_DUR_S_MAX       1500u
#define DPH_PT_SIZE_V5      6u
#define DPH_PT_SIZE_V6      8u
#define DPH_PT_SIZE         8u
/* 64 KiB 表区里最多装得下多少样点（v6 宽度）；表项 pts 超过它必然是坏表 */
#define DPH_PTS_MAX         ((DPH_REGION_SIZE - DPH_SAMPLE_OFF) / DPH_PT_SIZE)

#define DPH_UNLOCK_TOKEN    0x31555044u     /* "DPU1" little-endian */
#define DPH_UNLOCK_CREDITS  64u

#define DOPPLER_TONE_ST_ACCEPT   0x01u
#define DOPPLER_TONE_ST_APPLIED  0x02u
#define DOPPLER_TONE_ST_REJECT   0x04u
#define DOPPLER_TONE_ST_PENDING  0x08u

/* State machine phases (compatible with 0x076A) */
typedef enum {
    DPH_PHASE_OFF   = 0,
    DPH_PHASE_READY = 1,
    DPH_PHASE_RUN   = 2,
    DPH_PHASE_DONE  = 3,
    DPH_PHASE_EMPTY = 4,
    DPH_PHASE_EXT   = 5,
    DPH_PHASE_PRE   = 6,
    DPH_PHASE_POST  = 7
} dph_phase_t;

typedef struct __attribute__((packed)) {
    char     name[16];
    uint32_t freq10;       /* downlink, 10 Hz units */
    uint32_t data_off;     /* physical address of samples */
    uint32_t up10;         /* uplink, 10 Hz units (0 = RX only) */
    uint16_t aos_min;      /* LOCAL start time, in 2-second steps */
    uint16_t dur_s;
    uint16_t pts;          /* number of samples */
    uint16_t step_ms;      /* sample spacing in ms */
    uint16_t ctcss10;      /* uplink CTCSS in 0.1 Hz (670 = 67.0 Hz), 0 = none */
    uint8_t  flags;        /* [3:0] day offset from first pass (0..15) */
    uint8_t  max_el;
} dph_entry_t;

typedef struct __attribute__((packed)) {
    char     magic[4];
    uint8_t  version;
    uint8_t  count;
    uint16_t hdr_size;
    uint32_t data_off;
    uint32_t date;         /* first pass: (year-2000)<<9 | month<<5 | day */
} dph_header_t;

typedef struct __attribute__((packed)) {
    char     magic[4];
    uint8_t  version;
    uint8_t  pad[3];
    int32_t  ppm;
    uint16_t crc;
    uint16_t pad2;
} dph_cal_t;

typedef struct __attribute__((packed)) {
    uint8_t     page;
    uint8_t     font;
    uint8_t     align;
    uint8_t     x;
    uint8_t     y;
    const char *text;
} dph_item_t;

/* Core lifecycle & UI */
void DOPPLER_Start(void);
bool DOPPLER_IsActive(void);
bool DOPPLER_ExtActive(void);
void DOPPLER_ProcessKeys(KEY_Code_t Key, bool bKeyPressed, bool bKeyHeld);
void DOPPLER_KeySide1(bool bKeyPressed);
void DOPPLER_KeySide2(bool bKeyPressed);
bool DOPPLER_Side1Held(void);
uint32_t DOPPLER_TxFrequency(void);
void DOPPLER_ApplyTx(uint32_t tx_f);
void DOPPLER_Tick10ms(void);
void UI_DisplayDoppler(void);

/* Flash table operations (0=ok, 1=bad arg, 2=write fail, 3=verify mismatch) */
uint8_t DPH_TableErase(uint32_t addr);
uint8_t DPH_TableWrite(uint32_t addr, const uint8_t *pBuffer, uint16_t len);
uint8_t DPH_TableRead(uint32_t addr, uint8_t *pBuffer, uint16_t len);
bool    DPH_TableRangeOk(uint32_t addr, uint32_t len);
void    DPH_UnlockRegion(void);
uint8_t DPH_UnlockCredits(void);
void    DOPPLER_ReloadTable(void);

/* External control & UART protocol (proto 7) */
bool     DOPPLER_SetExtControl(bool on);
uint8_t  DOPPLER_ExtState(void);
uint8_t  DOPPLER_Proto(void);
bool     DOPPLER_ExtPageSet(bool on);
uint8_t  DPH_PhaseGet(void);
void     DOPPLER_ExtPush(const uint8_t *p, uint8_t len);
uint8_t  DOPPLER_ExtSetTone(uint16_t tone10);
uint16_t DOPPLER_ExtToneGet(void);
void     DOPPLER_ExtHeartbeat(void);
bool     DOPPLER_SetClock(uint32_t days, uint32_t local_sec);

/* Calibration & info */
const char *DPH_FwTag(void);
int32_t     DPH_PpmGet(void);
void        DPH_ApplyXtalFreqLow(int32_t freq_low);
void        DOPPLER_LoadCal(void);

#endif /* APP_DOPPLER_H */
