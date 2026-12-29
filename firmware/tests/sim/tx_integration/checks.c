#include "helper/battery.h"
extern VfoState_t observed_state;
int main(int argc, char **argv)
{
    const char *table = argv[1];
    sim_flash_blank();
    static const VfoState_t expected[] = { VFO_STATE_BAT_LOW, VFO_STATE_VOLTAGE_HIGH, VFO_STATE_BUSY,
        VFO_STATE_TX_DISABLE, VFO_STATE_TX_DISABLE, VFO_STATE_TX_DISABLE, VFO_STATE_TX_DISABLE };
    for (int n = 0; n < 7; ++n) {
        if (!start_test_pass(table,43780000u, n==6 ? 14600000u : 14599000u, n==6 ? -10000 : 10000,false)) return 3;
        printf("# refusal %d\n",n);
        gTxVfo->TX_LOCK = true;
        gBatteryDisplayLevel = n == 0 ? 0 : n == 1 ? 7 : 4;
        gTxVfo->BUSY_CHANNEL_LOCK = n == 2;
        gSetting_F_LOCK = n == 3 ? F_LOCK_ALL : F_LOCK_CE;
        if (n == 4) gTxVfo->Modulation = MODULATION_AM;
        gSerialConfigCountDown_500ms = n == 5;
        gVfoConfigureMode = VFO_CONFIGURE_NONE;
        observed_state = VFO_STATE_NORMAL;
        const FREQ_Config_t before = *gTxVfo->pTX;
        uint32_t tone = count_kind(EV_CTCSS), pa = count_ev_a(EV_PA,1), rx = g_chip.freq10;
        ptt_down(100);
        check(observed_state == expected[n] && gCurrentFunction != FUNCTION_TRANSMIT && pa == count_ev_a(EV_PA,1), "radio.c rejects TX, no PA");
        check(g_chip.freq10 == rx && g_chip.audio_path, "RX frequency and monitor intact");
        check(!memcmp(&before,gTxVfo->pTX,sizeof(before)) && count_kind(EV_CTCSS)==tone,"no TX config or tone written on rejection");
        check(gVfoConfigureMode == VFO_CONFIGURE_NONE, "no stale channel reload scheduled");
        gBatteryDisplayLevel=4; gSerialConfigCountDown_500ms=0; gSetting_F_LOCK=F_LOCK_DEF;
        gVfoConfigureMode=VFO_CONFIGURE_NONE;
        ptt_up(50);
        exit_test_pass();
    }
    if (!start_test_pass(table,43780000u,14599000u,10000,false)) return 3;
    VFO_Info_t *tx = gTxVfo, *watch = &gEeprom.VfoInfo[1];
    *watch = *tx;
    watch->pTX = &watch->freq_config_TX;
    watch->pRX = &watch->freq_config_RX;
    watch->pTX->Frequency = 43812500u;
    gRxVfo = gCurrentVfo = watch;
    gEeprom.DUAL_WATCH = DUAL_WATCH_CHAN_A;
    gRxVfoIsActive = true;
    gEeprom.REPEATER_TAIL_TONE_ELIMINATION = 2;
    ptt_down(100);
    check(gCurrentVfo == tx && g_chip.freq10 == 14598667u && g_chip.ctcss10 == 744u &&
          gCurrentFunction == FUNCTION_TRANSMIT && count_ev_a(EV_PA,1)==1,"dual watch selected proper uplink and tone");
    ptt_up(0);
    check(gRTTECountdown_10ms == 20 && !g_chip.audio_path && g_chip.freq10==watch->pRX->Frequency,"leave receiver alone during tail");
    sim_run_ms(200);
    gRTTECountdown_10ms=0;
    gCurrentFunction=FUNCTION_FOREGROUND;
    sim_run_ms(10);
    check(g_chip.freq10==43781000u && g_chip.audio_path, "receive current downlink after tail");
    exit_test_pass();
    printf("TX PROBE fail=%d\n",g_fail);
    return g_fail != 0;
}
