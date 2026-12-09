/**
 * hwt_conv.h - Pure conversion / formatting helpers (portable, unit tested).
 */
#ifndef HWT_CONV_H
#define HWT_CONV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ADC counts -> millivolts at the pin (rounded). */
uint32_t hwt_adc_to_mv(uint32_t raw, uint32_t vref_mv, uint32_t fullscale);

/* Pin millivolts -> input millivolts through a divider ratio num/den. */
uint32_t hwt_scale_mv(uint32_t pin_mv, uint32_t num, uint32_t den);

/* Write millivolts as "12.345" into buf. Returns chars written (snprintf style). */
int hwt_fmt_volts(char *buf, size_t n, uint32_t mv);

/* Write millihertz as "1234.5" (one decimal, rounded) into buf. */
int hwt_fmt_hz(char *buf, size_t n, uint32_t mhz);

/* Describe HWT_RST_* flags, e.g. "POR PIN". "none" if zero. */
int hwt_fmt_reset_flags(char *buf, size_t n, uint32_t flags);

/* Standard CRC-32 (IEEE 802.3, reflected, init/xorout 0xFFFFFFFF).
 * Pass crc = 0 for the first chunk, then the previous result to continue. */
uint32_t hwt_crc32(uint32_t crc, const void *data, size_t len);

/*
 * Frequency tracker: turns edge timestamps (captured by a timer in the
 * hardware layer) into a stable frequency reading.
 *
 * The hardware layer collects, per window: number of edges, timestamp of the
 * first and last edge (free-running 32-bit tick counter, wraps OK).
 * Call hwt_freq_update() once per window.
 */
typedef struct {
    bool     ref_valid;
    uint32_t ref_tick;     /* timestamp of last edge seen          */
    uint32_t last_edge_ms; /* millis() when an edge was last seen  */
    uint32_t mhz;          /* latest reading, millihertz           */
} hwt_freq_t;

void hwt_freq_init(hwt_freq_t *f);
void hwt_freq_update(hwt_freq_t *f, uint32_t edges, uint32_t first_tick,
                     uint32_t last_tick, uint32_t tick_hz, uint32_t now_ms,
                     uint32_t timeout_ms);

/*
 * PWM register values for a 16-bit timer: picks the smallest prescaler that
 * fits, so resolution is as high as possible. duty_pct 0..100 (100 = CCR
 * above ARR, i.e. steady high in PWM mode 1). Returns false if hz is 0 or
 * out of reach of the timer clock.
 */
bool hwt_pwm_calc(uint32_t tim_clk_hz, uint32_t hz, uint32_t duty_pct,
                  uint32_t *psc, uint32_t *arr, uint32_t *ccr);

#endif
