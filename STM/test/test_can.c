#include "tlib.h"
#include "fake_port.h"
#include "hwt_cli.h"
#include "hwt_can.h"

static hwt_cli_t cli;
static void setup(void) { fake_reset(); hwt_cli_init(&cli, &fake_port); fake_clear_out(); }
static void type(const char *s) { while (*s) hwt_cli_rx_char(&cli, *s++); }

static int parse(const char *line, hwt_can_frame_t *f)
{
    static char buf[128];
    char *argv[12];
    int argc = 0;
    strcpy(buf, line);
    for (char *p = strtok(buf, " "); p && argc < 12; p = strtok(NULL, " ")) argv[argc++] = p;
    return hwt_can_parse(argc, argv, f);
}

static void frame_parsing(void)
{
    hwt_can_frame_t f;
    CHECK_EQ(parse("123 01 02 ff", &f), 0);
    CHECK_EQ(f.id, 0x123); CHECK(!f.ext); CHECK_EQ(f.len, 3);
    CHECK_EQ(f.data[0], 1); CHECK_EQ(f.data[2], 0xFF);
    CHECK_EQ(parse("0x7E3", &f), 0);
    CHECK_EQ(f.id, 0x7E3); CHECK_EQ(f.len, 0);
    CHECK_EQ(parse("18FF50E5 A", &f), 0);       /* > 0x7FF -> extended */
    CHECK(f.ext); CHECK_EQ(f.data[0], 0xA);
    CHECK_EQ(parse("100x", &f), 0);             /* forced extended */
    CHECK(f.ext); CHECK_EQ(f.id, 0x100);
    CHECK(parse("12G", &f) < 0);
    CHECK(parse("x", &f) < 0);
    CHECK(parse("3FFFFFFF", &f) < 0);           /* above 29 bits */
    CHECK(parse("123456789", &f) < 0);
    CHECK(parse("123 100", &f) < 0);            /* byte too long */
    CHECK(parse("123 zz", &f) < 0);
    CHECK(parse("1 1 2 3 4 5 6 7 8 9", &f) < 0); /* 9 bytes */
    CHECK(hwt_can_parse(0, NULL, &f) < 0);
}

static void frame_format(void)
{
    char b[48];
    hwt_can_frame_t f = {0x80, false, 2, {0x01, 0xAB}};
    hwt_can_fmt(b, sizeof b, &f);
    CHECK_STR(b, "080 [2] 01 AB");
    hwt_can_frame_t e = {0x18FF50E5, true, 0, {0}};
    hwt_can_fmt(b, sizeof b, &e);
    CHECK_STR(b, "18FF50E5x [0]");
    char tiny[8];
    hwt_can_frame_t full = {0x123, false, 8, {1, 2, 3, 4, 5, 6, 7, 8}};
    hwt_can_fmt(tiny, sizeof tiny, &full);
    CHECK(strlen(tiny) < sizeof tiny);
}

static void bit_timing(void)
{
    hwt_can_timing_t t;
    /* our board: 40 MHz -> 250k, 87.5 % */
    CHECK(hwt_can_timing(40000000u, 250000u, 875u, &t));
    CHECK_EQ(hwt_can_bitrate(40000000u, &t), 250000);
    CHECK_EQ(hwt_can_sample_permille(&t), 875);
    CHECK_EQ(t.prescaler, 10); CHECK_EQ(t.seg1, 13); CHECK_EQ(t.seg2, 2);
    /* Control_Board: 96 MHz, prescaler 16, 20/3 -> 250k 87.5 % */
    hwt_can_timing_t cb = {16, 20, 3, 1};
    CHECK_EQ(hwt_can_bitrate(96000000u, &cb), 250000);
    CHECK_EQ(hwt_can_sample_permille(&cb), 875);
    CHECK(hwt_can_timing(96000000u, 250000u, 875u, &t));
    CHECK_EQ(hwt_can_bitrate(96000000u, &t), 250000);
    CHECK_EQ(hwt_can_sample_permille(&t), 875);
    /* Nucleo-G491 at 170 MHz */
    CHECK(hwt_can_timing(170000000u, 250000u, 875u, &t));
    CHECK_EQ(hwt_can_bitrate(170000000u, &t), 250000);
    CHECK(hwt_can_sample_permille(&t) >= 860 && hwt_can_sample_permille(&t) <= 890);
    /* the broken .ioc value */
    hwt_can_timing_t bad = {16, 1, 1, 1};
    CHECK_EQ(hwt_can_bitrate(40000000u, &bad), 833333);
    CHECK(!hwt_can_timing(0, 250000u, 875u, &t));
    CHECK(!hwt_can_timing(1000000u, 250000u, 875u, &t)); /* too slow a clock */
    CHECK_STR(hwt_can_lec_name(3), "ack (nobody acknowledged)");
}

static void cli_send_and_status(void)
{
    setup();
    type("can send 123 01 02\r");
    CHECK_EQ(fake.can_tx_n, 1);
    CHECK_EQ(fake.can_tx[0].id, 0x123);
    CHECK_CONTAINS(fake.out, "TX 123 [2] 01 02");
    fake.can_send_rc = -1;
    type("can send 7E3\r");
    CHECK_CONTAINS(fake.out, "FAILED: TX FIFO full");
    type("can send zz\r");
    CHECK_CONTAINS(fake.out, "can send: id must be hex");
    fake_clear_out();
    fake.can.last_lec = 3; fake.can.tx_pending = 3; fake.can.tec = 128; fake.can.passive = true;
    type("can\r");
    CHECK_CONTAINS(fake.out, "250000 bit/s, sample point 87.5 %");
    CHECK_CONTAINS(fake.out, "error passive, TEC 128");
    CHECK_CONTAINS(fake.out, "hint");
    CHECK(!strstr(fake.out, "!! bit rate"));
    fake_clear_out();
    fake.can.timing = (hwt_can_timing_t){16, 1, 1, 1};
    type("can status\r");
    CHECK_CONTAINS(fake.out, "!! bit rate is not 250000");
    fake.can.running = false;
    fake_clear_out();
    type("can\r");
    CHECK_CONTAINS(fake.out, "not running");
    type("can bogus\r");
    CHECK_CONTAINS(fake.out, "unknown can command");
}

static void cli_receive_monitor(void)
{
    hwt_can_frame_t f = {0x080, false, 1, {0x55}};
    setup();
    fake_can_inject(&f);
    hwt_cli_poll(&cli);
    CHECK_EQ(cli.can_rx, 1);
    CHECK(!strstr(fake.out, "RX"));        /* monitor off by default */
    type("can mon\r");
    CHECK(cli.can_mon);
    fake_can_inject(&f);
    type("se");                             /* typing holds frames */
    fake_clear_out();
    hwt_cli_poll(&cli);
    CHECK(!strstr(fake.out, "RX"));
    type("t mc\r");
    hwt_cli_poll(&cli);
    CHECK_CONTAINS(fake.out, "RX 080 [1] 55");
    CHECK_EQ(cli.can_rx, 2);
    /* overflow of the display queue is reported, not overrun */
    fake_clear_out();
    type("se");
    for (int i = 0; i < 25; i++) { fake_can_inject(&f); hwt_cli_poll(&cli); }
    type("t mc\r");
    hwt_cli_poll(&cli);
    CHECK_CONTAINS(fake.out, "not shown");
    type("can mon off\r");
    CHECK(!cli.can_mon);
    type("can mon maybe\r");
    CHECK_CONTAINS(fake.out, "usage: can mon");
}

static void cli_periodic(void)
{
    setup();
    type("can every 100 321\r");
    CHECK(cli.per_on);
    hwt_cli_poll(&cli);                     /* first one immediately */
    CHECK_EQ(fake.can_tx_n, 1);
    CHECK_EQ(fake.can_tx[0].len, 4);
    CHECK_EQ(fake.can_tx[0].data[3], 0);
    hwt_cli_poll(&cli);
    CHECK_EQ(fake.can_tx_n, 1);             /* not due */
    fake.now_ms += 100;
    hwt_cli_poll(&cli);
    CHECK_EQ(fake.can_tx_n, 2);
    CHECK_EQ(fake.can_tx[1].data[3], 1);    /* counter */
    fake.can_send_rc = -2;
    fake.now_ms += 100;
    hwt_cli_poll(&cli);
    CHECK_EQ(cli.per_fail, 1);
    fake.can_send_rc = 0;
    type("can every 50 7E3 FF 00\r");       /* fixed payload */
    hwt_cli_poll(&cli);
    CHECK_EQ(fake.can_tx[fake.can_tx_n - 1].len, 2);
    CHECK_EQ(fake.can_tx[fake.can_tx_n - 1].data[0], 0xFF);
    type("can every off\r");
    CHECK(!cli.per_on);
    type("can every 0 123\r");
    CHECK_CONTAINS(fake.out, "usage: can every");
    type("can every 100 321\r");
    hwt_cli_rx_char(&cli, 0x03);            /* Ctrl-C stops it */
    CHECK(!cli.per_on);
}

static void cli_selftest(void)
{
    setup();
    type("can selftest\r");
    CHECK_EQ(fake.can.mode, HWT_CAN_LOOP_INTERNAL);
    hwt_cli_poll(&cli);
    CHECK_CONTAINS(fake.out, "PASS");
    CHECK_EQ(fake.can.mode, HWT_CAN_NORMAL);  /* restored */
    CHECK_EQ(cli.can_rx, 0);                  /* echo not counted as traffic */

    setup();
    fake.can_loop_works = false;
    type("can selftest ext\r");
    CHECK_EQ(fake.can.mode, HWT_CAN_LOOP_EXTERNAL);
    hwt_cli_poll(&cli);
    CHECK(!strstr(fake.out, "PASS"));
    fake.now_ms += HWT_CLI_SELFTEST_MS + 1;
    hwt_cli_poll(&cli);
    CHECK_CONTAINS(fake.out, "FAIL");
    CHECK_EQ(fake.can.mode, HWT_CAN_NORMAL);

    setup();
    fake.can_send_rc = -3;
    type("can selftest\r");
    CHECK_CONTAINS(fake.out, "self-test FAIL");
    CHECK_EQ(fake.can.mode, HWT_CAN_NORMAL);

    setup();
    type("can reset\r");
    CHECK_CONTAINS(fake.out, "CAN restarted");
}

static void info_shows_clock(void)
{
    setup();
    fake.info.clock = "HSE 24 MHz";
    type("info\r");
    CHECK_CONTAINS(fake.out, "from HSE 24 MHz");
}

void test_can_all(void)
{
    RUN(frame_parsing);
    RUN(frame_format);
    RUN(bit_timing);
    RUN(cli_send_and_status);
    RUN(cli_receive_monitor);
    RUN(cli_periodic);
    RUN(cli_selftest);
    RUN(info_shows_clock);
}
