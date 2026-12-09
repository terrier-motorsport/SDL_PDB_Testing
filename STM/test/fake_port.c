#include "fake_port.h"
#include <string.h>

fake_t fake;

static void f_write(void *ctx, const char *s, size_t n)
{
    (void)ctx;
    if (fake.out_len + n >= sizeof fake.out) n = sizeof fake.out - 1 - fake.out_len;
    memcpy(fake.out + fake.out_len, s, n);
    fake.out_len += n;
    fake.out[fake.out_len] = '\0';
}
static uint32_t f_millis(void *ctx) { (void)ctx; return fake.now_ms; }
static void f_set(void *ctx, hwt_output_t o, bool on) { (void)ctx; fake.outputs[o] = on; fake.set_calls[o]++; }
static void f_set_pwm(void *ctx, hwt_output_t o, uint32_t d, uint32_t hz)
{
    (void)ctx; fake.duty[o] = d; fake.hz[o] = hz; fake.outputs[o] = d > 0;
}
static void f_get_pwm(void *ctx, hwt_output_t o, uint32_t *d, uint32_t *hz)
{
    (void)ctx; *d = fake.duty[o]; *hz = fake.hz[o];
}
static bool f_get(void *ctx, hwt_output_t o) { (void)ctx; return fake.outputs[o]; }
static bool f_dig(void *ctx, hwt_input_t i) { (void)ctx; return fake.digital[i]; }
static uint32_t f_adc(void *ctx, hwt_input_t i) { (void)ctx; return fake.adc[i]; }
static uint32_t f_freq(void *ctx, hwt_input_t i) { (void)ctx; return fake.freq_mhz[i]; }
static void f_info(void *ctx, hwt_sysinfo_t *s) { (void)ctx; *s = fake.info; }
static void f_reset(void *ctx) { (void)ctx; fake.resets++; }

void fake_can_inject(const hwt_can_frame_t *f)
{
    fake.can_rxq[fake.can_rx_head] = *f;
    fake.can_rx_head = (fake.can_rx_head + 1) % 32;
}
static int f_can_send(void *ctx, const hwt_can_frame_t *f)
{
    (void)ctx;
    if (fake.can_send_rc) return fake.can_send_rc;
    if (fake.can_tx_n < 32) fake.can_tx[fake.can_tx_n++] = *f;
    if (fake.can.mode != HWT_CAN_NORMAL && fake.can_loop_works) fake_can_inject(f);
    return 0;
}
static bool f_can_recv(void *ctx, hwt_can_frame_t *f)
{
    (void)ctx;
    if (fake.can_rx_tail == fake.can_rx_head) return false;
    *f = fake.can_rxq[fake.can_rx_tail];
    fake.can_rx_tail = (fake.can_rx_tail + 1) % 32;
    return true;
}
static void f_can_status(void *ctx, hwt_can_status_t *s) { (void)ctx; *s = fake.can; }
static bool f_can_mode(void *ctx, hwt_can_mode_t m)
{
    (void)ctx; fake.can.mode = m; fake.can_mode_calls++; return true;
}

const hwt_port_t fake_port = {
    .can_send = f_can_send, .can_recv = f_can_recv, .can_status = f_can_status,
    .can_set_mode = f_can_mode,
    .ctx = 0, .write = f_write, .millis = f_millis, .set_output = f_set, .set_pwm = f_set_pwm, .get_pwm = f_get_pwm,
    .get_output = f_get, .read_digital = f_dig, .read_adc_raw = f_adc,
    .read_freq_mhz = f_freq, .get_info = f_info, .system_reset = f_reset,
};

void fake_reset(void)
{
    memset(&fake, 0, sizeof fake);
    fake.now_ms = 1000;
    fake.can.running = true;
    fake.can.kernel_hz = 40000000u;
    fake.can.timing = (hwt_can_timing_t){10, 13, 2, 2};
    fake.can_loop_works = true;
}
void fake_clear_out(void) { fake.out_len = 0; fake.out[0] = '\0'; }
