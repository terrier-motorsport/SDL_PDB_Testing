#include "tlib.h"
#include "fake_port.h"
#include "hwt_cli.h"

static hwt_cli_t cli;

static void setup(void)
{
    fake_reset();
    hwt_cli_init(&cli, &fake_port);
    fake_clear_out();
}

static void type(const char *s)
{
    while (*s) hwt_cli_rx_char(&cli, *s++);
}

static void set_and_toggle(void)
{
    setup();
    type("set mc on\r");
    CHECK(fake.outputs[HWT_OUT_MC_EN]);
    CHECK_CONTAINS(fake.out, "mc -> ON");
    type("toggle mc\r");
    CHECK(!fake.outputs[HWT_OUT_MC_EN]);
    type("SET Rtds 1\n");
    CHECK(fake.outputs[HWT_OUT_RTDS]);
    type("t 5\r"); /* by index: tssig */
    CHECK(fake.outputs[HWT_OUT_TSSI_GRN]);
    type("off\r");
    for (int i = 0; i < HWT_OUT_COUNT; i++) CHECK(!fake.outputs[i]);
}

static void bad_input(void)
{
    setup();
    type("set nope on\r");
    CHECK_CONTAINS(fake.out, "unknown output 'nope'");
    fake_clear_out();
    type("set mc maybe\r");
    CHECK_CONTAINS(fake.out, "usage: set");
    fake_clear_out();
    type("frobnicate\r");
    CHECK_CONTAINS(fake.out, "unknown command");
    fake_clear_out();
    type("rate 5\r");
    CHECK_CONTAINS(fake.out, "usage: rate");
    CHECK_EQ(cli.period_ms, HWT_CLI_PERIOD_DEF_MS);
    type("rate 99999999999\r");
    CHECK_EQ(cli.period_ms, HWT_CLI_PERIOD_DEF_MS);
    type("rate 200\r");
    CHECK_EQ(cli.period_ms, 200);
}

static void air_needs_confirmation(void)
{
    setup();
    type("set air on\r");
    CHECK(!fake.outputs[HWT_OUT_AIR]);
    CHECK_EQ(fake.set_calls[HWT_OUT_AIR], 0);
    CHECK_CONTAINS(fake.out, "Repeat the command");
    fake.now_ms += 1000;
    type("set air on\r");
    CHECK(fake.outputs[HWT_OUT_AIR]);

    /* off is never guarded */
    type("set air off\r");
    CHECK(!fake.outputs[HWT_OUT_AIR]);

    /* confirmation expires */
    type("set air on\r");
    fake.now_ms += HWT_CLI_ARM_WINDOW_MS + 1;
    type("set air on\r");
    CHECK(!fake.outputs[HWT_OUT_AIR]); /* re-armed, not on */
    type("toggle air\r");
    CHECK(fake.outputs[HWT_OUT_AIR]);

    /* 'off' disarms */
    type("off\rset air on\r");
    CHECK(!fake.outputs[HWT_OUT_AIR]);
    type("off\rset air on\r");
    CHECK(!fake.outputs[HWT_OUT_AIR]);
}

static void line_editing(void)
{
    setup();
    type("set mx");
    hwt_cli_rx_char(&cli, 0x7F);           /* backspace */
    hwt_cli_rx_char(&cli, 0x08);
    type("mc on\r\n");                      /* CRLF counts once */
    CHECK(fake.outputs[HWT_OUT_MC_EN]);
    /* over-long lines are truncated, not overflowed */
    for (int i = 0; i < 300; i++) hwt_cli_rx_char(&cli, 'x');
    CHECK_EQ(cli.len, HWT_CLI_LINE_MAX - 1);
    type("\r");
    CHECK_EQ(cli.len, 0);
}

static void live_display(void)
{
    setup();
    fake.digital[HWT_IN_VSB] = true;
    fake.adc[HWT_IN_GLV_BATT] = 43000;      /* ~2.165 V pin -> ~12.01 V */
    fake.freq_mhz[HWT_IN_PRECH_F1] = 1234567;
    type("show vsb glvbat prech1\r");
    CHECK_EQ(cli.show_mask, (1u << HWT_IN_VSB) | (1u << HWT_IN_GLV_BATT) | (1u << HWT_IN_PRECH_F1));
    fake_clear_out();

    hwt_cli_poll(&cli);                     /* due immediately after show */
    CHECK_CONTAINS(fake.out, "vsb=1");
    CHECK_CONTAINS(fake.out, "glvbat=12.0");
    CHECK_CONTAINS(fake.out, "prech1=1234.6Hz");
    CHECK(!strstr(fake.out, "tsms="));

    fake_clear_out();
    hwt_cli_poll(&cli);                     /* not due yet */
    CHECK_EQ(fake.out_len, 0);
    fake.now_ms += HWT_CLI_PERIOD_DEF_MS;
    type("se");                             /* typing holds display back */
    fake_clear_out();
    hwt_cli_poll(&cli);
    CHECK_EQ(fake.out_len, 0);
    type("t mc on\r");
    hwt_cli_poll(&cli);
    CHECK_CONTAINS(fake.out, "vsb=1");

    /* toggle one off */
    type("show vsb\r");
    CHECK(!(cli.show_mask & (1u << HWT_IN_VSB)));

    /* groups */
    type("show digital\r");
    for (int i = HWT_IN_VSB; i <= HWT_IN_AMS_FAULT; i++) CHECK(cli.show_mask & (1u << i));
    type("show digital\r");
    for (int i = HWT_IN_VSB; i <= HWT_IN_AMS_FAULT; i++) CHECK(!(cli.show_mask & (1u << i)));
    type("show all\r");
    CHECK_EQ(cli.show_mask, (1u << HWT_IN_COUNT) - 1u);
    type("show outputs\r");
    CHECK(cli.show_outputs);
    fake.now_ms += 10000;
    fake_clear_out();
    hwt_cli_poll(&cli);
    CHECK_CONTAINS(fake.out, "mc=1");
    CHECK_CONTAINS(fake.out, "pump=");

    /* Ctrl-C stops everything */
    hwt_cli_rx_char(&cli, 0x03);
    CHECK_EQ(cli.show_mask, 0);
    CHECK(!cli.show_outputs);
    fake.now_ms += 10000;
    fake_clear_out();
    hwt_cli_poll(&cli);
    CHECK_EQ(fake.out_len, 0);

    type("show bogus\r");
    CHECK_CONTAINS(fake.out, "unknown input 'bogus'");
}

static void status_and_info(void)
{
    setup();
    fake.outputs[HWT_OUT_LAMP_TEST] = true;
    fake.adc[HWT_IN_TEMP] = 65535;
    fake.info.build = "test-build";
    fake.info.image_crc32 = 0xDEADBEEF;
    fake.info.reset_flags = HWT_RST_IWDG;
    type("status\r");
    CHECK_CONTAINS(fake.out, "lamp      ON");
    CHECK_CONTAINS(fake.out, "temp      3.300V (pin 3.300V, raw 65535)");
    fake_clear_out();
    type("info\r");
    CHECK_CONTAINS(fake.out, "test-build");
    CHECK_CONTAINS(fake.out, "0xDEADBEEF");
    CHECK_CONTAINS(fake.out, "reset     : IWDG");
    fake_clear_out();
    type("list\r");
    CHECK_CONTAINS(fake.out, "PE6");
    type("help\r");
    CHECK_CONTAINS(fake.out, "Commands:");
}

static void pwm_output(void)
{
    setup();
    type("pwm pump 30 2000\r");
    CHECK_EQ(fake.duty[HWT_OUT_PUMP], 30);
    CHECK_EQ(fake.hz[HWT_OUT_PUMP], 2000);
    CHECK_CONTAINS(fake.out, "pump -> 30% @ 2000 Hz");
    type("pwm pump 50\r");                 /* keeps current frequency */
    CHECK_EQ(fake.duty[HWT_OUT_PUMP], 50);
    CHECK_EQ(fake.hz[HWT_OUT_PUMP], 2000);
    fake_clear_out();
    type("status\r");
    CHECK_CONTAINS(fake.out, "pump      ON   50% @ 2000 Hz");
    fake_clear_out();
    type("pwm pump 101\r");
    CHECK_CONTAINS(fake.out, "usage: pwm");
    type("pwm pump 10 0\r");
    CHECK_CONTAINS(fake.out, "frequency must be");
    type("pwm mc 50\r");
    CHECK_CONTAINS(fake.out, "mc is not a PWM output");
    CHECK_EQ(fake.duty[HWT_OUT_PUMP], 50);

    /* fresh output with no frequency yet -> default */
    setup();
    type("pwm pump 25\r");
    CHECK_EQ(fake.hz[HWT_OUT_PUMP], HWT_PWM_DEF_HZ);
}

static void reset_turns_outputs_off(void)
{
    setup();
    fake.outputs[HWT_OUT_MC_EN] = true;
    type("reset\r");
    CHECK_EQ(fake.resets, 1);
    CHECK(!fake.outputs[HWT_OUT_MC_EN]);
}

void test_cli_all(void)
{
    RUN(set_and_toggle);
    RUN(bad_input);
    RUN(air_needs_confirmation);
    RUN(line_editing);
    RUN(live_display);
    RUN(status_and_info);
    RUN(pwm_output);
    RUN(reset_turns_outputs_off);
}
