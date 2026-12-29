/* This file replaces only the sim PTT stub in a private host build. */
uint8_t gBatteryDisplayLevel = 4, gSetting_F_LOCK, gVfoConfigureMode, gRTTECountdown_10ms;
bool gTx1750Active, gRxVfoIsActive, gDualWatchActive, gFlagEndTransmission, gSetting_350EN;
volatile uint16_t gDualWatchCountdown_10ms, gTxTimerCountdown_500ms, gTxTimerCountdownAlert_500ms;
volatile bool gScheduleDualWatch, gTxTimeoutReached, gTxTimeoutReachedAlert;
const uint16_t dual_watch_count_after_tx_10ms = 50;
VfoState_t observed_state;
VFO_Info_t *APP_GetFullWatchDisplayVfo(uint8_t id) { return NULL; }
void RXTX_LOG_BeginTx(const VFO_Info_t *vfo) {}
void RADIO_SetVfoState(VfoState_t s) { observed_state = s; }
void FUNCTION_Select(FUNCTION_Type_t f)
{
    if (f == FUNCTION_TRANSMIT) {
        AUDIO_AudioPathOff();
        gEnableSpeaker = false;
        BK4819_SetFrequency(gCurrentVfo->pTX->Frequency);
        BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, true);
        sim_radio_tx_tone();
    }
    gCurrentFunction = f;
}
void RADIO_SendEndOfTransmission(void)
{
    BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, false);
    BK4819_SetFrequency(gRxVfo->pRX->Frequency);
}
/* PREPARE */
/* RELEASE */
void GENERIC_Key_PTT(bool pressed)
{
    if (pressed) {
        gFlagPrepareTX = true;
        RADIO_PrepareTX();
        gFlagPrepareTX = false;
    } else if (gCurrentFunction == FUNCTION_TRANSMIT) {
        APP_HandleEndTransmission();
    }
}
