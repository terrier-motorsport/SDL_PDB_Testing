/**
 * hwt_cli.c - Terminal command interpreter + live display (portable).
 *
 * Commands (case-insensitive, outputs/inputs may also be given by index):
 *   help | ?                  this list
 *   status | s                every output and input, once
 *   set <out> on|off|1|0      drive an output
 *   toggle | t <out>          flip an output
 *   off                       all outputs off (incl. AIR+)
 *   pwm <out> <duty%> [hz]    PWM outputs (pump): duty 0..100, freq
 *   show <in|group>...        toggle live display of inputs
 *                             groups: all none digital analog freq outputs
 *   show                      list what is being displayed
 *   rate <ms>                 live display period (50..10000)
 *   info                      firmware build, flash CRC, reset cause, UID
 *   list                      names/pins of all outputs and inputs
 *   reset                     software reset (proves re-boot / re-flash)
 *   can ...                   CAN bus test, see cmd_can()
 *   Ctrl-C                    stop live displays, CAN monitor and CAN periodic send
 *
 * Guarded outputs (AIR+) need "on" twice within HWT_CLI_ARM_WINDOW_MS.
 * Live display lines are held back while you are typing.
 */
#include "hwt_cli.h"
#include "hwt_conv.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define ALL_MASK ((uint32_t)((1ull << HWT_IN_COUNT) - 1u))

_Static_assert(HWT_IN_COUNT <= 32, "show_mask is 32 bits");

/* ---------------------------------------------------------------- output */

static void out(hwt_cli_t *c, const char *s)
{
    c->port->write(c->port->ctx, s, strlen(s));
}

static void outf(hwt_cli_t *c, const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof buf) n = (int)sizeof buf - 1;
    c->port->write(c->port->ctx, buf, (size_t)n);
}

static void prompt(hwt_cli_t *c) { out(c, "> "); }

/* ------------------------------------------------------------ formatting */

/* Value of one input as text, e.g. "1", "12.410V", "1234.5Hz". */
static void fmt_input(hwt_cli_t *c, int i, char *buf, size_t n, bool verbose)
{
    const hwt_input_info_t *in = &hwt_inputs[i];
    char v[24];
    switch (in->kind) {
    case HWT_KIND_DIGITAL:
        snprintf(buf, n, "%d", c->port->read_digital(c->port->ctx, (hwt_input_t)i) ? 1 : 0);
        break;
    case HWT_KIND_ANALOG: {
        uint32_t raw = c->port->read_adc_raw(c->port->ctx, (hwt_input_t)i);
        uint32_t pin = hwt_adc_to_mv(raw, HWT_ADC_VREF_MV, HWT_ADC_FULLSCALE);
        uint32_t mv = hwt_scale_mv(pin, in->scale_num, in->scale_den);
        hwt_fmt_volts(v, sizeof v, mv);
        if (verbose) {
            char p[16];
            hwt_fmt_volts(p, sizeof p, pin);
            snprintf(buf, n, "%sV (pin %sV, raw %lu)", v, p, (unsigned long)raw);
        } else {
            snprintf(buf, n, "%sV", v);
        }
        break;
    }
    case HWT_KIND_FREQ:
    default:
        hwt_fmt_hz(v, sizeof v, c->port->read_freq_mhz(c->port->ctx, (hwt_input_t)i));
        snprintf(buf, n, "%sHz", v);
        break;
    }
}

static const char *onoff(bool b) { return b ? "ON" : "off"; }

/* -------------------------------------------------------------- commands */

static int ieq(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
        if (!x) return 1;
    }
}

static void cmd_help(hwt_cli_t *c)
{
    out(c,
        "Commands:\r\n"
        "  status | s               show every output and input once\r\n"
        "  set <out> on|off         drive an output (air needs 'on' twice)\r\n"
        "  toggle | t <out>         flip an output\r\n"
        "  off                      all outputs off\r\n"
        "  pwm <out> <duty%> [hz]   PWM output (pump), e.g. pwm pump 30 1000\r\n"
        "  show <in|group> ...      toggle live display; groups:\r\n"
        "                           all none digital analog freq outputs\r\n"
        "  show                     list live displays\r\n"
        "  rate <ms>                live display period (50..10000)\r\n"
        "  list                     names and pins\r\n"
        "  info                     build, flash CRC, reset cause, UID\r\n"
        "  reset                    software reset\r\n"
        "  can                      CAN status (bit rate, errors, counters)\r\n"
        "  can send <id> [bytes]    send one frame, hex: can send 123 01 02 FF\r\n"
        "  can every <ms> <id> [bytes]  send repeatedly (no bytes = counter)\r\n"
        "  can every off            stop repeating\r\n"
        "  can mon [on|off]         print received frames\r\n"
        "  can selftest [ext]       loopback test without a second node\r\n"
        "  can reset                restart FDCAN (recovers bus-off)\r\n"
        "  Ctrl-C                   stop live display, CAN monitor and repeat\r\n");
}

static void cmd_list(hwt_cli_t *c)
{
    out(c, "Outputs:\r\n");
    for (int i = 0; i < HWT_OUT_COUNT; i++)
        outf(c, "  %2d %-9s %-5s %s\r\n", i, hwt_outputs[i].name,
             hwt_outputs[i].pin, hwt_outputs[i].desc);
    out(c, "Inputs:\r\n");
    for (int i = 0; i < HWT_IN_COUNT; i++)
        outf(c, "  %2d %-9s %-5s %s\r\n", i, hwt_inputs[i].name,
             hwt_inputs[i].pin, hwt_inputs[i].desc);
}

static void cmd_status(hwt_cli_t *c)
{
    char v[64];
    out(c, "Outputs:\r\n");
    for (int i = 0; i < HWT_OUT_COUNT; i++) {
        bool on = c->port->get_output(c->port->ctx, (hwt_output_t)i);
        if (hwt_outputs[i].pwm) {
            uint32_t d = 0, hz = 0;
            c->port->get_pwm(c->port->ctx, (hwt_output_t)i, &d, &hz);
            outf(c, "  %-9s %-3s  %lu%% @ %lu Hz  (%s)\r\n", hwt_outputs[i].name, onoff(on),
                 (unsigned long)d, (unsigned long)hz, hwt_outputs[i].pin);
        } else {
            outf(c, "  %-9s %-3s  (%s)\r\n", hwt_outputs[i].name, onoff(on),
                 hwt_outputs[i].pin);
        }
    }
    out(c, "Inputs:\r\n");
    for (int i = 0; i < HWT_IN_COUNT; i++) {
        fmt_input(c, i, v, sizeof v, true);
        outf(c, "  %-9s %s  (%s)\r\n", hwt_inputs[i].name, v, hwt_inputs[i].pin);
    }
}

static void drive(hwt_cli_t *c, int o, bool on)
{
    uint32_t now = c->port->millis(c->port->ctx);

    if (on && hwt_outputs[o].guarded &&
        !c->port->get_output(c->port->ctx, (hwt_output_t)o)) {
        if (!c->armed[o] || (uint32_t)(now - c->armed_ms[o]) > HWT_CLI_ARM_WINDOW_MS) {
            c->armed[o] = true;
            c->armed_ms[o] = now;
            outf(c, "!! %s: %s\r\n!! Repeat the command within %lu s to confirm.\r\n",
                 hwt_outputs[o].name, hwt_outputs[o].desc,
                 (unsigned long)(HWT_CLI_ARM_WINDOW_MS / 1000u));
            return;
        }
    }
    c->armed[o] = false;
    c->port->set_output(c->port->ctx, (hwt_output_t)o, on);
    outf(c, "%s -> %s\r\n", hwt_outputs[o].name,
         onoff(c->port->get_output(c->port->ctx, (hwt_output_t)o)));
}

static int parse_u32(const char *s, uint32_t *v);

static void cmd_pwm(hwt_cli_t *c, int argc, char **argv)
{
    uint32_t duty, hz, cur_duty;
    if (argc < 3 || argc > 4 || !parse_u32(argv[2], &duty) || duty > 100u) {
        out(c, "usage: pwm <out> <duty 0..100> [hz]\r\n");
        return;
    }
    int o = hwt_find_output(argv[1]);
    if (o < 0) { outf(c, "unknown output '%s' (try 'list')\r\n", argv[1]); return; }
    if (!hwt_outputs[o].pwm) { outf(c, "%s is not a PWM output\r\n", hwt_outputs[o].name); return; }
    c->port->get_pwm(c->port->ctx, (hwt_output_t)o, &cur_duty, &hz);
    if (argc == 4 && (!parse_u32(argv[3], &hz) || hz < HWT_PWM_MIN_HZ || hz > HWT_PWM_MAX_HZ)) {
        outf(c, "frequency must be %lu..%lu Hz\r\n", (unsigned long)HWT_PWM_MIN_HZ,
             (unsigned long)HWT_PWM_MAX_HZ);
        return;
    }
    if (hz < HWT_PWM_MIN_HZ || hz > HWT_PWM_MAX_HZ) hz = HWT_PWM_DEF_HZ;
    c->port->set_pwm(c->port->ctx, (hwt_output_t)o, duty, hz);
    c->port->get_pwm(c->port->ctx, (hwt_output_t)o, &duty, &hz);
    outf(c, "%s -> %lu%% @ %lu Hz\r\n", hwt_outputs[o].name, (unsigned long)duty,
         (unsigned long)hz);
}

static int parse_bool(const char *s, bool *v)
{
    if (ieq(s, "on") || ieq(s, "1") || ieq(s, "high")) { *v = true; return 1; }
    if (ieq(s, "off") || ieq(s, "0") || ieq(s, "low")) { *v = false; return 1; }
    return 0;
}

static void cmd_set(hwt_cli_t *c, int argc, char **argv)
{
    bool v;
    if (argc != 3 || !parse_bool(argv[2], &v)) {
        out(c, "usage: set <out> on|off\r\n");
        return;
    }
    int o = hwt_find_output(argv[1]);
    if (o < 0) { outf(c, "unknown output '%s' (try 'list')\r\n", argv[1]); return; }
    drive(c, o, v);
}

static void cmd_toggle(hwt_cli_t *c, int argc, char **argv)
{
    if (argc != 2) { out(c, "usage: toggle <out>\r\n"); return; }
    int o = hwt_find_output(argv[1]);
    if (o < 0) { outf(c, "unknown output '%s' (try 'list')\r\n", argv[1]); return; }
    drive(c, o, !c->port->get_output(c->port->ctx, (hwt_output_t)o));
}

static void all_off(hwt_cli_t *c)
{
    for (int i = 0; i < HWT_OUT_COUNT; i++) {
        c->port->set_output(c->port->ctx, (hwt_output_t)i, false);
        c->armed[i] = false;
    }
}

static uint32_t kind_mask(hwt_kind_t k)
{
    uint32_t m = 0;
    for (int i = 0; i < HWT_IN_COUNT; i++)
        if (hwt_inputs[i].kind == k) m |= 1u << i;
    return m;
}

static void show_list(hwt_cli_t *c)
{
    if (!c->show_mask && !c->show_outputs) {
        out(c, "live display: off  (show <in> to add)\r\n");
        return;
    }
    out(c, "live display:");
    for (int i = 0; i < HWT_IN_COUNT; i++)
        if (c->show_mask & (1u << i)) outf(c, " %s", hwt_inputs[i].name);
    if (c->show_outputs) out(c, " outputs");
    outf(c, "  every %lu ms\r\n", (unsigned long)c->period_ms);
}

static void cmd_show(hwt_cli_t *c, int argc, char **argv)
{
    for (int a = 1; a < argc; a++) {
        const char *t = argv[a];
        uint32_t m = 0;
        if (ieq(t, "all"))          { c->show_mask = ALL_MASK; continue; }
        if (ieq(t, "none"))         { c->show_mask = 0; c->show_outputs = false; continue; }
        if (ieq(t, "outputs"))      { c->show_outputs = !c->show_outputs; continue; }
        if (ieq(t, "digital"))      m = kind_mask(HWT_KIND_DIGITAL);
        else if (ieq(t, "analog"))  m = kind_mask(HWT_KIND_ANALOG);
        else if (ieq(t, "freq"))    m = kind_mask(HWT_KIND_FREQ);
        else {
            int i = hwt_find_input(t);
            if (i < 0) { outf(c, "unknown input '%s' (try 'list')\r\n", t); continue; }
            m = 1u << i;
        }
        /* group: on if any member is off, else all off */
        if ((c->show_mask & m) == m) c->show_mask &= ~m;
        else c->show_mask |= m;
    }
    c->last_disp_ms = c->port->millis(c->port->ctx) - c->period_ms; /* show now */
    show_list(c);
}

static int parse_u32(const char *s, uint32_t *v)
{
    uint32_t r = 0;
    if (!*s) return 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return 0;
        if (r > 100000000u) return 0;
        r = r * 10u + (uint32_t)(*s - '0');
    }
    *v = r;
    return 1;
}

static void cmd_rate(hwt_cli_t *c, int argc, char **argv)
{
    uint32_t v;
    if (argc != 2 || !parse_u32(argv[1], &v) ||
        v < HWT_CLI_PERIOD_MIN_MS || v > HWT_CLI_PERIOD_MAX_MS) {
        outf(c, "usage: rate <%lu..%lu ms>\r\n", (unsigned long)HWT_CLI_PERIOD_MIN_MS,
             (unsigned long)HWT_CLI_PERIOD_MAX_MS);
        return;
    }
    c->period_ms = v;
    outf(c, "rate %lu ms\r\n", (unsigned long)v);
}

static void cmd_info(hwt_cli_t *c)
{
    hwt_sysinfo_t s;
    char rst[48];
    memset(&s, 0, sizeof s);
    c->port->get_info(c->port->ctx, &s);
    hwt_fmt_reset_flags(rst, sizeof rst, s.reset_flags);
    outf(c, "build     : %s\r\n", s.build ? s.build : "?");
    outf(c, "image     : 0x%08lX, %lu bytes, crc32 0x%08lX\r\n",
         (unsigned long)s.image_addr, (unsigned long)s.image_size,
         (unsigned long)s.image_crc32);
    outf(c, "sysclk    : %lu Hz from %s\r\n", (unsigned long)s.sysclk_hz,
         s.clock ? s.clock : "?");
    outf(c, "reset     : %s\r\n", rst);
    outf(c, "uid       : %08lX-%08lX-%08lX\r\n", (unsigned long)s.uid[0],
         (unsigned long)s.uid[1], (unsigned long)s.uid[2]);
    outf(c, "air fault : %lu\r\n", (unsigned long)s.air_faults);
}

/* ------------------------------------------------------------------ CAN */

static const char *can_send_err(int rc)
{
    switch (rc) {
    case -1: return "TX FIFO full (nobody is acknowledging? see 'can')";
    case -2: return "bus-off (try 'can reset')";
    case -3: return "CAN not running";
    default: return "error";
    }
}

static const char *can_mode_name(hwt_can_mode_t m)
{
    switch (m) {
    case HWT_CAN_LOOP_INTERNAL: return "internal loopback";
    case HWT_CAN_LOOP_EXTERNAL: return "external loopback";
    default:                    return "normal";
    }
}

static void can_status(hwt_cli_t *c)
{
    hwt_can_status_t s;
    memset(&s, 0, sizeof s);
    c->port->can_status(c->port->ctx, &s);
    if (!s.running) {
        out(c, "CAN: not running (FDCAN init failed, see the boot message)\r\n");
        return;
    }
    uint32_t br = hwt_can_bitrate(s.kernel_hz, &s.timing);
    uint32_t sp = hwt_can_sample_permille(&s.timing);
    outf(c, "mode      : %s\r\n", can_mode_name(s.mode));
    outf(c, "bit rate  : %lu bit/s, sample point %lu.%lu %%, clock %lu Hz\r\n",
         (unsigned long)br, (unsigned long)(sp / 10u), (unsigned long)(sp % 10u),
         (unsigned long)s.kernel_hz);
    outf(c, "timing    : prescaler %lu, seg1 %lu, seg2 %lu, sjw %lu%s\r\n",
         (unsigned long)s.timing.prescaler, (unsigned long)s.timing.seg1,
         (unsigned long)s.timing.seg2, (unsigned long)s.timing.sjw,
         s.timing_fixed ? "  (.ioc timing was wrong, replaced)" : "");
    if (br != HWT_CAN_BITRATE)
        outf(c, "!! bit rate is not %lu, the car bus will not talk to this board\r\n",
             (unsigned long)HWT_CAN_BITRATE);
    outf(c, "state     : %s, TEC %lu, REC %lu\r\n",
         s.bus_off ? "BUS-OFF" : s.passive ? "error passive" : s.warning ? "warning" : "ok",
         (unsigned long)s.tec, (unsigned long)s.rec);
    outf(c, "last error: %s (%lu errors)\r\n", hwt_can_lec_name(s.last_lec),
         (unsigned long)s.errors);
    outf(c, "tx        : %lu sent, %lu waiting\r\n", (unsigned long)s.tx_done,
         (unsigned long)s.tx_pending);
    outf(c, "rx        : %lu received, %lu lost%s\r\n", (unsigned long)c->can_rx,
         (unsigned long)s.rx_lost, c->can_mon ? "" : "  (can mon on to print them)");
    if (c->per_on)
        outf(c, "repeat    : every %lu ms, %lu sent, %lu failed\r\n",
             (unsigned long)c->per_ms, (unsigned long)c->per_count,
             (unsigned long)c->per_fail);
    if (s.last_lec == 3u)
        out(c, "hint      : frames are not being acknowledged. Check the other node is on,\r\n"
               "            at 250 kbit/s, CANH/CANL not swapped, 120 ohm at each end.\r\n");
}

static void can_send_one(hwt_cli_t *c, int argc, char **argv)
{
    hwt_can_frame_t f;
    char b[48];
    int rc = hwt_can_parse(argc, argv, &f);
    if (rc) { outf(c, "can send: %s\r\n", hwt_can_parse_error(rc)); return; }
    rc = c->port->can_send(c->port->ctx, &f);
    hwt_can_fmt(b, sizeof b, &f);
    if (rc) outf(c, "TX %s  FAILED: %s\r\n", b, can_send_err(rc));
    else    outf(c, "TX %s\r\n", b);
}

static void can_every(hwt_cli_t *c, int argc, char **argv)
{
    uint32_t ms;
    if (argc >= 1 && ieq(argv[0], "off")) {
        c->per_on = false;
        out(c, "can repeat off\r\n");
        return;
    }
    if (argc < 2 || !parse_u32(argv[0], &ms) || ms < 1u || ms > 60000u) {
        out(c, "usage: can every <1..60000 ms> <id> [bytes]   |   can every off\r\n");
        return;
    }
    int rc = hwt_can_parse(argc - 1, argv + 1, &c->per_frame);
    if (rc) { outf(c, "can every: %s\r\n", hwt_can_parse_error(rc)); return; }
    c->per_counter = (argc == 2);
    if (c->per_counter) c->per_frame.len = 4;
    c->per_ms = ms;
    c->per_count = c->per_fail = 0;
    c->per_last = c->port->millis(c->port->ctx) - ms; /* first one now */
    c->per_on = true;
    char b[48];
    hwt_can_fmt(b, sizeof b, &c->per_frame);
    outf(c, "sending %s every %lu ms%s\r\n", b, (unsigned long)ms,
         c->per_counter ? " (bytes 0-3 = counter)" : "");
}

static void can_selftest(hwt_cli_t *c, bool ext)
{
    static const hwt_can_frame_t pattern = {0x7AB, false, 8, {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x23, 0x45, 0x67}};
    hwt_can_mode_t m = ext ? HWT_CAN_LOOP_EXTERNAL : HWT_CAN_LOOP_INTERNAL;
    if (!c->port->can_set_mode(c->port->ctx, m)) {
        out(c, "self-test: could not switch FDCAN to loopback\r\n");
        c->port->can_set_mode(c->port->ctx, HWT_CAN_NORMAL);
        return;
    }
    c->st_frame = pattern;
    int rc = c->port->can_send(c->port->ctx, &c->st_frame);
    if (rc) {
        outf(c, "self-test FAIL: send: %s\r\n", can_send_err(rc));
        c->port->can_set_mode(c->port->ctx, HWT_CAN_NORMAL);
        return;
    }
    c->st_mode = m;
    c->st_state = 1;
    c->st_t0 = c->port->millis(c->port->ctx);
    outf(c, "self-test (%s) running...\r\n", can_mode_name(m));
}

static void cmd_can(hwt_cli_t *c, int argc, char **argv)
{
    const char *sub = argc >= 2 ? argv[1] : "status";
    if (ieq(sub, "status") || ieq(sub, "s"))  { can_status(c); return; }
    if (ieq(sub, "send") || ieq(sub, "tx"))   { can_send_one(c, argc - 2, argv + 2); return; }
    if (ieq(sub, "every"))                    { can_every(c, argc - 2, argv + 2); return; }
    if (ieq(sub, "mon")) {
        bool v = !c->can_mon;
        if (argc >= 3 && !parse_bool(argv[2], &v)) { out(c, "usage: can mon [on|off]\r\n"); return; }
        c->can_mon = v;
        outf(c, "can monitor %s\r\n", v ? "on" : "off");
        return;
    }
    if (ieq(sub, "selftest") || ieq(sub, "test")) {
        can_selftest(c, argc >= 3 && ieq(argv[2], "ext"));
        return;
    }
    if (ieq(sub, "reset")) {
        c->st_state = 0;
        bool ok = c->port->can_set_mode(c->port->ctx, HWT_CAN_NORMAL);
        out(c, ok ? "CAN restarted\r\n" : "CAN restart FAILED\r\n");
        return;
    }
    outf(c, "unknown can command '%s' (type help)\r\n", sub);
}

static void can_queue(hwt_cli_t *c, const hwt_can_frame_t *f)
{
    uint32_t next = (c->can_q_head + 1u) % HWT_CLI_CANQ;
    if (next == c->can_q_tail) { c->can_q_drop++; return; }
    c->can_q[c->can_q_head] = *f;
    c->can_q_head = next;
}

static void can_poll(hwt_cli_t *c, uint32_t now)
{
    hwt_can_frame_t f;
    char b[48];

    for (int n = 0; n < 32 && c->port->can_recv(c->port->ctx, &f); n++) {
        if (c->st_state == 1 && hwt_can_equal(&f, &c->st_frame)) {
            c->st_state = 2; /* pass, reported below */
            continue;
        }
        c->can_rx++;
        if (c->can_mon) can_queue(c, &f);
    }

    if (c->st_state == 2 || (c->st_state == 1 && (uint32_t)(now - c->st_t0) > HWT_CLI_SELFTEST_MS)) {
        bool pass = c->st_state == 2;
        c->port->can_set_mode(c->port->ctx, HWT_CAN_NORMAL);
        c->st_state = 0;
        outf(c, "\r\nself-test (%s): %s\r\n> ", can_mode_name(c->st_mode),
             pass ? "PASS, frame came back" : "FAIL, frame did not come back");
        if (c->len) c->port->write(c->port->ctx, c->line, c->len);
    }

    if (c->per_on && c->st_state == 0 && (uint32_t)(now - c->per_last) >= c->per_ms) {
        c->per_last = now;
        if (c->per_counter) {
            uint32_t v = c->per_count;
            c->per_frame.data[0] = (uint8_t)(v >> 24);
            c->per_frame.data[1] = (uint8_t)(v >> 16);
            c->per_frame.data[2] = (uint8_t)(v >> 8);
            c->per_frame.data[3] = (uint8_t)v;
        }
        if (c->port->can_send(c->port->ctx, &c->per_frame) == 0) c->per_count++;
        else c->per_fail++;
    }

    if (c->len) return; /* typing: keep frames queued */
    while (c->can_q_tail != c->can_q_head) {
        hwt_can_fmt(b, sizeof b, &c->can_q[c->can_q_tail]);
        c->can_q_tail = (c->can_q_tail + 1u) % HWT_CLI_CANQ;
        outf(c, "\r%lu.%03lu RX %s\r\n> ", (unsigned long)(now / 1000u),
             (unsigned long)(now % 1000u), b);
    }
    if (c->can_q_drop) {
        outf(c, "\r(%lu received frames not shown, too many)\r\n> ", (unsigned long)c->can_q_drop);
        c->can_q_drop = 0;
    }
}

void hwt_cli_exec(hwt_cli_t *c, const char *line)
{
    char buf[HWT_CLI_LINE_MAX];
    char *argv[HWT_CLI_ARGS_MAX];
    int argc = 0;

    strncpy(buf, line, sizeof buf - 1);
    buf[sizeof buf - 1] = '\0';

    for (char *p = buf; *p && argc < HWT_CLI_ARGS_MAX;) {
        while (*p == ' ' || *p == '\t') *p++ = '\0';
        if (!*p) break;
        argv[argc++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
    }
    if (argc == 0) return;

    const char *cmd = argv[0];
    if (ieq(cmd, "help") || ieq(cmd, "?") || ieq(cmd, "h")) cmd_help(c);
    else if (ieq(cmd, "status") || ieq(cmd, "s"))           cmd_status(c);
    else if (ieq(cmd, "list") || ieq(cmd, "ls"))            cmd_list(c);
    else if (ieq(cmd, "set"))                               cmd_set(c, argc, argv);
    else if (ieq(cmd, "toggle") || ieq(cmd, "t"))           cmd_toggle(c, argc, argv);
    else if (ieq(cmd, "off"))                               { all_off(c); out(c, "all outputs off\r\n"); }
    else if (ieq(cmd, "show"))                              cmd_show(c, argc, argv);
    else if (ieq(cmd, "pwm"))                               cmd_pwm(c, argc, argv);
    else if (ieq(cmd, "rate"))                              cmd_rate(c, argc, argv);
    else if (ieq(cmd, "info"))                              cmd_info(c);
    else if (ieq(cmd, "can"))                               cmd_can(c, argc, argv);
    else if (ieq(cmd, "reset")) {
        all_off(c);
        out(c, "resetting...\r\n");
        c->port->system_reset(c->port->ctx);
    } else {
        outf(c, "unknown command '%s' (type help)\r\n", cmd);
    }
}

/* ----------------------------------------------------------- line input */

void hwt_cli_init(hwt_cli_t *c, const hwt_port_t *port)
{
    memset(c, 0, sizeof *c);
    c->port = port;
    c->period_ms = HWT_CLI_PERIOD_DEF_MS;
    c->last_disp_ms = port->millis(port->ctx);
}

void hwt_cli_banner(hwt_cli_t *c)
{
    out(c, "\r\n=== GLV board hardware test ===\r\n");
    cmd_info(c);
    out(c, "type 'help' for commands\r\n");
    prompt(c);
}

void hwt_cli_rx_char(hwt_cli_t *c, char ch)
{
    char prev = c->prev_char;
    c->prev_char = ch;

    if (ch == '\n' && prev == '\r') return; /* CRLF */
    if (ch == '\r' || ch == '\n') {
        out(c, "\r\n");
        c->line[c->len] = '\0';
        hwt_cli_exec(c, c->line);
        c->len = 0;
        prompt(c);
        return;
    }
    if (ch == 0x03) { /* Ctrl-C */
        c->len = 0;
        c->show_mask = 0;
        c->show_outputs = false;
        c->can_mon = false;
        c->per_on = false;
        out(c, "^C\r\nlive display, CAN monitor and CAN repeat off\r\n");
        prompt(c);
        return;
    }
    if (ch == 0x08 || ch == 0x7F) {
        if (c->len) {
            c->len--;
            out(c, "\b \b");
        }
        return;
    }
    if ((unsigned char)ch < 0x20 || (unsigned char)ch > 0x7E) return;
    if (c->len >= HWT_CLI_LINE_MAX - 1) return;
    c->line[c->len++] = ch;
    c->port->write(c->port->ctx, &ch, 1);
}

void hwt_cli_poll(hwt_cli_t *c)
{
    uint32_t now = c->port->millis(c->port->ctx);
    char line[256];
    char v[48];
    size_t used = 0;

    can_poll(c, now);

    if (!c->show_mask && !c->show_outputs) return;
    if ((uint32_t)(now - c->last_disp_ms) < c->period_ms) return;
    if (c->len) return; /* user is typing: hold the display back */
    c->last_disp_ms = now;

    int w = snprintf(line, sizeof line, "\r%lu.%03lu",
                     (unsigned long)(now / 1000u), (unsigned long)(now % 1000u));
    used = (w > 0) ? (size_t)w : 0;

    for (int i = 0; i < HWT_IN_COUNT && used < sizeof line; i++) {
        if (!(c->show_mask & (1u << i))) continue;
        fmt_input(c, i, v, sizeof v, false);
        w = snprintf(line + used, sizeof line - used, " %s=%s", hwt_inputs[i].name, v);
        if (w > 0) used += (size_t)w;
    }
    if (c->show_outputs && used < sizeof line) {
        w = snprintf(line + used, sizeof line - used, " |");
        if (w > 0) used += (size_t)w;
        for (int i = 0; i < HWT_OUT_COUNT && used < sizeof line; i++) {
            w = snprintf(line + used, sizeof line - used, " %s=%d", hwt_outputs[i].name,
                         c->port->get_output(c->port->ctx, (hwt_output_t)i) ? 1 : 0);
            if (w > 0) used += (size_t)w;
        }
    }
    if (used >= sizeof line) used = sizeof line - 1;
    c->port->write(c->port->ctx, line, used);
    out(c, "\r\n> ");
}
