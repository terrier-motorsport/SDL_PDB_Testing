/**
 * hwt_conv.c - Pure conversion / formatting helpers (portable).
 */
#include "hwt_conv.h"
#include <stdio.h>

uint32_t hwt_adc_to_mv(uint32_t raw, uint32_t vref_mv, uint32_t fullscale)
{
    if (fullscale == 0) return 0;
    if (raw > fullscale) raw = fullscale;
    return (uint32_t)(((uint64_t)raw * vref_mv + fullscale / 2) / fullscale);
}

uint32_t hwt_scale_mv(uint32_t pin_mv, uint32_t num, uint32_t den)
{
    if (den == 0) return 0;
    return (uint32_t)(((uint64_t)pin_mv * num + den / 2) / den);
}

int hwt_fmt_volts(char *buf, size_t n, uint32_t mv)
{
    return snprintf(buf, n, "%lu.%03lu", (unsigned long)(mv / 1000u),
                    (unsigned long)(mv % 1000u));
}

int hwt_fmt_hz(char *buf, size_t n, uint32_t mhz)
{
    uint32_t dhz = (uint32_t)(((uint64_t)mhz + 50u) / 100u); /* tenths of Hz */
    return snprintf(buf, n, "%lu.%lu", (unsigned long)(dhz / 10u),
                    (unsigned long)(dhz % 10u));
}

int hwt_fmt_reset_flags(char *buf, size_t n, uint32_t flags)
{
    static const char *const names[] = {"POR", "PIN", "BOR", "SW", "IWDG", "WWDG", "LPWR"};
    size_t used = 0;
    if (n == 0) return 0;
    buf[0] = '\0';
    if (flags == 0) return snprintf(buf, n, "none");
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (flags & (1u << i)) {
            int w = snprintf(buf + used, n - used, "%s%s", used ? " " : "", names[i]);
            if (w < 0) break;
            used += (size_t)w;
            if (used >= n) { used = n - 1; break; }
        }
    }
    return (int)used;
}

uint32_t hwt_crc32(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

void hwt_freq_init(hwt_freq_t *f)
{
    f->ref_valid = false;
    f->ref_tick = 0;
    f->last_edge_ms = 0;
    f->mhz = 0;
}

static uint32_t mhz_from(uint32_t edges, uint32_t dt_ticks, uint32_t tick_hz)
{
    if (dt_ticks == 0) return 0;
    uint64_t v = ((uint64_t)edges * tick_hz * 1000u + dt_ticks / 2) / dt_ticks;
    return v > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)v;
}

void hwt_freq_update(hwt_freq_t *f, uint32_t edges, uint32_t first_tick,
                     uint32_t last_tick, uint32_t tick_hz, uint32_t now_ms,
                     uint32_t timeout_ms)
{
    if (edges == 0) {
        if (f->ref_valid && (uint32_t)(now_ms - f->last_edge_ms) > timeout_ms) {
            f->ref_valid = false;
            f->mhz = 0;
        } else if (!f->ref_valid) {
            f->mhz = 0;
        }
        return;
    }

    if (f->ref_valid) {
        /* period measured from the last edge of the previous window */
        f->mhz = mhz_from(edges, last_tick - f->ref_tick, tick_hz);
    } else if (edges >= 2) {
        f->mhz = mhz_from(edges - 1u, last_tick - first_tick, tick_hz);
    }
    /* a single first edge gives no period yet; keep previous (0) */

    f->ref_valid = true;
    f->ref_tick = last_tick;
    f->last_edge_ms = now_ms;
}

bool hwt_pwm_calc(uint32_t tim_clk_hz, uint32_t hz, uint32_t duty_pct,
                  uint32_t *psc, uint32_t *arr, uint32_t *ccr)
{
    if (hz == 0 || tim_clk_hz == 0 || hz > tim_clk_hz / 2u) return false;
    if (duty_pct > 100u) duty_pct = 100u;
    uint32_t ticks = tim_clk_hz / hz;                 /* timer ticks per period */
    uint32_t p = (ticks + 65535u) / 65536u;           /* prescaler divide >= 1  */
    if (p == 0) p = 1;
    if (p > 65536u) return false;
    uint32_t period = (tim_clk_hz / p + hz / 2u) / hz; /* counts per period */
    if (period < 2u) return false;
    if (period > 65536u) period = 65536u;
    *psc = p - 1u;
    *arr = period - 1u;
    *ccr = (uint32_t)(((uint64_t)period * duty_pct + 50u) / 100u);
    return true;
}
