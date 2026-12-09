#include "tlib.h"
#include "hwt_conv.h"
#include "hwt_board.h"
#include "hwt_port.h"

static void adc_to_mv(void)
{
    CHECK_EQ(hwt_adc_to_mv(0, 3300, 65535), 0);
    CHECK_EQ(hwt_adc_to_mv(65535, 3300, 65535), 3300);
    CHECK_EQ(hwt_adc_to_mv(32768, 3300, 65535), 1650);
    CHECK_EQ(hwt_adc_to_mv(70000, 3300, 65535), 3300); /* clamps */
    CHECK_EQ(hwt_adc_to_mv(100, 3300, 0), 0);
}

static void divider_scaling(void)
{
    /* 12.0 V on a 10k/2.2k divider -> 2.164 V at the pin */
    uint32_t pin = 2164;
    CHECK_EQ(hwt_scale_mv(pin, 122, 22), 12000);
    CHECK_EQ(hwt_scale_mv(1234, 1, 1), 1234);
    CHECK_EQ(hwt_scale_mv(1234, 1, 0), 0);
    /* the board table uses the same divider for GLV battery */
    CHECK_EQ(hwt_inputs[HWT_IN_GLV_BATT].scale_num, 122);
    CHECK_EQ(hwt_inputs[HWT_IN_GLV_BATT].scale_den, 22);
}

static void fmt(void)
{
    char b[32];
    hwt_fmt_volts(b, sizeof b, 12410); CHECK_STR(b, "12.410");
    hwt_fmt_volts(b, sizeof b, 5);     CHECK_STR(b, "0.005");
    hwt_fmt_hz(b, sizeof b, 1234567);  CHECK_STR(b, "1234.6");
    hwt_fmt_hz(b, sizeof b, 0);        CHECK_STR(b, "0.0");
    hwt_fmt_hz(b, sizeof b, 49);       CHECK_STR(b, "0.0");
    hwt_fmt_hz(b, sizeof b, 50);       CHECK_STR(b, "0.1");
    hwt_fmt_reset_flags(b, sizeof b, 0); CHECK_STR(b, "none");
    hwt_fmt_reset_flags(b, sizeof b, HWT_RST_POR | HWT_RST_PIN); CHECK_STR(b, "POR PIN");
    hwt_fmt_reset_flags(b, sizeof b, HWT_RST_IWDG); CHECK_STR(b, "IWDG");
    char tiny[6];
    hwt_fmt_reset_flags(tiny, sizeof tiny, 0x7F); /* must not overflow */
    CHECK(strlen(tiny) < sizeof tiny);
}

static void crc(void)
{
    CHECK_EQ(hwt_crc32(0, "123456789", 9), 0xCBF43926u); /* standard check value */
    uint32_t c = hwt_crc32(0, "1234", 4);
    c = hwt_crc32(c, "56789", 5);
    CHECK_EQ(c, 0xCBF43926u); /* chunked == one shot */
    CHECK_EQ(hwt_crc32(0, "", 0), 0);
}

static void freq_tracker(void)
{
    hwt_freq_t f;
    const uint32_t TICK = 200000000u; /* 200 MHz */
    hwt_freq_init(&f);
    CHECK_EQ(f.mhz, 0);

    /* first window: 11 edges, 1 kHz -> 10 periods of 200000 ticks */
    hwt_freq_update(&f, 11, 1000, 1000 + 10 * 200000u, TICK, 250, 2000);
    CHECK_EQ(f.mhz, 1000000);

    /* next window: 250 edges since last one, still 1 kHz */
    uint32_t last = 1000 + 10 * 200000u;
    hwt_freq_update(&f, 250, last + 200000u, last + 250 * 200000u, TICK, 500, 2000);
    CHECK_EQ(f.mhz, 1000000);

    /* timestamp wrap-around is fine */
    hwt_freq_init(&f);
    hwt_freq_update(&f, 3, 0xFFFFFF00u, 0xFFFFFF00u + 2 * 2000u, TICK, 0, 2000);
    CHECK_EQ(f.mhz, 100000000); /* 100 kHz */

    /* slow signal: 1 edge per window, uses previous window's last edge */
    hwt_freq_init(&f);
    hwt_freq_update(&f, 1, 0, 0, TICK, 0, 2000);
    CHECK_EQ(f.mhz, 0);                       /* no period yet */
    hwt_freq_update(&f, 0, 0, 0, TICK, 250, 2000);
    CHECK_EQ(f.mhz, 0);
    hwt_freq_update(&f, 1, TICK / 2, TICK / 2, TICK, 500, 2000);
    CHECK_EQ(f.mhz, 2000);                    /* 2 Hz */
    hwt_freq_update(&f, 0, 0, 0, TICK, 1000, 2000);
    CHECK_EQ(f.mhz, 2000);                    /* holds within timeout */

    /* signal stops -> reads 0 after timeout */
    hwt_freq_update(&f, 0, 0, 0, TICK, 2600, 2000);
    CHECK_EQ(f.mhz, 0);
    CHECK(!f.ref_valid);
}

static void pwm_calc(void)
{
    uint32_t psc, arr, ccr;
    /* 1 kHz from 200 MHz: 200000 ticks -> prescaler /4, 50000 counts */
    CHECK(hwt_pwm_calc(200000000u, 1000, 30, &psc, &arr, &ccr));
    CHECK_EQ(psc, 3); CHECK_EQ(arr, 49999); CHECK_EQ(ccr, 15000);
    /* 10 kHz fits without prescaler */
    CHECK(hwt_pwm_calc(200000000u, 10000, 50, &psc, &arr, &ccr));
    CHECK_EQ(psc, 0); CHECK_EQ(arr, 19999); CHECK_EQ(ccr, 10000);
    /* 100 % duty -> CCR above ARR (steady high) */
    CHECK(hwt_pwm_calc(200000000u, 10000, 100, &psc, &arr, &ccr));
    CHECK(ccr > arr);
    /* 1 Hz still reachable (16-bit prescaler) */
    CHECK(hwt_pwm_calc(200000000u, 1, 50, &psc, &arr, &ccr));
    { uint64_t t = (uint64_t)(psc + 1) * (arr + 1); CHECK(t > 199800000u && t < 200200000u); } /* within 0.1 % */
    CHECK(!hwt_pwm_calc(200000000u, 0, 50, &psc, &arr, &ccr));
    CHECK(!hwt_pwm_calc(1000u, 1000, 50, &psc, &arr, &ccr));
}

static void board_lookup(void)
{
    CHECK_EQ(hwt_find_output("air"), HWT_OUT_AIR);
    CHECK_EQ(hwt_find_output("RTDS"), HWT_OUT_RTDS);
    CHECK_EQ(hwt_find_output("3"), 3);
    CHECK_EQ(hwt_find_output("99"), -1);
    CHECK_EQ(hwt_find_output("bogus"), -1);
    CHECK_EQ(hwt_find_input("glvbat"), HWT_IN_GLV_BATT);
    CHECK_EQ(hwt_find_input("Prech2"), HWT_IN_PRECH_F2);
    CHECK_EQ(hwt_find_input(""), -1);
    /* names are unique and every table entry is filled */
    for (int i = 0; i < HWT_OUT_COUNT; i++) {
        CHECK(hwt_outputs[i].name != NULL);
        CHECK_EQ(hwt_find_output(hwt_outputs[i].name), i);
    }
    for (int i = 0; i < HWT_IN_COUNT; i++) {
        CHECK(hwt_inputs[i].name != NULL);
        CHECK_EQ(hwt_find_input(hwt_inputs[i].name), i);
    }
    CHECK(hwt_outputs[HWT_OUT_AIR].guarded);
}

void test_conv_all(void)
{
    RUN(adc_to_mv);
    RUN(divider_scaling);
    RUN(fmt);
    RUN(crc);
    RUN(freq_tracker);
    RUN(pwm_calc);
    RUN(board_lookup);
}
