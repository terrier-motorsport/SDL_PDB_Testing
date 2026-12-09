/**
 * hwt_board.h - Board description for the GLV control board hardware test.
 *
 * PORTABLE: no HAL / CMSIS includes. This file lists every output and input
 * the test firmware knows about, in a fixed order. The hardware layer
 * (App/hw) maps each enum value to a real pin/peripheral; the CLI and the
 * unit tests only ever see these enums and the tables in hwt_board.c.
 *
 * Pin names come from the schematic (PDB 2026-27 proj 3, MCU sheet) and the
 * CubeMX .ioc. If the PCB changes, update this table AND App/hw/src/hw_board.c.
 */
#ifndef HWT_BOARD_H
#define HWT_BOARD_H

#include <stdint.h>

typedef enum {
    HWT_OUT_AIR = 0,     /* AIR+ On CTRL - charge pump, PWM only, never static */
    HWT_OUT_MC_EN,       /* MC Enable CTRL       */
    HWT_OUT_EXTRA,       /* Extra CTRL           */
    HWT_OUT_RTDS,        /* RTDS CTRL            */
    HWT_OUT_TSSI_RED,    /* Red TSSI CTRL        */
    HWT_OUT_TSSI_GRN,    /* Green TSSI CTRL      */
    HWT_OUT_LAMP_TEST,   /* Lamp Test (via D21)  */
    HWT_OUT_PRECH_FAULT, /* Pre-CH Fault (LED D22) */
    HWT_OUT_PUMP,        /* Pump(Backup) - PWM output on TIM15_CH1 */
    HWT_OUT_COUNT
} hwt_output_t;

typedef enum {
    /* digital (level shifted 12 V -> 3V3) */
    HWT_IN_VSB = 0,
    HWT_IN_TSMS,
    HWT_IN_CAN_IMD,
    HWT_IN_AMS_BOTS,
    HWT_IN_IMD_FAULT,
    HWT_IN_AMS_FAULT,
    /* analog (ADC1) */
    HWT_IN_GLV_BATT,
    HWT_IN_GLV_PWR,
    HWT_IN_ANALOG1,
    HWT_IN_ANALOG2,
    HWT_IN_TEMP,
    /* frequency (timer input capture) */
    HWT_IN_PRECH_F1,
    HWT_IN_PRECH_F2,
    HWT_IN_COUNT
} hwt_input_t;

typedef enum {
    HWT_KIND_DIGITAL = 0,
    HWT_KIND_ANALOG,
    HWT_KIND_FREQ
} hwt_kind_t;

typedef struct {
    const char *name; /* short token typed in the terminal */
    const char *pin;  /* MCU pin, documentation only      */
    const char *desc; /* schematic net name               */
    uint8_t guarded;  /* 1 = needs a second "on" to confirm */
    uint8_t pwm;      /* 1 = duty/frequency settable with "pwm" */
} hwt_output_info_t;

typedef struct {
    const char *name;
    const char *pin;
    const char *desc;
    hwt_kind_t kind;
    /* analog only: input volts = pin volts * scale_num / scale_den */
    uint32_t scale_num;
    uint32_t scale_den;
} hwt_input_info_t;

/* ADC reference and full scale (VREF+ is the filtered 3V3 rail). */
#define HWT_ADC_VREF_MV   3300u
#define HWT_ADC_FULLSCALE 65535u /* 16-bit */

/* PWM outputs: default frequency and allowed range */
#define HWT_PWM_DEF_HZ 1000u
#define HWT_PWM_MIN_HZ 1u
#define HWT_PWM_MAX_HZ 100000u

extern const hwt_output_info_t hwt_outputs[HWT_OUT_COUNT];
extern const hwt_input_info_t  hwt_inputs[HWT_IN_COUNT];

/* Case-insensitive lookup by name or decimal index. Returns -1 if unknown. */
int hwt_find_output(const char *token);
int hwt_find_input(const char *token);

#endif
