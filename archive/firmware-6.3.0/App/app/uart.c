/* Copyright 2025 muzkr https://github.com/muzkr
 * Copyright 2023 Dual Tachyon
 * https://github.com/DualTachyon
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 *     Unless required by applicable law or agreed to in writing, software
 *     distributed under the License is distributed on an "AS IS" BASIS,
 *     WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *     See the License for the specific language governing permissions and
 *     limitations under the License.
 */

#include <string.h>

#if !defined(ENABLE_OVERLAY)
    #include "py32f0xx.h"
#endif
#ifdef ENABLE_FMRADIO_EMBEDDED
    #include "app/fm.h"
#endif
#include "app/uart.h"
#ifdef ENABLE_AIRCOPY_UART
#include "app/aircopy.h"
#endif
#include "board.h"
#include "py32f071_ll_dma.h"
#include "driver/backlight.h"
#include "driver/bk4819.h"
#include "driver/crc.h"
#include "driver/eeprom.h"
#include "driver/gpio.h"
#include "driver/keyboard.h"
#include "driver/st7565.h"

#if defined(ENABLE_UART)
#include "driver/uart.h"
#endif

#if defined(ENABLE_USB)
#include "driver/vcp.h"
#endif

#include "functions.h"
#include "misc.h"
#include "settings.h"
#include "version.h"

#ifdef ENABLE_FEAT_F4HWN_DOPPLER
    #include "app/doppler.h"
    #include "driver/py25q16.h"
#endif

#ifdef ENABLE_FEAT_F4HWN_MULTIBOOT
    #include "driver/mb_flash.h"
    #ifdef ENABLE_FEAT_F4HWN_EXT_FLASH_RW
        #include "driver/py25q16.h"
    #endif
#endif

#ifdef ENABLE_FEAT_F4HWN_OVERLAY_APPS
    #include "apps/app_overlay.h"
#endif

#if defined(ENABLE_OVERLAY)
    #include "sram-overlay.h"
#endif

#define UNUSED(x) (void)(x)

#define DMA_INDEX(x, y, z) (((x) + (y)) % (z))

#if defined(ENABLE_UART)
    #define DMA_CHANNEL LL_DMA_CHANNEL_2
#endif

// !! Make sure this is correct!
#define MAX_REPLY_SIZE 144

#ifdef ENABLE_AIRCOPY_UART
#define UART_CMD_AIRCOPY 0x0740u
#endif

typedef struct {
    uint16_t ID;
    uint16_t Size;
} Header_t;

typedef struct {
    uint8_t  Padding[2];
    uint16_t ID;
} Footer_t;

typedef struct {
    Header_t Header;
    uint32_t Timestamp;
} CMD_0514_t;

typedef struct {
    Header_t Header;
    struct {
        char     Version[16];
        bool     bHasCustomAesKey;
        bool     bIsInLockScreen;
        uint8_t  Padding[2];
        uint32_t Challenge[4];
    } Data;
} REPLY_0514_t;

typedef struct {
    Header_t Header;
    uint16_t Offset;
    uint8_t  Size;
    uint8_t  Padding;
    uint32_t Timestamp;
} CMD_051B_t;

typedef struct {
    Header_t Header;
    struct {
        uint16_t Offset;
        uint8_t  Size;
        uint8_t  Padding;
        uint8_t  Data[128];
    } Data;
} REPLY_051B_t;

typedef struct {
    Header_t Header;
    uint16_t Offset;
    uint8_t  Size;
    bool     bAllowPassword;
    uint32_t Timestamp;
    uint8_t  Data[0];
} CMD_051D_t;

typedef struct {
    Header_t Header;
    struct {
        uint16_t Offset;
    } Data;
} REPLY_051D_t;

#ifdef ENABLE_EXTRA_UART_CMD
typedef struct {
    Header_t Header;
    struct {
        uint16_t RSSI;
        uint8_t  ExNoiseIndicator;
        uint8_t  GlitchIndicator;
    } Data;
} REPLY_0527_t;

typedef struct {
    Header_t Header;
    struct {
        uint16_t Voltage;
        uint16_t Current;
    } Data;
} REPLY_0529_t;

typedef struct {
    Header_t Header;
    uint32_t Response[4];
} CMD_052D_t;
#endif

typedef struct {
    Header_t Header;
    struct {
        bool bIsLocked;
        uint8_t Padding[3];
    } Data;
} REPLY_052D_t;


#ifdef ENABLE_EXTRA_UART_CMD
typedef struct {
    Header_t Header;
    uint32_t Timestamp;
} CMD_052F_t;
#endif

static const uint8_t Obfuscation[16] =
{
    0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40, 0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80
};

typedef union
{
    uint8_t Buffer[256];
    struct
    {
        Header_t Header;
        uint8_t Data[252];
    };
} UART_Command_t __attribute__ ((aligned (4)));


#if defined(ENABLE_UART)
    static uint32_t UART_Timestamp;
    static UART_Command_t UART_Command;
    static uint16_t gUART_WriteIndex;
#endif
#if defined(ENABLE_USB)
    static uint32_t VCP_Timestamp;
    static UART_Command_t VCP_Command;
    uint16_t VCP_ReadIndex;   /* also read by overlay apps (app_overlay.c) */
#endif

// static bool     bIsEncrypted = true;
#define bIsEncrypted true

#ifdef ENABLE_USB
static void SendReply_VCP(void *pReply, uint16_t Size)
{
    static uint8_t VCP_ReplyBuf[MAX_REPLY_SIZE + sizeof(Header_t) + sizeof(Footer_t)]
        __attribute__((aligned(4)));

    // !!
    if (Size > MAX_REPLY_SIZE)
    {
        return;
    }

    uint8_t *pBody   = VCP_ReplyBuf + sizeof(Header_t);
    uint8_t *pFooter = pBody + Size;

    memcpy(pBody, pReply, Size);
    pReply = pBody;

    /* 回包 CRC 以前恒填 0xFFFF，等于"发送端不算"，App 那边看到 0xFFFF 就跳过
     * 校验 —— 于是整条回包路上没有任何一层能发现电台的话被听错了。5 Hz 推帧、
     * 发射时 USB 与 BK4819 抢总线，掉的正是这条方向。请求方向一直是真校验
     * （见 UART_IsCommandAvailable 里那句 CRC_Calculate == Crc），两端不对称。
     * 必须在下发混淆之前算：下面那个循环会把 pReply 原地改掉。 */
    const uint16_t crc = CRC_Calculate(pReply, Size);

    if (bIsEncrypted)
    {
        uint8_t     *pBytes = (uint8_t *)pReply;
        unsigned int i;
        for (i = 0; i < Size; i++)
            pBytes[i] ^= Obfuscation[i % 16];
    }

    /* Build the transport header/footer byte by byte. The reply body may have
     * an odd size, so pFooter is not necessarily half-word aligned; casting it
     * to Footer_t and storing ID as uint16_t can HardFault on Cortex-M0+. */
    VCP_ReplyBuf[0] = 0xAB;
    VCP_ReplyBuf[1] = 0xCD;
    VCP_ReplyBuf[2] = (uint8_t)(Size & 0xFFu);
    VCP_ReplyBuf[3] = (uint8_t)(Size >> 8);

    // VCP_Send((uint8_t *)&Header, sizeof(Header));
    // VCP_Send(pReply, Size);

    if (bIsEncrypted)
    {
        pFooter[0] = Obfuscation[(Size + 0) % 16] ^ (uint8_t)(crc & 0xFFu);
        pFooter[1] = Obfuscation[(Size + 1) % 16] ^ (uint8_t)(crc >> 8);
    }
    else
    {
        pFooter[0] = (uint8_t)(crc & 0xFFu);
        pFooter[1] = (uint8_t)(crc >> 8);
    }
    pFooter[2] = 0xDC;
    pFooter[3] = 0xBA;

    // VCP_Send((uint8_t *)&Footer, sizeof(Footer));

    VCP_SendAsync(VCP_ReplyBuf, sizeof(Header_t) + Size + sizeof(Footer_t));
}
#endif // ENABLE_USB

static void SendReply(uint32_t Port, void *pReply, uint16_t Size)
{
#if defined(ENABLE_USB)
    if (Port == UART_PORT_VCP)
    {
        SendReply_VCP(pReply, Size);
        return;
    }
#endif

#if defined(ENABLE_UART)
    Header_t Header;
    Footer_t Footer;

    /* 与 SendReply_VCP 同一件事：真算 CRC，算在混淆之前。
     * 这条 0x0527/0x0601 那类走硬件 UART 的口也一并受益。 */
    const uint16_t crc = CRC_Calculate(pReply, Size);

    if (bIsEncrypted)
    {
        uint8_t     *pBytes = (uint8_t *)pReply;
        unsigned int i;
        for (i = 0; i < Size; i++)
            pBytes[i] ^= Obfuscation[i % 16];
    }

    Header.ID = 0xCDAB;
    Header.Size = Size;

    UART_Send(&Header, sizeof(Header));
    UART_Send(pReply, Size);

    if (bIsEncrypted)
    {
        Footer.Padding[0] = Obfuscation[(Size + 0) % 16] ^ (uint8_t)(crc & 0xFFu);
        Footer.Padding[1] = Obfuscation[(Size + 1) % 16] ^ (uint8_t)(crc >> 8);
    }
    else
    {
        Footer.Padding[0] = (uint8_t)(crc & 0xFFu);
        Footer.Padding[1] = (uint8_t)(crc >> 8);
    }
    Footer.ID = 0xBADC;

    UART_Send(&Footer, sizeof(Footer));
#endif
}

/* ------------------------------------------------------------------ *
 * DevLoop：整屏回传 + 按键注入（给 dsh-devloop 做设备闭环验收用）
 *
 * 两条命令都只碰 RAM：一条读渲染后的 gFrameBuffer（不重新渲染、不重画，
 * 读到的就是这一刻屏上的东西），一条往 KEYBOARD_Poll 的注入通道塞一个
 * 虚拟按键。DOPPLER_ 的任何状态、任何版面坐标、任何现成包格式都不动。
 * ------------------------------------------------------------------ */
#if defined(ENABLE_UART) || defined(ENABLE_USB)
#define DEVLOOP_DUMP_PAGES      7u      /* FRAME_LINES：128x64 屏的有效 56 行 */
#define DEVLOOP_DUMP_PAGE_SIZE  128u
#define DEVLOOP_DUMP_DATA_SIZE  (DEVLOOP_DUMP_PAGES * (1u + DEVLOOP_DUMP_PAGE_SIZE))
#define DEVLOOP_DUMP_BODY_SIZE  (sizeof(Header_t) + DEVLOOP_DUMP_DATA_SIZE)
#define DEVLOOP_DUMP_FRAME_SIZE (sizeof(Header_t) + DEVLOOP_DUMP_BODY_SIZE + sizeof(Footer_t))

/* 帧格式与 SendReply 一模一样（AB CD | size(LE) | body | crc(LE, 已混淆) | DC BA，
 * body 逐字节按 Obfuscation[i % 16] 混淆，CRC 在混淆之前算），差别只有两个：
 *   1. 没有 MAX_REPLY_SIZE(144) 那道天花板 —— 903 字节的屏幕 dump 走不了 SendReply；
 *   2. 发送缓冲是 static：VCP 那条 cdc_acm_data_send_with_dtr 要等主机把 FIFO
 *      取走才返回，传进去的指针必须一直有效，不能放栈上。
 * 硬件串口 UART_Send 是忙等逐字节，915 字节 @38400 ≈ 240 ms，整帧一次发完，
 * 中途不插别的包（否则 PC 侧要处理"半帧之间夹一条别的回复"）。 */
static void DevLoop_DumpScreen(uint32_t Port)
{
    /* 一整帧就地拼在 static 缓冲里：Frame[0..3] 是传输头，Frame[4..] 是 body
     * （Header_t + 903 字节数据），最后 4 字节是尾。只留这一块静态缓冲，
     * 不再另开一份 Body —— 那会白吃 907 字节 RAM（这颗片子只有 16 KB）。
     * 每次 dump 都整块重填，所以就地混淆没有"越擦越花"的问题。 */
    static uint8_t Frame[DEVLOOP_DUMP_FRAME_SIZE] __attribute__((aligned(4)));
    uint8_t *pBody = Frame + sizeof(Header_t);
    uint16_t Size  = (uint16_t)DEVLOOP_DUMP_BODY_SIZE;
    Header_t *pHeader = (Header_t *)pBody;
    uint16_t crc;
    uint16_t i;
    uint8_t  page;
    uint16_t x;

    pHeader->ID   = 0x0741;
    pHeader->Size = DEVLOOP_DUMP_DATA_SIZE;

    for (page = 0; page < DEVLOOP_DUMP_PAGES; page++)
    {
        uint8_t *pDst = &pBody[sizeof(Header_t) + (uint16_t)page * (1u + DEVLOOP_DUMP_PAGE_SIZE)];
        pDst[0] = (uint8_t)(0x40u | page);
        for (x = 0; x < DEVLOOP_DUMP_PAGE_SIZE; x++)
            pDst[1u + x] = gFrameBuffer[page][x];
    }

    /* 与 SendReply 完全同一套：CRC 在混淆之前算，body 逐字节 XOR Obfuscation[i%16]，
     * 尾部两字节 CRC 也各自带自己的混淆。 */
    crc = CRC_Calculate(pBody, Size);
    for (i = 0; i < Size; i++)
        pBody[i] = (uint8_t)(pBody[i] ^ Obfuscation[i % 16]);

    Frame[0] = 0xAB;
    Frame[1] = 0xCD;
    Frame[2] = (uint8_t)(Size & 0xFFu);
    Frame[3] = (uint8_t)(Size >> 8);

    Frame[4 + Size + 0] = (uint8_t)(Obfuscation[(Size + 0) % 16] ^ (uint8_t)(crc & 0xFFu));
    Frame[4 + Size + 1] = (uint8_t)(Obfuscation[(Size + 1) % 16] ^ (uint8_t)(crc >> 8));
    Frame[4 + Size + 2] = 0xDC;
    Frame[4 + Size + 3] = 0xBA;

#if defined(ENABLE_USB)
    if (Port == UART_PORT_VCP)
    {
        /* 阻塞版：异步版返回时 USB 还在从这块 static 缓冲里取数，下一条命令
         * 就可能把它覆盖掉。915 字节的全速批量传输远短于一帧，等它发完更稳。 */
        VCP_Send(Frame, (uint32_t)DEVLOOP_DUMP_FRAME_SIZE);
        return;
    }
#endif
#if defined(ENABLE_UART)
    UART_Send(Frame, (uint32_t)DEVLOOP_DUMP_FRAME_SIZE);
#else
    (void)Port;
#endif
}

/* 0x0742：注入一次按键。Data[0]=KEY_Code_t，Data[1..2]=按住时长 ms（LE）。
 * 一拍 = app.c 的 10 ms 时隙；app.c 的消抖要 2 拍才认"按下"，长按要
 * key_repeat_delay_10ms(40) 拍才发 held。所以最少给 4 拍，上限 200 拍（2 s），
 * 一个按键事件不该把 10 ms 时隙上的按键通道占得比这更久。 */
static void DevLoop_InjectKey(uint32_t Port, const uint8_t *pData, uint16_t Size)
{
    struct __attribute__((packed)) {
        Header_t Header;
        uint8_t  Key;
        uint8_t  Polls;
        uint8_t  Status;    /* 0 = 已注入，1 = 键码非法，2 = 上一发还没走完 */
    } Reply;
    uint32_t polls;
    uint16_t hold_ms;
    uint8_t  key;

    memset(&Reply, 0, sizeof(Reply));
    Reply.Header.ID   = 0x0743;
    Reply.Header.Size = 3u;

    if (Size < 3u)
    {
        Reply.Key    = 0xFFu;
        Reply.Polls  = 0u;
        Reply.Status = 1u;
        SendReply(Port, &Reply, sizeof(Reply));
        return;
    }

    key     = pData[0];
    hold_ms = (uint16_t)((uint16_t)pData[1] | ((uint16_t)pData[2] << 8));
    polls   = ((uint32_t)hold_ms + 9u) / 10u;   /* 向上取整，宁长勿短 */
    if (polls < 4u)   polls = 4u;
    if (polls > 200u) polls = 200u;

    Reply.Key   = key;
    Reply.Polls = (uint8_t)polls;

    if (key >= KEY_INVALID || gKeyFromDevLoop != KEY_INVALID)
    {
        Reply.Status = (key >= KEY_INVALID) ? 1u : 2u;
    }
    else
    {
        KEYBOARD_DevLoopInject((KEY_Code_t)key, (uint8_t)polls);
        Reply.Status = 0u;
    }

    SendReply(Port, &Reply, sizeof(Reply));
}
#endif

#ifdef ENABLE_AIRCOPY_UART
void UART_SendAircopy(const uint16_t *data, uint8_t words)
{
    static union {
        uint8_t Bytes[sizeof(Header_t) + 2u +
                      AIRCOPY_FRAME_WORDS_MAX * sizeof(uint16_t) + sizeof(uint16_t)];
        struct __attribute__((packed, aligned(4))) {
            Header_t Header;
            uint8_t Words;
            uint8_t Reserved;
            uint16_t Data[AIRCOPY_FRAME_WORDS_MAX];
        } Packet;
    } Frame;
    Header_t transportHeader;
    const uint16_t transportFooter = 0xBADCu;

    if (words == 0u || words > AIRCOPY_FRAME_WORDS_MAX)
        return;

    Frame.Packet.Header.ID = UART_CMD_AIRCOPY;
    Frame.Packet.Header.Size = (uint16_t)(2u + words * sizeof(Frame.Packet.Data[0]));
    Frame.Packet.Words = words;
    Frame.Packet.Reserved = 0;
    memcpy(Frame.Packet.Data, data, words * sizeof(Frame.Packet.Data[0]));

    const uint16_t bodySize = (uint16_t)(sizeof(Frame.Packet.Header) +
                                         Frame.Packet.Header.Size);
    const uint16_t crc = CRC_Calculate(Frame.Bytes, bodySize);
    Frame.Bytes[bodySize] = (uint8_t)crc;
    Frame.Bytes[bodySize + 1u] = (uint8_t)(crc >> 8);

    // Peer radios feed this packet back through UART_IsCommandAvailable(), so
    // unlike a PC reply it must carry a real CRC instead of the 0xFFFF marker.
    for (uint16_t i = 0; i < bodySize + sizeof(crc); i++)
        Frame.Bytes[i] ^= Obfuscation[i % 16u];

    transportHeader.ID = 0xCDABu;
    transportHeader.Size = bodySize;
    UART_Send(&transportHeader, sizeof(transportHeader));
    UART_Send(Frame.Bytes, bodySize + sizeof(crc));
    UART_Send(&transportFooter, sizeof(transportFooter));
}
#endif

static void SendVersion(uint32_t Port)
{
    REPLY_0514_t Reply;

    Reply.Data.Padding[0] = Reply.Data.Padding[1] = 0;
    Reply.Header.ID = 0x0515;
    Reply.Header.Size = sizeof(Reply.Data);
    strncpy(Reply.Data.Version, Version, sizeof(Reply.Data.Version));
    Reply.Data.bHasCustomAesKey = bHasCustomAesKey;
    Reply.Data.bIsInLockScreen = bIsInLockScreen;
    Reply.Data.Challenge[0] = gChallenge[0];
    Reply.Data.Challenge[1] = gChallenge[1];
    Reply.Data.Challenge[2] = gChallenge[2];
    Reply.Data.Challenge[3] = gChallenge[3];

    SendReply(Port, &Reply, sizeof(Reply));
}

#ifndef ENABLE_FEAT_F4HWN
static bool IsBadChallenge(const uint32_t *pKey, const uint32_t *pIn, const uint32_t *pResponse)
{
    // PY32 has no AES hardware
    /*
    unsigned int i;
    uint32_t     IV[4];

    IV[0] = 0;
    IV[1] = 0;
    IV[2] = 0;
    IV[3] = 0;

    AES_Encrypt(pKey, IV, pIn, IV, true);

    for (i = 0; i < 4; i++)
        if (IV[i] != pResponse[i])
            return true;
    */

    return false;
}
#endif

// session init, sends back version info and state
// timestamp is a session id really
static void CMD_0514(uint32_t Port, const uint8_t *pBuffer)
{
    const CMD_0514_t *pCmd = (const CMD_0514_t *)pBuffer;

    if(0) {}
#if defined(ENABLE_UART)
    else if (Port == UART_PORT_UART)
    {
        UART_Timestamp = pCmd->Timestamp;
    }
#endif
#if defined(ENABLE_USB)
    else if (Port == UART_PORT_VCP)
    {
        VCP_Timestamp = pCmd->Timestamp;
    }
#endif

#ifdef ENABLE_FMRADIO_EMBEDDED
    gFmRadioCountdown_500ms = fm_radio_countdown_500ms;
#endif

    gSerialConfigCountDown_500ms = 12; // 6 sec

    // Backlight left untouched: a serial session is neutral, so the normal BLTime
    // inactivity countdown keeps running from the last keypress (no forced turn-off).

    SendVersion(Port);
}

// read eeprom
static void CMD_051B(uint32_t Port, const uint8_t *pBuffer)
{
    const CMD_051B_t *pCmd = (const CMD_051B_t *)pBuffer;
    REPLY_051B_t      Reply;
    bool              bLocked = false;

    uint32_t Timestamp = 0;

    if(0) {}
#if defined(ENABLE_UART)
    else if (Port == UART_PORT_UART)
    {
        Timestamp = UART_Timestamp;
    }
#endif
#if defined(ENABLE_USB)
    else if (Port == UART_PORT_VCP)
    {
        Timestamp = VCP_Timestamp;
    }
#endif
    else
    {
        return;
    }

    if (pCmd->Timestamp != Timestamp)
        return;

    gSerialConfigCountDown_500ms = 12; // 6 sec

    #ifdef ENABLE_FMRADIO_EMBEDDED
        gFmRadioCountdown_500ms = fm_radio_countdown_500ms;
    #endif

    // Reject reads that do not fit in the fixed-size reply buffer.
    if (pCmd->Size > sizeof(Reply.Data.Data))
        return;

    memset(&Reply, 0, sizeof(Reply));
    Reply.Header.ID   = 0x051C;
    Reply.Header.Size = pCmd->Size + 4;
    Reply.Data.Offset = pCmd->Offset;
    Reply.Data.Size   = pCmd->Size;

    if (bHasCustomAesKey)
        bLocked = gIsLocked;

    if (!bLocked)
    {
        EEPROM_ReadBuffer(pCmd->Offset, Reply.Data.Data, pCmd->Size);
    }

    SendReply(Port, &Reply, pCmd->Size + 8);
}

// write eeprom
static void CMD_051D(uint32_t Port, const uint8_t *pBuffer)
{
    const CMD_051D_t *pCmd = (const CMD_051D_t *)pBuffer;
    REPLY_051D_t Reply;
    bool bReloadEeprom;
    bool bIsLocked;

    uint32_t Timestamp = 0;

    /* Bound the write against the received frame: Data[] must hold pCmd->Size
     * bytes, otherwise the loop below would read adjacent RAM and persist it to
     * EEPROM (memory disclosure). A non-multiple-of-8 Size is NOT rejected: the
     * Size/8 loop simply truncates the sub-page tail, matching the historical
     * behavior CHIRP relies on for its final (unaligned) config block. */
    if (pCmd->Header.Size < 8u + pCmd->Size)
        return;

    if(0) {}
#if defined(ENABLE_UART)
    else if (Port == UART_PORT_UART)
    {
        Timestamp = UART_Timestamp;
    }
#endif
#if defined(ENABLE_USB)
    else if (Port == UART_PORT_VCP)
    {
        Timestamp = VCP_Timestamp;
    }
#endif
    else
    {
        return;
    }

    if (pCmd->Timestamp != Timestamp)
        return;

    gSerialConfigCountDown_500ms = 12; // 6 sec
    gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
    
    bReloadEeprom = false;

    #ifdef ENABLE_FMRADIO_EMBEDDED
        gFmRadioCountdown_500ms = fm_radio_countdown_500ms;
    #endif

    Reply.Header.ID   = 0x051E;
    Reply.Header.Size = sizeof(Reply.Data);
    Reply.Data.Offset = pCmd->Offset;

    bIsLocked = bHasCustomAesKey ? gIsLocked : false;

    if (!bIsLocked)
    {
        unsigned int i;
        for (i = 0; i < (pCmd->Size / 8); i++)
        {
            const uint16_t Offset = pCmd->Offset + (i * 8U);

            if (Offset >= 0x0F30 && Offset < 0x0F40)
                if (!gIsLocked)
                    bReloadEeprom = true;

            if ((Offset < 0x0E98 || Offset >= 0x0EA0) || !bIsInLockScreen || pCmd->bAllowPassword)
            {    
                EEPROM_WriteBuffer(Offset, &pCmd->Data[i * 8U], 8);
            }
        }

        if (bReloadEeprom)
#ifdef ENABLE_FEAT_F4HWN_MULTIBOOT_HOT_CFG
            SETTINGS_InitEEPROM(false);
#else
            SETTINGS_InitEEPROM();
#endif
    }

    SendReply(Port, &Reply, sizeof(Reply));
}

#ifdef ENABLE_EXTRA_UART_CMD
// read RSSI
static void CMD_0527(uint32_t Port)
{
    REPLY_0527_t Reply;

    Reply.Header.ID             = 0x0528;
    Reply.Header.Size           = sizeof(Reply.Data);
    Reply.Data.RSSI             = BK4819_ReadRegister(BK4819_REG_67) & 0x01FF;
    Reply.Data.ExNoiseIndicator = BK4819_ReadRegister(BK4819_REG_65) & 0x007F;
    Reply.Data.GlitchIndicator  = BK4819_ReadRegister(BK4819_REG_63);

    SendReply(Port, &Reply, sizeof(Reply));
}

// read ADC
static void CMD_0529(uint32_t Port)
{
    REPLY_0529_t Reply;

    Reply.Header.ID   = 0x52A;
    Reply.Header.Size = sizeof(Reply.Data);

    // Original doesn't actually send current!
    BOARD_ADC_GetBatteryInfo(&Reply.Data.Voltage, &Reply.Data.Current);

    SendReply(Port, &Reply, sizeof(Reply));
}

#ifndef ENABLE_FEAT_F4HWN
static void CMD_052D(uint32_t Port, const uint8_t *pBuffer)
{
    const CMD_052D_t *pCmd = (const CMD_052D_t *)pBuffer;
    REPLY_052D_t      Reply;
    bool              bIsLocked;

    #ifdef ENABLE_FMRADIO_EMBEDDED
        gFmRadioCountdown_500ms = fm_radio_countdown_500ms;
    #endif
    Reply.Header.ID   = 0x052E;
    Reply.Header.Size = sizeof(Reply.Data);

    bIsLocked = bHasCustomAesKey;

    if (!bIsLocked)
        bIsLocked = IsBadChallenge(gCustomAesKey, gChallenge, pCmd->Response);

    if (!bIsLocked)
    {
        bIsLocked = IsBadChallenge(gDefaultAesKey, gChallenge, pCmd->Response);
        if (bIsLocked)
            gTryCount++;
    }

    if (gTryCount < 3)
    {
        if (!bIsLocked)
            gTryCount = 0;
    }
    else
    {
        gTryCount = 3;
        bIsLocked = true;
    }
    
    gIsLocked            = bIsLocked;
    Reply.Data.bIsLocked = bIsLocked;
    Reply.Data.Padding[0] = Reply.Data.Padding[1] = Reply.Data.Padding[2] = 0;

    SendReply(Port, &Reply, sizeof(Reply));
}
#endif

// session init, sends back version info and state
// timestamp is a session id really
// this command also disables dual watch, crossband, 
// DTMF side tones, freq reverse, PTT ID, DTMF decoding, frequency offset
// exits power save, sets main VFO to upper,
static void CMD_052F(uint32_t Port, const uint8_t *pBuffer)
{
    const CMD_052F_t *pCmd = (const CMD_052F_t *)pBuffer;

    gEeprom.DUAL_WATCH                               = DUAL_WATCH_OFF;
    gEeprom.CROSS_BAND_RX_TX                         = CROSS_BAND_OFF;
    gEeprom.RX_VFO                                   = 0;
    gEeprom.DTMF_SIDE_TONE                           = false;
    gEeprom.VfoInfo[0].FrequencyReverse              = false;
    gEeprom.VfoInfo[0].pRX                           = &gEeprom.VfoInfo[0].freq_config_RX;
    gEeprom.VfoInfo[0].pTX                           = &gEeprom.VfoInfo[0].freq_config_TX;
    gEeprom.VfoInfo[0].TX_OFFSET_FREQUENCY_DIRECTION = TX_OFFSET_FREQUENCY_DIRECTION_OFF;
    gEeprom.VfoInfo[0].DTMF_PTT_ID_TX_MODE           = PTT_ID_OFF;
#ifdef ENABLE_DTMF_CALLING
    gEeprom.VfoInfo[0].DTMF_DECODING_ENABLE          = false;
#endif

    #ifdef ENABLE_NOAA
        gIsNoaaMode = false;
    #endif

    if (gCurrentFunction == FUNCTION_POWER_SAVE)
        FUNCTION_Select(FUNCTION_FOREGROUND);

    gSerialConfigCountDown_500ms = 12; // 6 sec

    if(0) {}
#if defined(ENABLE_UART)
    else if (Port == UART_PORT_UART)
    {
        UART_Timestamp = pCmd->Timestamp;
    }
#endif
#if defined(ENABLE_USB)
    else if (Port == UART_PORT_VCP)
    {
        VCP_Timestamp = pCmd->Timestamp;
    }
#endif

    // Backlight left untouched: a serial session is neutral, so the normal BLTime
    // inactivity countdown keeps running from the last keypress (no forced turn-off).

    SendVersion(Port);
}
#endif

#ifdef ENABLE_UART_RW_BK_REGS
static void CMD_0601_ReadBK4819Reg(uint32_t Port, const uint8_t *pBuffer)
{
    typedef struct  __attribute__((__packed__)) {
        Header_t header;
        uint8_t reg;
    } CMD_0601_t;

    CMD_0601_t *cmd = (CMD_0601_t*) pBuffer;

    /* FIX(KEEPALIVE): 0x0601/0x0602 以前都不续这个计数器，于是
     * doppler.c 里的 gone = !SerialConfigInProgress() 会在 6 s 后把手机判成
     * "掉线"、自动交还控制权 —— 老式"只发 0x0602 当心跳"的控制方式就这样被
     * 判死，而主机那边看着命令全都回得对。心跳算数，这里续上。 */
    gSerialConfigCountDown_500ms = 12; // 6 sec

    struct __attribute__((__packed__)) {
        Header_t header;
        struct __attribute__((__packed__)) {
            uint8_t reg;
            uint16_t value;
        } data;
    } reply;

    /* FIX: BK4819 的寄存器地址只有 7 位。以前不看地址就往下发 SPI，也不看
     * 帧长 —— Size=0 时 cmd->reg 读到的是上一帧的残留字节，随手一个
     * 0x0601 就能把芯片点到随机寄存器上（App 侧只是拿来看 RSSI 的）。 */
    if (cmd->reg > 0x7Fu)
        return;

    /* FIX(ID): 这条以前回包 ID 写的是 0x0601（等于请求 ID），而整套 UART 的
     * 约定是"回包 ID = 请求 ID + 1"（0x076A→0x076B、0x076C→0x076D……）。
     * 按约定等回包的主机、脚本一律超时，只有照着源码抄 ID 的人能通 —— 实测
     * 就踩过一次。统一成 0x0602。上游原厂 PC 工具若仍按 0x0601 匹配，需要
     * 同步改一行；App 侧不使用这条命令。 */
    reply.header.ID = 0x0602;
    reply.header.Size = sizeof(reply.data);
    reply.data.reg = cmd->reg;
    reply.data.value = BK4819_ReadRegister(cmd->reg);
    SendReply(Port, &reply, sizeof(reply));
}

static void CMD_0602_WriteBK4819Reg(const uint8_t *pBuffer)
{
    typedef struct __attribute__((__packed__)) {
        Header_t header;
        uint8_t reg;
        uint16_t value;
    } CMD_0602_t;

    CMD_0602_t *cmd = (CMD_0602_t*) pBuffer;

    /* FIX(KEEPALIVE): 同 0x0601 —— 写寄存器也算心跳。 */
    gSerialConfigCountDown_500ms = 12; // 6 sec

    /* FIX: 同 0x0601 —— 地址越界直接丢，别把 0x7F 以上的地址发上 SPI。 */
    if (cmd->reg > 0x7Fu)
        return;

    /* REG_3B 是 26 MHz 晶振的刻度，由多普勒页的校准记录独占
     * （DPH_ApplyXtalTrim 按 DPH_PPM_MAX 钳在 ±400 步）。放这条命令写它，
     * 等于给校准 ppm 开了一个后门：App 随手写一次，校准就静默失效，
     * 而页面上仍然显示那个 ppm。所以这里直接拒掉，心跳照收 —— 拒绝写寄存器
     * 不该让 App 的"拔线看门狗"误判成串口死了。 */
    if (cmd->reg == BK4819_REG_3B)
    {
        DOPPLER_ExtHeartbeat();
        return;
    }

    BK4819_WriteRegister(cmd->reg, cmd->value);
    DOPPLER_ExtHeartbeat();   /* a retune from the App is also its keep-alive */
}
#endif

bool UART_IsCommandAvailable(uint32_t Port)
{
    uint16_t Index;
    uint16_t TailIndex;
    uint16_t Size;
    uint16_t Crc;
    uint16_t CommandLength;
    uint16_t DmaLength;
    uint8_t *ReadBuf;
    uint16_t ReadBufSize;
    uint16_t *pReadPointer;
    UART_Command_t *pUART_Command;

    if(0){}
#if defined(ENABLE_UART)
    else if (Port == UART_PORT_UART)
    {
        DmaLength = sizeof(UART_DMA_Buffer) - LL_DMA_GetDataLength(DMA1, DMA_CHANNEL);
        ReadBuf = UART_DMA_Buffer;
        ReadBufSize = sizeof(UART_DMA_Buffer);
        pReadPointer = &gUART_WriteIndex;
        pUART_Command = &UART_Command;
    }
#endif
#if defined(ENABLE_USB)
    else if (Port == UART_PORT_VCP)
    {
        DmaLength = VCP_RxBufPointer;
        ReadBuf = VCP_RxBuf;
        ReadBufSize = sizeof(VCP_RxBuf);
        pReadPointer = &VCP_ReadIndex;
        pUART_Command = &VCP_Command;
    }
#endif
    else
    {
        return false;
    }

    // Limit iterations to prevent long loops when buffer is full of non-command data
    uint16_t maxIterations = ReadBufSize + 1;

    while (maxIterations--)
    {
        if ((*pReadPointer) == DmaLength)
            return false;

        // Find 0xAB with iteration limit
        uint16_t searchLimit = ReadBufSize;
        while ((*pReadPointer) != DmaLength && ReadBuf[*pReadPointer] != 0xABU && searchLimit--)
            *pReadPointer = DMA_INDEX((*pReadPointer), 1, ReadBufSize);

        if (searchLimit == 0)
        {
            // Too many bytes without finding 0xAB - sync to current position and exit
            *pReadPointer = DmaLength;
            return false;
        }

        if ((*pReadPointer) == DmaLength)
            return false;

        if ((*pReadPointer) < DmaLength)
            CommandLength = DmaLength - (*pReadPointer);
        else
            CommandLength = (DmaLength + ReadBufSize) - (*pReadPointer);

        if (CommandLength < 8)
            return 0;

        if (ReadBuf[DMA_INDEX(*pReadPointer, 1, ReadBufSize)] == 0xCD)
            break;

        *pReadPointer = DMA_INDEX(*pReadPointer, 1, ReadBufSize);
    }

    if (maxIterations == 0)
    {
        // Safety: too many outer loop iterations
        *pReadPointer = DmaLength;
        return false;
    }

    Index = DMA_INDEX(*pReadPointer, 2, ReadBufSize);
    Size  = (ReadBuf[DMA_INDEX(Index, 1, ReadBufSize)] << 8) | ReadBuf[Index];

    if ((Size + 8u) > ReadBufSize)
    {
        *pReadPointer = DmaLength;
        return false;
    }

    if (CommandLength < (Size + 8))
        return false;

    Index     = DMA_INDEX(Index, 2, ReadBufSize);
    TailIndex = DMA_INDEX(Index, Size + 2, ReadBufSize);

    if (ReadBuf[TailIndex] != 0xDC || ReadBuf[DMA_INDEX(TailIndex, 1, ReadBufSize)] != 0xBA)
    {
        *pReadPointer = DmaLength;
        return false;
    }

    if (TailIndex < Index)
    {
        const uint16_t ChunkSize = ReadBufSize - Index;
        memcpy(pUART_Command->Buffer, ReadBuf + Index, ChunkSize);
        memcpy(pUART_Command->Buffer + ChunkSize, ReadBuf, TailIndex);
    }
    else
        memcpy(pUART_Command->Buffer, ReadBuf + Index, TailIndex - Index);

    TailIndex = DMA_INDEX(TailIndex, 2, ReadBufSize);
    if (TailIndex < (*pReadPointer))
    {
        memset(ReadBuf + (*pReadPointer), 0, ReadBufSize - (*pReadPointer));
        memset(ReadBuf, 0, TailIndex);
    }
    else
        memset(ReadBuf + (*pReadPointer), 0, TailIndex - (*pReadPointer));

    *pReadPointer = TailIndex;

    /* --
    if (pUART_Command->Header.ID == 0x0514)
        bIsEncrypted = false;

    if (pUART_Command->Header.ID == 0x6902)
        bIsEncrypted = true;
    -- */

    if (bIsEncrypted)
    {
        unsigned int i;
        for (i = 0; i < (Size + 2u); i++)
            pUART_Command->Buffer[i] ^= Obfuscation[i % 16];
    }

    Crc = pUART_Command->Buffer[Size] | (pUART_Command->Buffer[Size + 1] << 8);

    return Size >= sizeof(Header_t) &&
           pUART_Command->Header.Size <= Size - sizeof(Header_t) &&
           CRC_Calculate(pUART_Command->Buffer, Size) == Crc;
}

#ifdef ENABLE_FEAT_F4HWN_MULTIBOOT
/* Timestamp latched by the device-info handshake (0x0514) for this port. Slot
 * writes/erases require it to match, like the EEPROM write command (CMD_051D). */
static uint32_t mb_port_timestamp(uint32_t Port)
{
#if defined(ENABLE_UART)
    if (Port == UART_PORT_UART)
        return UART_Timestamp;
#endif
#if defined(ENABLE_USB)
    if (Port == UART_PORT_VCP)
        return VCP_Timestamp;
#endif
    (void)Port;
    return 0;
}
#endif

void UART_HandleCommand(uint32_t Port)
{
    UART_Command_t *pUART_Command;

    if (0) {}
#if defined(ENABLE_UART)
    else if (Port == UART_PORT_UART)
    {
        pUART_Command = &UART_Command;
    }
#endif
#if defined(ENABLE_USB)
    else if (Port == UART_PORT_VCP)
    {
        pUART_Command = &VCP_Command;
    }
#endif
    else
    {
        return;
    }

    switch (pUART_Command->Header.ID)
    {
#ifdef ENABLE_AIRCOPY_UART
        case UART_CMD_AIRCOPY:
        {
            const uint8_t words = pUART_Command->Data[0];
            const uint16_t payloadSize = (uint16_t)(2u + words * sizeof(uint16_t));

            if (Port == UART_PORT_UART &&
                words > 0u && words <= AIRCOPY_FRAME_WORDS_MAX &&
                pUART_Command->Header.Size == payloadSize)
            {
                AIRCOPY_StoreUartPacket(&pUART_Command->Data[2], words);
            }
            break;
        }
#endif

        case 0x0514:
            CMD_0514(Port, pUART_Command->Buffer);
            break;

        case 0x051B:
            CMD_051B(Port, pUART_Command->Buffer);
            break;

        case 0x051D:
            CMD_051D(Port, pUART_Command->Buffer);
            break;

        case 0x051F:    // Not implementing non-authentic command
            break;

        case 0x0521:    // Not implementing non-authentic command
            break;

#ifdef ENABLE_EXTRA_UART_CMD
        case 0x0527:
            CMD_0527(Port);
            break;

        case 0x0529:
            CMD_0529(Port);
            break;

        #ifndef ENABLE_FEAT_F4HWN
            case 0x052D:
                CMD_052D(Port, pUART_Command->Buffer);
                break;
        #endif

        case 0x052F:
            CMD_052F(Port, pUART_Command->Buffer);
            break;
#endif

        case 0x05DD: // reset
            #if defined(ENABLE_OVERLAY)
                overlay_FLASH_RebootToBootloader();
            #else
                NVIC_SystemReset();
            #endif
            break;

        // ---- DevLoop（dsh-devloop）：设备闭环验收用的两条命令 ----
        case 0x0741: // 整屏回传：回 0x0741 + 903 字节（7 页 × (页号 + 128)）
            DevLoop_DumpScreen(Port);
            break;

        case 0x0742: // 按键注入：Data[0] 键码，Data[1..2] 按住 ms，回 0x0743
            DevLoop_InjectKey(Port, pUART_Command->Data, pUART_Command->Header.Size);
            break;

#ifdef ENABLE_FEAT_F4HWN_MULTIBOOT
        // ---- M4 slot management ("Firmware Slots") ------------------------
        case 0x0720: // slot info: read the 64-byte header only (fast, no CRC)
        {
            if (pUART_Command->Header.Size < 1u) break;   // needs Data[0] (slot)
            uint8_t slot = pUART_Command->Data[0];
            mb_slot_header_t hdr;
            memset(&hdr, 0, sizeof(hdr));
            uint8_t status = MB_SlotInfo(slot, &hdr);
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Slot;
                uint8_t  Status;
                uint8_t  Hdr[sizeof(mb_slot_header_t)];
            } Reply;
            Reply.Header.ID   = 0x0721;
            Reply.Header.Size = 2 + sizeof(mb_slot_header_t);
            Reply.Slot        = slot;
            Reply.Status      = status;
            memcpy(Reply.Hdr, &hdr, sizeof(hdr));
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }

        case 0x0722: // slot erase: wipe the whole 128 KiB slot region
        {
            if (pUART_Command->Header.Size < 6u) break;   // needs Data[0] slot + Data[2..5] timestamp
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint8_t  slot = pUART_Command->Data[0];
            uint32_t ts   = (uint32_t)pUART_Command->Data[2]
                          | ((uint32_t)pUART_Command->Data[3] << 8)
                          | ((uint32_t)pUART_Command->Data[4] << 16)
                          | ((uint32_t)pUART_Command->Data[5] << 24);
            uint8_t status = (ts != mb_port_timestamp(Port))
                           ? MB_ERR_AUTH : MB_SlotErase(slot);
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Slot;
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0723;
            Reply.Header.Size = 2;
            Reply.Slot        = slot;
            Reply.Status      = status;
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }

        case 0x0724: // slot write: program bytes at slot+offset (slot pre-erased)
        {
            if (pUART_Command->Header.Size < 12u)
                break;
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint8_t  slot   = pUART_Command->Data[0];
            uint32_t offset = (uint32_t)pUART_Command->Data[2]
                            | ((uint32_t)pUART_Command->Data[3] << 8)
                            | ((uint32_t)pUART_Command->Data[4] << 16)
                            | ((uint32_t)pUART_Command->Data[5] << 24);
            uint16_t len    = (uint16_t)(pUART_Command->Data[6]
                            | ((uint16_t)pUART_Command->Data[7] << 8));
            uint32_t ts     = (uint32_t)pUART_Command->Data[8]
                            | ((uint32_t)pUART_Command->Data[9] << 8)
                            | ((uint32_t)pUART_Command->Data[10] << 16)
                            | ((uint32_t)pUART_Command->Data[11] << 24);
            uint8_t status;
            if (ts != mb_port_timestamp(Port))
                status = MB_ERR_AUTH;
            else if (len > pUART_Command->Header.Size - 12u)
                status = MB_ERR_SIZE;
            else
                status = MB_SlotWrite(slot, offset, &pUART_Command->Data[12], len);
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Slot;
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0725;
            Reply.Header.Size = 2;
            Reply.Slot        = slot;
            Reply.Status      = status;
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }

        case 0x0726: // slot validate: full image CRC-32, no reflash
        {
            if (pUART_Command->Header.Size < 1u) break;   // needs Data[0] (slot)
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint8_t  slot = pUART_Command->Data[0];
            uint32_t crc  = 0;
            uint8_t  status = MB_ValidateSlot(slot, NULL, &crc);
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Crc32;   // offset 4: 4-byte aligned, no unaligned store
                uint8_t  Slot;
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0727;
            Reply.Header.Size = 6;
            Reply.Crc32       = crc;
            Reply.Slot        = slot;
            Reply.Status      = status;
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }

        case 0x0728: // config reset: wipe the 64 KiB of a config bank (1..4)
        {
            if (pUART_Command->Header.Size < 6u) break;   // needs Data[0] bank + Data[2..5] timestamp
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint8_t  bank = pUART_Command->Data[0];
            uint32_t ts   = (uint32_t)pUART_Command->Data[2]
                          | ((uint32_t)pUART_Command->Data[3] << 8)
                          | ((uint32_t)pUART_Command->Data[4] << 16)
                          | ((uint32_t)pUART_Command->Data[5] << 24);
            uint8_t status = (ts != mb_port_timestamp(Port))
                           ? MB_ERR_AUTH : MB_BankErase(bank);
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Bank;   // echoes the erased bank (same wire layout as slot replies)
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0729;
            Reply.Header.Size = 2;
            Reply.Bank        = bank;
            Reply.Status      = status;
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }

#ifdef ENABLE_FEAT_F4HWN_EXT_FLASH_RW
        // ---- full external-flash dump / restore (host: UV Studio) ----------
        // Raw access by physical address, bypassing the config-bank mapping;
        // all four commands are timestamp-authenticated like the slot ops.
        // Restore flow: erase each unprotected 4 KiB sector (0x073A), then
        // program it in chunks (0x073C). The calibration sector is rejected.
        case 0x0738: // read raw external flash by physical address (full-chip dump)
        {
            if (pUART_Command->Header.Size != 10u) break; // addr(4) + len(2) + timestamp(4)
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint32_t addr = (uint32_t)pUART_Command->Data[0]
                          | ((uint32_t)pUART_Command->Data[1] << 8)
                          | ((uint32_t)pUART_Command->Data[2] << 16)
                          | ((uint32_t)pUART_Command->Data[3] << 24);
            uint16_t len  = (uint16_t)(pUART_Command->Data[4]
                          | ((uint16_t)pUART_Command->Data[5] << 8));
            uint32_t ts   = (uint32_t)pUART_Command->Data[6]
                          | ((uint32_t)pUART_Command->Data[7] << 8)
                          | ((uint32_t)pUART_Command->Data[8] << 16)
                          | ((uint32_t)pUART_Command->Data[9] << 24);
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Address;   // echoes the requested physical address
                uint16_t Size;      // bytes returned (0 on error)
                uint8_t  Status;    // MB_OK or an MB_ERR_* code
                uint8_t  Data[PY25Q16_RAW_CHUNK_SIZE]; // capped to fit MAX_REPLY_SIZE
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            uint8_t status;
            if (ts != mb_port_timestamp(Port))
                status = MB_ERR_AUTH;
            else if (len == 0u || len > sizeof(Reply.Data))
                status = MB_ERR_SIZE;
            else if (addr > PY25Q16_TOTAL_SIZE || len > PY25Q16_TOTAL_SIZE - addr)
                status = MB_ERR_SIZE;
            else
            {
                PY25Q16_ReadBufferPhysical(addr, Reply.Data, len);
                status = MB_OK;
            }
            Reply.Header.ID   = 0x0739;
            Reply.Address     = addr;
            Reply.Size        = (status == MB_OK) ? len : 0;
            Reply.Status      = status;
            Reply.Header.Size = 7 + Reply.Size;          // Address(4)+Size(2)+Status(1)+Data
            SendReply(Port, &Reply, 11 + Reply.Size);    // + Header(4)
            break;
        }

        case 0x073A: // erase one 4 KiB external-flash sector by physical address
        {
            if (pUART_Command->Header.Size != 8u) break; // addr(4) + timestamp(4)
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint32_t addr = (uint32_t)pUART_Command->Data[0]
                          | ((uint32_t)pUART_Command->Data[1] << 8)
                          | ((uint32_t)pUART_Command->Data[2] << 16)
                          | ((uint32_t)pUART_Command->Data[3] << 24);
            uint32_t ts   = (uint32_t)pUART_Command->Data[4]
                          | ((uint32_t)pUART_Command->Data[5] << 8)
                          | ((uint32_t)pUART_Command->Data[6] << 16)
                          | ((uint32_t)pUART_Command->Data[7] << 24);
            uint8_t status;
            if (ts != mb_port_timestamp(Port))
                status = MB_ERR_AUTH;
            else if (addr >= PY25Q16_TOTAL_SIZE ||
                     (addr % PY25Q16_SECTOR_SIZE) != 0u)
                status = MB_ERR_SIZE;
            else if (addr == PY25Q16_CALIBRATION_SECTOR_BASE)
                status = MB_ERR_PROTECTED; // device-specific data is never restorable
            else
            {
                /* FIX(DATA-TRUTH): 擦除失败（芯片一直忙）以前一律报 MB_OK，
                 * PC 工具据此认为扇区已空、接着写整块 —— 写进去的就是新旧
                 * 混合的垃圾。MB_ERR_SPI 的既有语义就是"外部 flash 超时"。 */
                status = PY25Q16_SectorErasePhysical(addr) ? MB_OK : MB_ERR_SPI;
            }
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Address;   // echoes the requested physical address
                uint8_t  Status;    // MB_OK or an MB_ERR_* code
            } Reply;
            Reply.Header.ID   = 0x073B;
            Reply.Address     = addr;
            Reply.Status      = status;
            Reply.Header.Size = 5;                 // Address(4)+Status(1)
            SendReply(Port, &Reply, 9);            // + Header(4)
            break;
        }

        case 0x073C: // program bytes into external flash by physical address (sector pre-erased)
        {
            if (pUART_Command->Header.Size < 10u) break;  // fixed fields + data
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint32_t addr = (uint32_t)pUART_Command->Data[0]
                          | ((uint32_t)pUART_Command->Data[1] << 8)
                          | ((uint32_t)pUART_Command->Data[2] << 16)
                          | ((uint32_t)pUART_Command->Data[3] << 24);
            uint16_t len  = (uint16_t)(pUART_Command->Data[4]
                          | ((uint16_t)pUART_Command->Data[5] << 8));
            uint32_t ts   = (uint32_t)pUART_Command->Data[6]
                          | ((uint32_t)pUART_Command->Data[7] << 8)
                          | ((uint32_t)pUART_Command->Data[8] << 16)
                          | ((uint32_t)pUART_Command->Data[9] << 24);
            uint8_t status;
            if (ts != mb_port_timestamp(Port))
                status = MB_ERR_AUTH;
            else if (len == 0u || len > PY25Q16_RAW_CHUNK_SIZE ||
                     len != pUART_Command->Header.Size - 10u)
                status = MB_ERR_SIZE;
            else if (addr > PY25Q16_TOTAL_SIZE || len > PY25Q16_TOTAL_SIZE - addr)
                status = MB_ERR_SIZE;
            else if (addr < PY25Q16_CALIBRATION_SECTOR_BASE + PY25Q16_SECTOR_SIZE &&
                     addr + len > PY25Q16_CALIBRATION_SECTOR_BASE)
                status = MB_ERR_PROTECTED; // device-specific data is never restorable
            else
            {
                /* FIX(DATA-TRUTH): 同理，写失败不再报 MB_OK。range CRC32
                 * （0x073E）仍是最终关；这里只是不把失败提前说成成功。 */
                status = PY25Q16_WriteBufferPhysical(addr, &pUART_Command->Data[10], len)
                       ? MB_OK : MB_ERR_SPI;
            }
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Address;   // echoes the requested physical address
                uint16_t Size;      // bytes written (0 on error)
                uint8_t  Status;    // MB_OK or an MB_ERR_* code
            } Reply;
            Reply.Header.ID   = 0x073D;
            Reply.Address     = addr;
            Reply.Size        = (status == MB_OK) ? len : 0;
            Reply.Status      = status;
            Reply.Header.Size = 7;                 // Address(4)+Size(2)+Status(1)
            SendReply(Port, &Reply, 11);           // + Header(4)
            break;
        }

        case 0x073E: // CRC-32 of a physical external-flash range
        {
            if (pUART_Command->Header.Size != 12u) break; // addr(4) + len(4) + timestamp(4)
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint32_t addr = (uint32_t)pUART_Command->Data[0]
                          | ((uint32_t)pUART_Command->Data[1] << 8)
                          | ((uint32_t)pUART_Command->Data[2] << 16)
                          | ((uint32_t)pUART_Command->Data[3] << 24);
            uint32_t len  = (uint32_t)pUART_Command->Data[4]
                          | ((uint32_t)pUART_Command->Data[5] << 8)
                          | ((uint32_t)pUART_Command->Data[6] << 16)
                          | ((uint32_t)pUART_Command->Data[7] << 24);
            uint32_t ts   = (uint32_t)pUART_Command->Data[8]
                          | ((uint32_t)pUART_Command->Data[9] << 8)
                          | ((uint32_t)pUART_Command->Data[10] << 16)
                          | ((uint32_t)pUART_Command->Data[11] << 24);
            uint32_t crc = 0;
            uint8_t status;
            if (ts != mb_port_timestamp(Port))
                status = MB_ERR_AUTH;
            else if (len == 0u || len > PY25Q16_SECTOR_SIZE)
                status = MB_ERR_SIZE;
            else
                status = MB_ExternalFlashCrc32(addr, len, &crc);
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Address;   // echoes the requested physical address
                uint32_t Size;      // bytes covered by the CRC
                uint32_t Crc32;     // zlib-compatible CRC-32
                uint8_t  Status;    // MB_OK or an MB_ERR_* code
            } Reply;
            Reply.Header.ID   = 0x073F;
            Reply.Address     = addr;
            Reply.Size        = (status == MB_OK) ? len : 0;
            Reply.Crc32       = (status == MB_OK) ? crc : 0;
            Reply.Status      = status;
            Reply.Header.Size = 13;                // Address(4)+Size(4)+CRC32(4)+Status(1)
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }
#endif // ENABLE_FEAT_F4HWN_EXT_FLASH_RW
#endif

#ifdef ENABLE_FEAT_F4HWN_DOPPLER
        // ---- Doppler pass-table transfer (0x074x) -------------------------
        // Bounded to DPH_BASE_ADDR .. +DPH_REGION_SIZE, so a bad address can
        // never reach the calibration sector, a firmware slot or an app slot.
        case 0x0760: // erase one 4 KiB sector of the Doppler table region
        {
            if (pUART_Command->Header.Size != 4u) break;   // addr(4)
            gSerialConfigCountDown_500ms = 12;
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint32_t addr = (uint32_t)pUART_Command->Data[0]
                          | ((uint32_t)pUART_Command->Data[1] << 8)
                          | ((uint32_t)pUART_Command->Data[2] << 16)
                          | ((uint32_t)pUART_Command->Data[3] << 24);
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Address;
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0761;
            Reply.Address     = addr;
            Reply.Status      = DPH_TableErase(addr);
            Reply.Header.Size = 5;
            SendReply(Port, &Reply, 9);

            /* 表头扇区被擦掉 = 整张表没了：让 RAM 里的视图跟着失效，
             * 别继续拿旧条目算过境、也别在屏幕上装作还有表。 */
            if (Reply.Status == 0u)   /* 0 = DPH_TBL_OK: 擦除任意合法表区扇区先置空 RAM 视图 */
                DOPPLER_ReloadTable();
            break;
        }

        case 0x0762: // program bytes into the Doppler table region
        {
            if (pUART_Command->Header.Size < 6u) break;    // addr(4) + len(2) + data
            gSerialConfigCountDown_500ms = 12;
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint32_t addr = (uint32_t)pUART_Command->Data[0]
                          | ((uint32_t)pUART_Command->Data[1] << 8)
                          | ((uint32_t)pUART_Command->Data[2] << 16)
                          | ((uint32_t)pUART_Command->Data[3] << 24);
            uint16_t len  = (uint16_t)(pUART_Command->Data[4]
                          | ((uint16_t)pUART_Command->Data[5] << 8));
            uint8_t  status = 1u;
            if (len != 0u && len <= PY25Q16_RAW_CHUNK_SIZE &&
                len == (uint16_t)(pUART_Command->Header.Size - 6u))
            {
                status = DPH_TableWrite(addr, &pUART_Command->Data[6], len);
            }
            else
            {
                status = 1u; /* 长度/长度字段自相矛盾：调用方的错，别报成硬件错 */
            }
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Address;
                uint16_t Size;
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0763;
            Reply.Address     = addr;
            Reply.Size        = (status == 0u) ? len : 0u;
            Reply.Status      = status;
            Reply.Header.Size = 7;
            SendReply(Port, &Reply, 11);

            /* FIX(RELOAD): 表头固定在最后写（PC 侧 _writer 就是这个顺序），
             * 所以这一帧成功就等于"整张表换完了"。以前这里什么都不做，
             * DPH_LoadHeader() 只在 DPH_Enter() 里调 —— 主机回读校验全对，
             * 屏幕上还是进页面那一刻的旧表，必须退页再进才更新。
             * 现在当场重读表头和条目，屏幕立刻反映新表。 */
            if (status == 0u && addr == DPH_BASE_ADDR)   /* 0 = DPH_TBL_OK */
                DOPPLER_ReloadTable();
            break;
        }

        case 0x0764: // read back a range of the Doppler table region
        {
            if (pUART_Command->Header.Size != 6u) break;   // addr(4) + len(2)
            gSerialConfigCountDown_500ms = 12;
            /* FIX(F-P3-17): 读命令原来也置 gSerialFlashCountDown_500ms = 12，
             * 而 PC 工具是逐块连续读整张表 —— 每块都续一次 6 s，于是"读一下
             * 表"的整段时间里发射被一直锁着，PTT 按下去只听到拒绝音。
             * 读不改 flash，不需要锁发射。 */
            uint32_t addr = (uint32_t)pUART_Command->Data[0]
                          | ((uint32_t)pUART_Command->Data[1] << 8)
                          | ((uint32_t)pUART_Command->Data[2] << 16)
                          | ((uint32_t)pUART_Command->Data[3] << 24);
            uint16_t len  = (uint16_t)(pUART_Command->Data[4]
                          | ((uint16_t)pUART_Command->Data[5] << 8));
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Address;
                uint16_t Size;
                uint8_t  Status;
                uint8_t  Data[PY25Q16_RAW_CHUNK_SIZE];
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            uint8_t status = 1u;
            if (len != 0u && len <= PY25Q16_RAW_CHUNK_SIZE &&
                DPH_TableRangeOk(addr, len))
            {
                status = DPH_TableRead(addr, Reply.Data, len);
            }
            Reply.Header.ID   = 0x0765;
            Reply.Address     = addr;
            Reply.Size        = (status == 0u) ? len : 0u;
            Reply.Status      = status;
            Reply.Header.Size = (uint16_t)(7u + Reply.Size);
            SendReply(Port, &Reply, (uint16_t)(11u + Reply.Size));
            break;
        }
        case 0x0768:   // 外部控频开关：1 = App 接管频率字，0 = 交还固件
        {
            /* FIX(SIZE-FLOOR): Size=0 是合法帧（CRC 照样算得对），以前
             * `(Size >= 1) ? Data[0] : 0` 会把上一帧残留的字节吞成 0 —— 一个
             * 坏帧就能让电台上交还控制权。长度不够时现在一个状态都不动，
             * 照常回 0x0769，让主机自己看见 State 没变。 */
            if (pUART_Command->Header.Size < 1u)
            {
                struct __attribute__((packed)) {
                    Header_t Header;
                    uint8_t  State;
                } Bad;
                memset(&Bad, 0, sizeof(Bad));
                Bad.Header.ID   = 0x0769;
                Bad.Header.Size = 1u;
                Bad.State       = DOPPLER_ExtState();
                SendReply(Port, &Bad, 5u);
                break;
            }

            uint8_t Mode = pUART_Command->Data[0];
            gSerialConfigCountDown_500ms = 12;
            DOPPLER_SetExtControl(Mode != 0u);
            /* 回一帧状态：以前这条命令是单向的，App 只能假设"我发了就等于电台收到了"，
             * 刷没刷新固件、认没认接管，两边都看不出来。 */
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  State;
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            Reply.Header.ID   = 0x0769;
            Reply.Header.Size = 1u;
            Reply.State       = DOPPLER_ExtState();
            SendReply(Port, &Reply, 5u);
            break;
        }

        case 0x076C:   // 第二套逻辑：手机推一整帧显示 + 频率数据
        {
            /* FIX(坏帧不算心跳): DOPPLER_ExtPush 自己在 doppler.c 里按
             * len < 21 丢帧，可这里照旧续串口倒计时、照旧回 0x076D。
             * 于是主机每 200 ms 收到一次"成功"，而 ext_frame_tick 从没被
             * 那帧更新过 —— 5 s 帧静默判死照样跑，电台自己交还控制权，
             * 屏幕上还挂着最后一帧的数字。短帧不是心跳，别替它作保。
             *
             * 回包照常发（0x076C 的约定是必回 0x076D，App 的 ask() 靠回显
             * 判链路活着），但 State 里一个位都不动，主机当场能看出
             * "这帧没被采纳"。续心跳与不续，正是它和上一帧唯一的区别。
             *
             * Header.Size 是 uint16 而 ExtPush 收 uint8：>255 一并拒掉，
             * 别让强转把长帧静默截成短帧。 */
            if (pUART_Command->Header.Size >= 21u &&
                pUART_Command->Header.Size <= 255u)
            {
                gSerialConfigCountDown_500ms = 12;
                DOPPLER_ExtPush(pUART_Command->Data, (uint8_t)pUART_Command->Header.Size);
            }

            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  State;
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            Reply.Header.ID   = 0x076D;
            Reply.Header.Size = 1u;
            Reply.State       = DOPPLER_ExtState();
            SendReply(Port, &Reply, 5u);
            break;
        }

        case 0x076E:   // 第二套逻辑页开关：1 = 允许电台切到手机推送页，0 = 关掉
        {
            /* FIX(SIZE-FLOOR): 同 0x0768 —— 长度不够就别拿残留字节当 Mode。 */
            if (pUART_Command->Header.Size < 1u)
            {
                struct __attribute__((packed)) {
                    Header_t Header;
                    uint8_t  State;
                } Bad;
                memset(&Bad, 0, sizeof(Bad));
                Bad.Header.ID   = 0x076F;
                Bad.Header.Size = 1u;
                Bad.State       = DOPPLER_ExtState();
                SendReply(Port, &Bad, 5u);
                break;
            }

            uint8_t Mode = pUART_Command->Data[0];
            DOPPLER_ExtPageSet(Mode != 0u);
            gSerialConfigCountDown_500ms = 12;
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  State;
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            Reply.Header.ID   = 0x076F;
            Reply.Header.Size = 1u;
            Reply.State       = DOPPLER_ExtState();
            SendReply(Port, &Reply, 5u);
            break;
        }

        case 0x0770:   // 读回电台当前接收频率（单位 10 Hz，与 0x076C 推帧同单位）
        {
            /* 为什么单开一条命令而不是往 0x076B 里加字段：App 那头 fwInfo 的
             * expect 是 7，加长回包会让老 App 直接判"长度不合理"，而版本号
             * 只在 0x076B 里，两边对不上时没有退路。单开一条，老 App 不知道该
             * 命令就永远不发，新的发了拿不到回包也只是"不支持"，不影响连接。
             *
             * 用途只有一个：让人/工具**看一眼**此刻 VFO 实际是多少（调试、截图、
             * 事后对账）。**不要**拿它做"操作员手拧旋钮 → 让出控制权"这类判断：
             * 这个项目的频率只由手机给，接管期间下一帧 0x076C 就会把 VFO 重新
             * 写成手机要的值，没有"手调优先"这回事。 */
            gSerialConfigCountDown_500ms = 12;
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Rx10;
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            Reply.Header.ID   = 0x0771;
            Reply.Header.Size = 4u;
            /* FIX(UNIT): 以前这里是 Frequency / 10，回的是 100 Hz 单位，而 0x076C
             * 推帧和 0x076B 里的频率量一律是 10 Hz 单位 —— 同一个数差 10 倍：
             * 推 14580000 读回 1458000，谁拿它做"手调检测"都会立刻判错。
             * Frequency 本身就是 10 Hz 单位，直接给。 */
            Reply.Rx10        = gRxVfo->pRX->Frequency;
            SendReply(Port, &Reply, 8u);
            break;
        }

        case 0x0772:   // 读回固件标识 + 实际生效的校准 ppm（信息页/仓库自检用）
        {
            /* 为什么新开一条而不往 0x076B 加字段：App 那头 0x076B 的回包
             * expect 是 7 字节（Header 4 + Proto/State/Phase 3），加长会让
             * 老 App 直接判"长度不合理"，连连接都保不住。老 App 不知道
             * 0x0772，永远不发；新 App 发过来拿不到回包也只是"不支持"。
             * 与 0x0770 同一个套路，不需要动协议版本号。 */
            gSerialConfigCountDown_500ms = 12;
            struct __attribute__((packed)) {
                Header_t Header;
                char     Ver[8];      /* DPH_FW_TAG，NUL 补齐，不保证以 NUL 结尾 */
                int8_t   Ppm;         /* 真正写进 REG_3B 的那个 ppm（已钳位） */
                uint8_t  PpmMax;      /* DPH_PPM_MAX：App 按 |Ppm| == PpmMax 判是否被钳 */
                uint8_t  Proto;
                uint8_t  Phase;
            } Reply;
            const char *tag = DPH_FwTag();
            uint8_t     i;

            memset(&Reply, 0, sizeof(Reply));
            Reply.Header.ID   = 0x0773;
            Reply.Header.Size = 12u;

            for (i = 0u; i < 7u && tag[i] != '\0'; i++)
                Reply.Ver[i] = tag[i];

            Reply.Ppm    = (int8_t)DPH_PpmGet();
            Reply.PpmMax = (uint8_t)DPH_PPM_MAX;
            Reply.Proto  = DOPPLER_Proto();
            Reply.Phase  = (uint8_t)DPH_PhaseGet();
            SendReply(Port, &Reply, 16u);
            break;
        }

        case 0x0776:   // 一次性解锁表区里的"别人的扇区"（清地用，额度掉电清零）
        {
            /* 为什么需要这条：表区（0x162000..0x172000）在原厂镜像上正切在
             * A-law 语音包中间，DPH_TableErase 的防呆会判 FOREIGN 而拒擦 ——
             * 那是设计，用来保住别人的数据。可"主人自己决定在这里装表"这件事
             * 固件无从推断，只能由人来宣告。这条命令就是那个宣告：
             *
             *   发 0x0776 + Token(4) = "DPU1" → 借出 64 次擦除额度
             *   回 0x0777 + Token(4) + Credits(1)
             *
             * 设计上的三条自我约束：
             *   1. 额度在 RAM 里，掉电清零。下次上电重新问一遍，不搞"开一次
             *      永久畅通"——那等于把闸门删了。
             *   2. 令牌对不上就回 Credits=0，什么都不借。防的是串口噪声、误帧
             *      和"忘了自己发过什么"的旧工具，不是防人（能发 VCP 帧的人本来
             *      就能擦 flash，闸门保护的是数据不是权限）。
             *   3. 额度有限且按次扣：一个扇区一次，FOREIGN 判定照样逐扇区做。
             *      解锁之后万一表区里真混进了别的东西，也只影响它自己那几扇区。
             *
             * 老 App 永远不发这条；新工具发不通（老固件）时只当"不支持"，退回到
             * 手动 clear_table --yes 那条路，连接与接管都不受影响。 */
            uint32_t token = 0u;
            uint8_t  credits;

            if (pUART_Command->Header.Size >= 4u)
            {
                token  = (uint32_t)pUART_Command->Data[0];
                token |= (uint32_t)((uint32_t)pUART_Command->Data[1] << 8);
                token |= (uint32_t)((uint32_t)pUART_Command->Data[2] << 16);
                token |= (uint32_t)((uint32_t)pUART_Command->Data[3] << 24);
            }

            if (token == DPH_UNLOCK_TOKEN)
                DPH_UnlockRegion();

            credits = DPH_UnlockCredits();

            {
                gSerialFlashCountDown_500ms = 12;
                struct __attribute__((packed)) {
                    Header_t Header;
                    uint32_t Token;    /* 原样回显，PC 用它区分"令牌错"与"长度错" */
                    uint8_t  Credits;  /* 当前剩余额度，0 = 没解锁 */
                } Reply;
                memset(&Reply, 0, sizeof(Reply));
                Reply.Header.ID   = 0x0777;
                Reply.Header.Size = 5u;
                Reply.Token       = token;
                Reply.Credits     = credits;
                SendReply(Port, &Reply, 9u);
            }
            break;
        }

        case 0x0774:   // 设置接管期间的上行亚音（10 Hz 单位，0 = 关掉）
        {
            /* 手机推的 0x076C 帧里没有亚音字段，于是接管期间按 PTT 出去的是
             * 固件里残留的那一个：表里的 67.0 Hz 跟着上一颗星，或者干脆 OFF，
             * 有亚音的星（SO-50/AO-27 这类）根本不给你开门。这条命令让 App
             * 把它选中的那颗星的亚音显式写进来。
             *
             * 与 0x0770/0x0772 同一套路：单开一条，老 App 永远不发，新 App
             * 拿不到回包（老固件）时只当"不支持"，连接和接管都不受影响。
             *
             * 0x0775 回包两个字段：
             *   Tone10 = **真正装进发射配置**的那颗亚音（10 Hz），不是 App
             *            发来的请求值。以前这里把请求值原样抄回去，于是
             *            "App 敲了表里没有的频率、固件当 OFF 出去"这种最该
             *            报的情况，回包反而说一切正常。
             *   State  = 下面四位（定义只在 doppler.h 的 DOPPLER_TONE_ST_*，
             *            改这里必须同步改那边和 verify/README.md）：
             *            bit0 值被接受（在 CTCSS_Options 表内，或 0 = 明确关）
             *            bit1 已立即生效（接管中且 radio_saved，已写进 pTX）
             *            bit2 值被拒（不在表内，固件按 OFF 处理）
             *            bit3 暂存待接管（还没接管，等接管时再装）
             * bit1 与 bit3 互斥：接管中就是 bit1，没接管就是 bit3。
             * bit0 与 bit2 互斥：接受的和被拒的不会同时成立。 */
            uint16_t tone10 = 0u;
            uint8_t  tone_state;

            /* FIX(SIZE-FLOOR): 长度不足时以前把 tone10 当 0 送下去，而
             * 0 = "明确关掉亚音" —— 一个坏帧真的会把 pTX 的亚音清成 OFF，
             * 回包还报 ACCEPT|APPLIED。现在直接按"被拒"回包，射频一个字节
             * 都不碰。 */
            if (pUART_Command->Header.Size < 2u)
            {
                struct __attribute__((packed)) {
                    Header_t Header;
                    uint16_t Tone10;
                    uint8_t  State;
                } Bad;
                memset(&Bad, 0, sizeof(Bad));
                Bad.Header.ID   = 0x0775;
                Bad.Header.Size = 3u;
                Bad.Tone10      = DOPPLER_ExtToneGet();
                Bad.State       = DOPPLER_TONE_ST_REJECT;
                gSerialConfigCountDown_500ms = 12;
                SendReply(Port, &Bad, 7u);
                break;
            }

            tone10  = (uint16_t)pUART_Command->Data[0];
            tone10 |= (uint16_t)((uint16_t)pUART_Command->Data[1] << 8);

            tone_state = DOPPLER_ExtSetTone(tone10);

            {
                gSerialConfigCountDown_500ms = 12;
                struct __attribute__((packed)) {
                    Header_t Header;
                    uint16_t Tone10;   /* 实际生效值：从发射配置反查，0 = 无亚音 */
                    uint8_t  State;
                } Reply;
                memset(&Reply, 0, sizeof(Reply));
                Reply.Header.ID   = 0x0775;
                Reply.Header.Size = 3u;
                /* 先设后读：DOPPLER_ExtSetTone 可能刚把它写进 pTX，
                 * 读完再取值才是"现在这一刻真的在用哪颗亚音"。 */
                Reply.Tone10      = DOPPLER_ExtToneGet();
                Reply.State       = tone_state;
                SendReply(Port, &Reply, 7u);
            }
            break;
        }

        case 0x076A:   // 自检：问固件"你是谁、现在什么状态"
        {
            gSerialConfigCountDown_500ms = 12;
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Proto;
                uint8_t  State;
                uint8_t  Phase;
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            Reply.Header.ID   = 0x076B;
            Reply.Header.Size = 3u;
            Reply.Proto       = DOPPLER_Proto();          /* 2 = 只有接管，3 = 带第二套逻辑页 */
            Reply.State       = DOPPLER_ExtState();
            Reply.Phase       = (uint8_t)DPH_PhaseGet();
            SendReply(Port, &Reply, 7u);
            break;
        }

        case 0x0778: // 信号表标定偏移（dB，有符号）：设一次，回读确认
        {
            if (pUART_Command->Header.Size < 1u) break;
            gSerialConfigCountDown_500ms = 12;
            int8_t off = (int8_t)pUART_Command->Data[0];
            if (off > 60) off = 60;
            if (off < -60) off = -60;
            RADIO_SetSignalOffsetDb(off);

            struct __attribute__((packed)) {
                Header_t Header;
                int8_t   Offset;
                int16_t  Dbm10;      // 当前上屏值×10，用来当场核对
                uint16_t Raw;        // REG_67 裸值
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            int16_t  dbm = 0;
            uint16_t raw = 0;
            bool ok = RADIO_SignalDbmRaw(&dbm, &raw);   /* FIX(RAW-SAME-SRC): 同一次采样出两个数 */
            Reply.Header.ID   = 0x0779;
            Reply.Header.Size = 5u;
            Reply.Offset = RADIO_GetSignalOffsetDb();
            Reply.Dbm10  = ok ? (int16_t)(dbm * 10) : (int16_t)0x7FFF;
            Reply.Raw    = raw;
            SendReply(Port, &Reply, 9u);
            break;
        }

        case 0x0766: // set the wall clock from the host
        {
            if (pUART_Command->Header.Size != 8u) break;   // days + local seconds
            gSerialConfigCountDown_500ms = 12;
            uint32_t days = (uint32_t)pUART_Command->Data[0]
                          | ((uint32_t)pUART_Command->Data[1] << 8)
                          | ((uint32_t)pUART_Command->Data[2] << 16)
                          | ((uint32_t)pUART_Command->Data[3] << 24);
            uint32_t secs = (uint32_t)pUART_Command->Data[4]
                          | ((uint32_t)pUART_Command->Data[5] << 8)
                          | ((uint32_t)pUART_Command->Data[6] << 16)
                          | ((uint32_t)pUART_Command->Data[7] << 24);
            struct __attribute__((packed)) {
                Header_t Header;
                uint32_t Seconds;
                uint8_t  Status;
            } Reply;
            memset(&Reply, 0, sizeof(Reply));
            Reply.Header.ID    = 0x0767;
            Reply.Header.Size  = 5u;
            Reply.Seconds      = secs;
            Reply.Status       = DOPPLER_SetClock(days, secs) ? 0u : 1u;
            SendReply(Port, &Reply, 9u);
            break;
        }
#endif // ENABLE_FEAT_F4HWN_DOPPLER

#ifdef ENABLE_FEAT_F4HWN_OVERLAY_APPS
        // ---- overlay-app slot management ("Apps") -------------------------
        // Parallels the firmware-slot family (0x072x); targets the external-flash
        // Apps region. External flash only, never brick-critical.
        case 0x0730: // app slot info: read the 64-byte header only
        {
            if (pUART_Command->Header.Size < 1u) break;   // needs Data[0] (slot)
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint8_t slot = pUART_Command->Data[0];
            app_header_t hdr;
            memset(&hdr, 0, sizeof(hdr));
            uint8_t status = APP_SlotInfo(slot, &hdr);
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Slot;
                uint8_t  Status;
                uint8_t  Hdr[sizeof(app_header_t)];
            } Reply;
            Reply.Header.ID   = 0x0731;
            Reply.Header.Size = 2 + sizeof(app_header_t);
            Reply.Slot        = slot;
            Reply.Status      = status;
            memcpy(Reply.Hdr, &hdr, sizeof(hdr));
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }

        case 0x0732: // app slot erase: wipe the 8 KiB slot region, but the app's tagged settings (see APP_SlotErase)
        {
            if (pUART_Command->Header.Size < 6u) break;   // needs Data[0] slot + Data[2..5] timestamp
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint8_t  slot = pUART_Command->Data[0];
            uint32_t ts   = (uint32_t)pUART_Command->Data[2]
                          | ((uint32_t)pUART_Command->Data[3] << 8)
                          | ((uint32_t)pUART_Command->Data[4] << 16)
                          | ((uint32_t)pUART_Command->Data[5] << 24);
            uint8_t status = (ts != mb_port_timestamp(Port))
                           ? APP_ERR_AUTH : APP_SlotErase(slot);
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Slot;
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0733;
            Reply.Header.Size = 2;
            Reply.Slot        = slot;
            Reply.Status      = status;
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }

        case 0x0734: // app slot write: program bytes at slot+offset (pre-erased)
        {
            if (pUART_Command->Header.Size < 12u)
                break;
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint8_t  slot   = pUART_Command->Data[0];
            uint32_t offset = (uint32_t)pUART_Command->Data[2]
                            | ((uint32_t)pUART_Command->Data[3] << 8)
                            | ((uint32_t)pUART_Command->Data[4] << 16)
                            | ((uint32_t)pUART_Command->Data[5] << 24);
            uint16_t len    = (uint16_t)(pUART_Command->Data[6]
                            | ((uint16_t)pUART_Command->Data[7] << 8));
            uint32_t ts     = (uint32_t)pUART_Command->Data[8]
                            | ((uint32_t)pUART_Command->Data[9] << 8)
                            | ((uint32_t)pUART_Command->Data[10] << 16)
                            | ((uint32_t)pUART_Command->Data[11] << 24);
            uint8_t status;
            if (ts != mb_port_timestamp(Port))
                status = APP_ERR_AUTH;
            else if (len > pUART_Command->Header.Size - 12u)
                status = APP_ERR_SIZE;
            else
                status = APP_SlotWrite(slot, offset, &pUART_Command->Data[12], len);
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Slot;
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0735;
            Reply.Header.Size = 2;
            Reply.Slot        = slot;
            Reply.Status      = status;
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }

        case 0x0736: // app slot validate: header only (code CRC is checked at launch)
        {
            if (pUART_Command->Header.Size < 1u) break;   // needs Data[0] (slot)
            gSerialConfigCountDown_500ms = 12; // keep serial mode alive (6 s)
            gSerialFlashCountDown_500ms = 12; /* real programming: TX stays locked out for 6 s */
            uint8_t  slot = pUART_Command->Data[0];
            uint8_t  status = APP_ValidateSlot(slot, NULL);
            // Also when refused: an incompatible app is installed and listed all the same.
            APP_NotifySlotChanged();
            struct __attribute__((packed)) {
                Header_t Header;
                uint8_t  Slot;
                uint8_t  Status;
            } Reply;
            Reply.Header.ID   = 0x0737;
            Reply.Header.Size = 2;
            Reply.Slot        = slot;
            Reply.Status      = status;
            SendReply(Port, &Reply, sizeof(Reply));
            break;
        }
#endif

#ifdef ENABLE_UART_RW_BK_REGS
        case 0x0601:
            /* 1 字节寄存器地址；不够就别进，免得把残留字节当地址用。 */
            if (pUART_Command->Header.Size >= 1u)
                CMD_0601_ReadBK4819Reg(Port, pUART_Command->Buffer);
            break;
        
        case 0x0602:
            /* 1 字节地址 + 2 字节数值。 */
            if (pUART_Command->Header.Size >= 3u)
                CMD_0602_WriteBK4819Reg(pUART_Command->Buffer);
            break;
#endif
    } // switch

    #ifdef ENABLE_FEAT_F4HWN_K5VIEWER
        gUART_LockK5Viewer = 20; // lock the K5Viewer stream
    #endif
}

void UART_ServiceCommands(void)
{
#ifdef ENABLE_USB
    if (UART_IsCommandAvailable(UART_PORT_VCP))
        UART_HandleCommand(UART_PORT_VCP);
#endif

#ifdef ENABLE_UART
    if (UART_IsCommandAvailable(UART_PORT_UART))
        UART_HandleCommand(UART_PORT_UART);
#endif
}
