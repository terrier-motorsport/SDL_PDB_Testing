/**
 * hwt_board.c - Output/input tables (portable).
 * Order MUST match the enums in hwt_board.h.
 */
#include "hwt_board.h"
#include <stddef.h>

/* GLV dividers: 10k over 2.2k -> Vin = Vpin * 12.2 / 2.2 */
#define DIV_NUM 122u
#define DIV_DEN 22u

const hwt_output_info_t hwt_outputs[HWT_OUT_COUNT] = {
    [HWT_OUT_AIR]         = {"air",      "PA5",  "AIR+ On CTRL (10 kHz charge pump PWM, TIM8_CH1N)", 1, 0},
    [HWT_OUT_MC_EN]       = {"mc",       "PB8",  "MC Enable CTRL",  0, 0},
    [HWT_OUT_EXTRA]       = {"extra",    "PB9",  "Extra CTRL",      0, 0},
    [HWT_OUT_RTDS]        = {"rtds",     "PE0",  "RTDS CTRL",       0, 0},
    [HWT_OUT_TSSI_RED]    = {"tssir",    "PD14", "Red TSSI CTRL",   0, 0},
    [HWT_OUT_TSSI_GRN]    = {"tssig",    "PD15", "Green TSSI CTRL", 0, 0},
    [HWT_OUT_LAMP_TEST]   = {"lamp",     "PB14", "Lamp Test (via D21)", 0, 0},
    [HWT_OUT_PRECH_FAULT] = {"prechflt", "PA7",  "Pre-CH Fault (LED D22)", 0, 0},
    [HWT_OUT_PUMP]        = {"pump",     "PC12", "Pump(Backup) PWM (TIM15_CH1)", 0, 1},
};

const hwt_input_info_t hwt_inputs[HWT_IN_COUNT] = {
    [HWT_IN_VSB]       = {"vsb",     "PE2",  "VSB Sense",          HWT_KIND_DIGITAL, 1, 1},
    [HWT_IN_TSMS]      = {"tsms",    "PE3",  "TSMS On Sense",      HWT_KIND_DIGITAL, 1, 1},
    [HWT_IN_CAN_IMD]   = {"canimd",  "PE4",  "CAN/IMD Sense",      HWT_KIND_DIGITAL, 1, 1},
    [HWT_IN_AMS_BOTS]  = {"amsbots", "PE5",  "AMS/BOTS Sense",     HWT_KIND_DIGITAL, 1, 1},
    [HWT_IN_IMD_FAULT] = {"imdflt",  "PE6",  "IMD Fault Sense",    HWT_KIND_DIGITAL, 1, 1},
    [HWT_IN_AMS_FAULT] = {"amsflt",  "PC2",  "AMS Fault Sense",    HWT_KIND_DIGITAL, 1, 1},
    [HWT_IN_GLV_BATT]  = {"glvbat",  "PB0",  "GLV Battery Sense (ADC1_INP9)", HWT_KIND_ANALOG, DIV_NUM, DIV_DEN},
    [HWT_IN_GLV_PWR]   = {"glvpwr",  "PA6",  "GLV Power Sense (ADC1_INP3)",   HWT_KIND_ANALOG, DIV_NUM, DIV_DEN},
    [HWT_IN_ANALOG1]   = {"an1",     "PC4",  "Analog Sense 1 (ADC1_INP4)",    HWT_KIND_ANALOG, DIV_NUM, DIV_DEN},
    [HWT_IN_ANALOG2]   = {"an2",     "PC5",  "Analog Sense 2 (ADC1_INP8)",    HWT_KIND_ANALOG, DIV_NUM, DIV_DEN},
    [HWT_IN_TEMP]      = {"temp",    "PB1",  "Temp (ADC1_INP5, pin volts)",   HWT_KIND_ANALOG, 1, 1},
    [HWT_IN_PRECH_F1]  = {"prech1",  "PA0",  "Pre-CH Voltage Readout1 (TIM2_CH1)", HWT_KIND_FREQ, 1, 1},
    [HWT_IN_PRECH_F2]  = {"prech2",  "PA1",  "Pre-CH Voltage Readout2 (TIM2_CH2)", HWT_KIND_FREQ, 1, 1},
};

static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

static int ieq(const char *a, const char *b)
{
    while (*a && *b) {
        if (lower(*a) != lower(*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

static int parse_index(const char *t, int count)
{
    int v = 0;
    if (!t || !*t) return -1;
    for (; *t; t++) {
        if (*t < '0' || *t > '9') return -1;
        v = v * 10 + (*t - '0');
        if (v >= count) return -1;
    }
    return v;
}

int hwt_find_output(const char *token)
{
    if (!token) return -1;
    for (int i = 0; i < HWT_OUT_COUNT; i++)
        if (ieq(token, hwt_outputs[i].name)) return i;
    return parse_index(token, HWT_OUT_COUNT);
}

int hwt_find_input(const char *token)
{
    if (!token) return -1;
    for (int i = 0; i < HWT_IN_COUNT; i++)
        if (ieq(token, hwt_inputs[i].name)) return i;
    return parse_index(token, HWT_IN_COUNT);
}
