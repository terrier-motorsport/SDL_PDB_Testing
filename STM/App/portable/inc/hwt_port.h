/**
 * hwt_port.h - The ONLY interface between portable test logic and hardware.
 *
 * The real implementation lives in App/hw/src/hw_board.c (STM32 HAL).
 * Host unit tests provide a fake implementation (test/fake_port.c).
 */
#ifndef HWT_PORT_H
#define HWT_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hwt_board.h"
#include "hwt_can.h"

/* Reset cause bits, abstracted from RCC_RSR. */
enum {
    HWT_RST_POR  = 1u << 0,
    HWT_RST_PIN  = 1u << 1,
    HWT_RST_BOR  = 1u << 2,
    HWT_RST_SW   = 1u << 3,
    HWT_RST_IWDG = 1u << 4,
    HWT_RST_WWDG = 1u << 5,
    HWT_RST_LPWR = 1u << 6,
};

typedef enum {
    HWT_CAN_NORMAL = 0,
    HWT_CAN_LOOP_INTERNAL, /* TX wired to RX inside the chip, nothing on the bus */
    HWT_CAN_LOOP_EXTERNAL, /* frame goes out on the bus, ACK not required      */
} hwt_can_mode_t;

typedef struct {
    bool     running;       /* FDCAN initialised and started */
    hwt_can_mode_t mode;
    uint32_t kernel_hz;     /* FDCAN kernel clock */
    hwt_can_timing_t timing;
    bool     timing_fixed;  /* .ioc timing was not 250k and was replaced */
    bool     warning, passive, bus_off;
    uint32_t tec, rec;      /* transmit / receive error counters */
    uint32_t last_lec;      /* last protocol error code seen (0 = none yet) */
    uint32_t errors;        /* protocol errors seen */
    uint32_t tx_done;       /* frames actually sent (acknowledged) */
    uint32_t tx_pending;    /* frames waiting in the TX FIFO */
    uint32_t rx_lost;       /* RX FIFO overflows */
} hwt_can_status_t;

typedef struct {
    const char *build;
    const char *clock;      /* e.g. "HSE 24 MHz" or "HSI (HSE failed)" */      /* e.g. "Nov 10 2026 21:30:00" */
    uint32_t uid[3];        /* 96-bit device unique id     */
    uint32_t sysclk_hz;
    uint32_t reset_flags;   /* HWT_RST_* captured at boot  */
    uint32_t image_addr;    /* flash image start           */
    uint32_t image_size;    /* bytes                       */
    uint32_t image_crc32;   /* CRC-32 of the image         */
    uint32_t air_faults;    /* times the AIR+ PWM watchdog had to force it off */
} hwt_sysinfo_t;

typedef struct {
    void *ctx;
    void     (*write)(void *ctx, const char *s, size_t n);
    uint32_t (*millis)(void *ctx);
    void     (*set_output)(void *ctx, hwt_output_t o, bool on);
    /* PWM outputs only: duty 0..100 %, frequency in Hz. duty 0 = off (pin low). */
    void     (*set_pwm)(void *ctx, hwt_output_t o, uint32_t duty_pct, uint32_t hz);
    void     (*get_pwm)(void *ctx, hwt_output_t o, uint32_t *duty_pct, uint32_t *hz);
    bool     (*get_output)(void *ctx, hwt_output_t o);
    bool     (*read_digital)(void *ctx, hwt_input_t i);
    uint32_t (*read_adc_raw)(void *ctx, hwt_input_t i);   /* 0..HWT_ADC_FULLSCALE */
    uint32_t (*read_freq_mhz)(void *ctx, hwt_input_t i);  /* millihertz, 0 = no signal */
    void     (*get_info)(void *ctx, hwt_sysinfo_t *out);
    void     (*system_reset)(void *ctx);

    /* CAN (FDCAN1). can_send: 0 ok, -1 TX FIFO full, -2 bus-off, -3 not running */
    int      (*can_send)(void *ctx, const hwt_can_frame_t *f);
    bool     (*can_recv)(void *ctx, hwt_can_frame_t *f);
    void     (*can_status)(void *ctx, hwt_can_status_t *s);
    bool     (*can_set_mode)(void *ctx, hwt_can_mode_t m); /* re-init, clears bus-off */
} hwt_port_t;

#endif
