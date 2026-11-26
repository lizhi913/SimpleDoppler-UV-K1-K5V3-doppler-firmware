/* Copyright 2023 Manuel Jinger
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

#ifndef DRIVER_KEYBOARD_H
#define DRIVER_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

enum KEY_Code_e {
    KEY_0 = 0,  // 0
    KEY_1,      // 1
    KEY_2,      // 2
    KEY_3,      // 3
    KEY_4,      // 4
    KEY_5,      // 5
    KEY_6,      // 6
    KEY_7,      // 7
    KEY_8,      // 8
    KEY_9,      // 9
    KEY_MENU,   // A
    KEY_UP,     // B
    KEY_DOWN,   // C
    KEY_EXIT,   // D
    KEY_STAR,   // *
    KEY_F,      // #
    KEY_PTT,    //
    KEY_SIDE2,  //
    KEY_SIDE1,  //
    KEY_INVALID //
};
typedef enum KEY_Code_e KEY_Code_t;

typedef enum {
    STATE_IDLE = 0,
    STATE_KA_1,
    STATE_KA_2,
    STATE_KA_3,
#ifdef ENABLE_FEAT_F4HWN_RXTX_LOG_K5VIEWER
    STATE_KA_FEATURE,
#endif
    STATE_KEY_1,
    STATE_KEY_2,
    STATE_KEY_3,
    STATE_KEY_3L,
} ParseState_t;

extern KEY_Code_t gKeyReading0;
extern KEY_Code_t gKeyReading1;
extern uint16_t   gDebounceCounter;
extern bool       gWasFKeyPressed;

#ifdef ENABLE_FEAT_F4HWN_K5VIEWER
// Serial-injected key (written by UART/VCP parser, consumed by KEYBOARD_Poll).
extern volatile KEY_Code_t gKeyFromSerial;

#ifdef ENABLE_FEAT_F4HWN_RXTX_LOG_K5VIEWER
#define SERIAL_VIEWER_FEATURE_RF_LOG 0x01u
#define SERIAL_VIEWER_FEATURE_RF_LOG_HISTORY 0x02u
#define SERIAL_VIEWER_FEATURE_RF_LOG_RESTART 0x80u

// Extension flags announced by the viewer's feature keepalive.
extern volatile uint8_t    gSerialViewerFeatures;
#endif

bool KEYBOARD_ProcessProtocolByte(ParseState_t *state, uint8_t b);
#endif

/* DevLoop（dsh-devloop 设备闭环验收）：串口注入按键。
 * 故意不复用 K5Viewer 的 gKeyFromSerial —— 那个整块被 ENABLE_FEAT_F4HWN_K5VIEWER
 * 包着，正式固件里根本不存在；验收工具要在正式固件上按键，所以单独留一套，
 * 不受任何功能宏控制。KEYBOARD_Poll 每次调用先取它，剩余拍数减到 0 就清掉，
 * 之后自然回到真键盘扫描（app.c 看到 KEY_INVALID 就是松手）。
 * 一拍 = app.c 的 10 ms 时隙；要触发"按下"至少要 2 拍，要触发"长按"
 * 至少要 40 拍（key_repeat_delay_10ms）。 */
extern volatile KEY_Code_t gKeyFromDevLoop;
extern volatile uint8_t    gDevLoopKeyPolls;

void KEYBOARD_DevLoopInject(KEY_Code_t Key, uint8_t Polls);

KEY_Code_t KEYBOARD_Poll(void);
KEY_Code_t KEYBOARD_GetKey(void);

void HideFKeyIcon(void);

#endif
