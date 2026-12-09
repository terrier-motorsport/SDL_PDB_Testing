/**
 * hw_board.c - STM32H723 implementation of hwt_port_t (HARDWARE layer).
 *
 * Everything here touches HAL/registers. Pin choices match the schematic
 * (PDB 2026-27 proj 3) and SDL_PDB_Fall2026.ioc. Only CubeMX-generated
 * handles are used; nothing in the generated files is edited except the
 * USER CODE hooks in main.c / stm32h7xx_it.c.
 *
 * AIR+ (PA5, TIM8_CH1N) drives an AC-coupled charge pump. It must only ever
 * see a running PWM; whenever AIR+ is "off" (or on any fault) PA5 is turned
 * into a plain GPIO driven LOW so it can never sit static-high.
 */
#include "hw_board.h"
#include "hw_can.h"
#include "hw_clock.h"
#include "hw_uart.h"
#include "hwt_conv.h"
#include "main.h"
#include <string.h>

extern ADC_HandleTypeDef hadc1;
extern TIM_HandleTypeDef htim2;
extern TIM_HandleTypeDef htim8;
extern TIM_HandleTypeDef htim15;

/* ------------------------------------------------------------ pin tables */

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
} pin_t;

static const pin_t k_out[HWT_OUT_COUNT] = {
    [HWT_OUT_AIR]         = {GPIOA, GPIO_PIN_5},  /* TIM8_CH1N, see air_* */
    [HWT_OUT_MC_EN]       = {GPIOB, GPIO_PIN_8},
    [HWT_OUT_EXTRA]       = {GPIOB, GPIO_PIN_9},
    [HWT_OUT_RTDS]        = {GPIOE, GPIO_PIN_0},
    [HWT_OUT_TSSI_RED]    = {GPIOD, GPIO_PIN_14},
    [HWT_OUT_TSSI_GRN]    = {GPIOD, GPIO_PIN_15},
    [HWT_OUT_LAMP_TEST]   = {GPIOB, GPIO_PIN_14},
    [HWT_OUT_PRECH_FAULT] = {GPIOA, GPIO_PIN_7},
    [HWT_OUT_PUMP]        = {GPIOC, GPIO_PIN_12}, /* TIM15_CH1, see pump_* */
};

static const pin_t k_din[HWT_IN_COUNT] = {
    [HWT_IN_VSB]       = {GPIOE, GPIO_PIN_2},
    [HWT_IN_TSMS]      = {GPIOE, GPIO_PIN_3},
    [HWT_IN_CAN_IMD]   = {GPIOE, GPIO_PIN_4},
    [HWT_IN_AMS_BOTS]  = {GPIOE, GPIO_PIN_5},
    [HWT_IN_IMD_FAULT] = {GPIOE, GPIO_PIN_6},  /* not in .ioc, set up below */
    [HWT_IN_AMS_FAULT] = {GPIOC, GPIO_PIN_2},  /* PC2_C pad, needs switch closed */
};

static const uint32_t k_adc_ch[HWT_IN_COUNT] = {
    [HWT_IN_GLV_BATT] = ADC_CHANNEL_9, /* PB0 */
    [HWT_IN_GLV_PWR]  = ADC_CHANNEL_3, /* PA6 */
    [HWT_IN_ANALOG1]  = ADC_CHANNEL_4, /* PC4 */
    [HWT_IN_ANALOG2]  = ADC_CHANNEL_8, /* PC5 */
    [HWT_IN_TEMP]     = ADC_CHANNEL_5, /* PB1 */
};

/* ---------------------------------------------------------------- AIR+ */

#define AIR_PWM_HZ 10000u

static volatile bool s_air_on;
static uint32_t s_air_faults;

static void air_pin_gpio_low(void)
{
    GPIOA->BSRR = GPIO_BSRR_BR5;
    GPIOA->MODER = (GPIOA->MODER & ~GPIO_MODER_MODE5) | (1u << GPIO_MODER_MODE5_Pos);
}

static void air_pin_af(void)
{
    /* AFRL5 = AF3 (TIM8) was set by HAL_TIM_MspPostInit; just select AF mode */
    GPIOA->MODER = (GPIOA->MODER & ~GPIO_MODER_MODE5) | (2u << GPIO_MODER_MODE5_Pos);
}

static void air_stop(void)
{
    air_pin_gpio_low(); /* pin first, so it is low before the timer lets go */
    TIM8->BDTR &= ~TIM_BDTR_MOE;
    TIM8->CCER &= ~(TIM_CCER_CC1E | TIM_CCER_CC1NE);
    TIM8->CR1 &= ~TIM_CR1_CEN;
    s_air_on = false;
}

static void air_start(void)
{
    uint32_t tim_clk = HAL_RCC_GetPCLK2Freq() * 2u; /* APB2 prescaler is /2 */
    uint32_t arr = tim_clk / AIR_PWM_HZ - 1u;
    TIM8->CR1 &= ~TIM_CR1_CEN;
    TIM8->PSC = 0;
    TIM8->ARR = arr;
    TIM8->CCR1 = (arr + 1u) / 2u; /* 50 % */
    TIM8->CNT = 0;
    TIM8->EGR = TIM_EGR_UG;
    /* air_stop() works on registers, so reset HAL's channel bookkeeping */
    TIM_CHANNEL_N_STATE_SET(&htim8, TIM_CHANNEL_1, HAL_TIM_CHANNEL_STATE_READY);
    if (HAL_TIMEx_PWMN_Start(&htim8, TIM_CHANNEL_1) != HAL_OK) {
        air_stop();
        s_air_faults++;
        return;
    }
    air_pin_af();
    s_air_on = true;
}

/* Main-loop supervision: the pin may only be in AF mode while TIM8 is really
 * counting with MOE set. Anything else -> stop and count a fault. */
static void air_supervise(void)
{
    bool af = ((GPIOA->MODER & GPIO_MODER_MODE5) >> GPIO_MODER_MODE5_Pos) == 2u;
    bool running = (TIM8->CR1 & TIM_CR1_CEN) && (TIM8->BDTR & TIM_BDTR_MOE) &&
                   (TIM8->CCER & TIM_CCER_CC1NE) && TIM8->ARR > 1u;
    if (s_air_on) {
        if (!running || !af) {
            air_stop();
            s_air_faults++;
        }
    } else if (af || (TIM8->CR1 & TIM_CR1_CEN)) {
        air_stop();
    }
}

/* ------------------------------------------------------- Pump(Backup) */

static uint32_t s_pump_duty;              /* 0..100 % */
static uint32_t s_pump_hz = HWT_PWM_DEF_HZ;

static void pump_pin_gpio_low(void)
{
    GPIOC->BSRR = GPIO_BSRR_BR12;
    GPIOC->MODER = (GPIOC->MODER & ~GPIO_MODER_MODE12) | (1u << GPIO_MODER_MODE12_Pos);
}

static void pump_stop(void)
{
    pump_pin_gpio_low();
    TIM15->BDTR &= ~TIM_BDTR_MOE;
    TIM15->CCER &= ~TIM_CCER_CC1E;
    TIM15->CR1 &= ~TIM_CR1_CEN;
    s_pump_duty = 0;
}

static void pump_set(uint32_t duty, uint32_t hz)
{
    uint32_t psc, arr, ccr;
    uint32_t tim_clk = HAL_RCC_GetPCLK2Freq() * 2u; /* TIM15 on APB2, /2 -> x2 */

    if (hz < HWT_PWM_MIN_HZ || hz > HWT_PWM_MAX_HZ) hz = HWT_PWM_DEF_HZ;
    s_pump_hz = hz;
    if (duty == 0u || !hwt_pwm_calc(tim_clk, hz, duty, &psc, &arr, &ccr)) {
        pump_stop();
        return;
    }
    TIM15->PSC = psc;
    TIM15->ARR = arr;
    TIM15->CCR1 = ccr;
    if (!(TIM15->CR1 & TIM_CR1_CEN)) {
        TIM15->CNT = 0;
        TIM15->EGR = TIM_EGR_UG; /* load PSC now */
        TIM_CHANNEL_STATE_SET(&htim15, TIM_CHANNEL_1, HAL_TIM_CHANNEL_STATE_READY);
        if (HAL_TIM_PWM_Start(&htim15, TIM_CHANNEL_1) != HAL_OK) {
            pump_stop();
            return;
        }
    }
    GPIOC->MODER = (GPIOC->MODER & ~GPIO_MODER_MODE12) | (2u << GPIO_MODER_MODE12_Pos); /* AF2 */
    s_pump_duty = duty > 100u ? 100u : duty;
}

/* --------------------------------------------------- frequency capture */

typedef struct {
    volatile uint32_t edges;
    volatile uint32_t first;
    volatile uint32_t last;
} edge_acc_t;

#define FREQ_CH 2
#define FREQ_WINDOW_MS  250u
#define FREQ_TIMEOUT_MS 2000u

static edge_acc_t s_acc[FREQ_CH];
static hwt_freq_t s_freq[FREQ_CH];
static uint32_t s_freq_tick_hz[FREQ_CH];
static uint32_t s_freq_last_ms;

static inline void acc_edge(edge_acc_t *a, uint32_t ts)
{
    if (a->edges == 0u) a->first = ts;
    a->last = ts;
    a->edges++;
}

/* NOTE: the TIM2 interrupt is not enabled in the .ioc, so the handler lives
 * here. If you enable it in CubeMX, delete this to avoid a duplicate-symbol
 * link error. */
void TIM2_IRQHandler(void)
{
    uint32_t sr = TIM2->SR;
    if (sr & TIM_SR_CC1IF) acc_edge(&s_acc[0], TIM2->CCR1); /* read clears flag */
    if (sr & TIM_SR_CC2IF) acc_edge(&s_acc[1], TIM2->CCR2);
    TIM2->SR = ~(sr & (TIM_SR_CC1OF | TIM_SR_CC2OF | TIM_SR_UIF));
}

static void freq_init(void)
{
    s_freq_tick_hz[0] = s_freq_tick_hz[1] = HAL_RCC_GetPCLK1Freq() * 2u; /* TIM2 */
    for (int i = 0; i < FREQ_CH; i++) hwt_freq_init(&s_freq[i]);

    /* light digital filter: 8 samples at fCK_INT (40 ns) */
    TIM2->CCMR1 = (TIM2->CCMR1 & ~(TIM_CCMR1_IC1F | TIM_CCMR1_IC2F)) |
                  (3u << TIM_CCMR1_IC1F_Pos) | (3u << TIM_CCMR1_IC2F_Pos);

    HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_1);
    HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_2);

    HAL_NVIC_SetPriority(TIM2_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(TIM2_IRQn);
    s_freq_last_ms = HAL_GetTick();
}

static void freq_service(uint32_t now)
{
    if ((uint32_t)(now - s_freq_last_ms) < FREQ_WINDOW_MS) return;
    s_freq_last_ms = now;
    for (int i = 0; i < FREQ_CH; i++) {
        uint32_t e, f, l;
        __disable_irq();
        e = s_acc[i].edges;
        f = s_acc[i].first;
        l = s_acc[i].last;
        s_acc[i].edges = 0;
        __enable_irq();
        hwt_freq_update(&s_freq[i], e, f, l, s_freq_tick_hz[i], now, FREQ_TIMEOUT_MS);
    }
}

/* ------------------------------------------------------------------ ADC */

static void adc_init(void)
{
    /* The .ioc runs ADC1 from a 96 MHz kernel clock with DMA data management
     * and 1.5-cycle sampling. For polled single reads we re-init with a
     * /4 prescaler (24 MHz, inside the 16-bit spec), DR data management,
     * and use a long sample time per channel (10k/2.2k dividers). */
    hadc1.Init.ClockPrescaler = ADC_CLOCK_ASYNC_DIV4;
    hadc1.Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;
    hadc1.Init.Overrun = ADC_OVR_DATA_OVERWRITTEN;

    /* ADC kernel clock = PLL2P = 40 MHz from whichever oscillator we got
     * (the .ioc values assume HSE; on the HSI fallback they would give 53 MHz) */
    RCC_PeriphCLKInitTypeDef pc = {0};
    pc.PeriphClockSelection = RCC_PERIPHCLK_ADC;
    pc.AdcClockSelection = RCC_ADCCLKSOURCE_PLL2;
    pc.PLL2.PLL2M = hw_clock_on_hse() ? 3 : 2;   /* 24/3 or 32/2 */
    pc.PLL2.PLL2N = hw_clock_on_hse() ? 30 : 15; /* -> 240 MHz VCO */
    pc.PLL2.PLL2P = 6;                           /* -> 40 MHz */
    pc.PLL2.PLL2Q = 2;
    pc.PLL2.PLL2R = 2;
    pc.PLL2.PLL2RGE = RCC_PLL2VCIRANGE_3;
    pc.PLL2.PLL2VCOSEL = RCC_PLL2VCOWIDE;
    pc.PLL2.PLL2FRACN = 0;
    if (HAL_RCCEx_PeriphCLKConfig(&pc) != HAL_OK) Error_Handler();

    if (HAL_ADC_Init(&hadc1) != HAL_OK) Error_Handler();
    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_CALIB_OFFSET_LINEARITY,
                                    ADC_SINGLE_ENDED) != HAL_OK)
        Error_Handler();
}

static uint32_t adc_read(uint32_t channel)
{
    ADC_ChannelConfTypeDef c = {0};
    uint32_t sum = 0;
    const int n = 8;

    c.Channel = channel;
    c.Rank = ADC_REGULAR_RANK_1;
    c.SamplingTime = ADC_SAMPLETIME_64CYCLES_5;
    c.SingleDiff = ADC_SINGLE_ENDED;
    c.OffsetNumber = ADC_OFFSET_NONE;
    if (HAL_ADC_ConfigChannel(&hadc1, &c) != HAL_OK) return 0;

    for (int k = 0; k < n; k++) {
        if (HAL_ADC_Start(&hadc1) != HAL_OK) return 0;
        if (HAL_ADC_PollForConversion(&hadc1, 5) != HAL_OK) {
            HAL_ADC_Stop(&hadc1);
            return 0;
        }
        sum += HAL_ADC_GetValue(&hadc1);
    }
    HAL_ADC_Stop(&hadc1);
    return (sum + n / 2) / n;
}

/* ------------------------------------------------------- port functions */

static void p_write(void *ctx, const char *s, size_t n) { (void)ctx; hw_uart_write(s, n); }
static uint32_t p_millis(void *ctx) { (void)ctx; return HAL_GetTick(); }

static void p_set_output(void *ctx, hwt_output_t o, bool on)
{
    (void)ctx;
    if (o >= HWT_OUT_COUNT) return;
    if (o == HWT_OUT_AIR) {
        if (on) air_start(); else air_stop();
        return;
    }
    if (o == HWT_OUT_PUMP) {
        pump_set(on ? 100u : 0u, s_pump_hz);
        return;
    }
    HAL_GPIO_WritePin(k_out[o].port, k_out[o].pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static bool p_get_output(void *ctx, hwt_output_t o)
{
    (void)ctx;
    if (o >= HWT_OUT_COUNT) return false;
    if (o == HWT_OUT_AIR) return s_air_on;
    if (o == HWT_OUT_PUMP) return s_pump_duty > 0u;
    /* ODR = what we are commanding */
    return (k_out[o].port->ODR & k_out[o].pin) != 0u;
}

static void p_set_pwm(void *ctx, hwt_output_t o, uint32_t duty, uint32_t hz)
{
    (void)ctx;
    if (o == HWT_OUT_PUMP) pump_set(duty, hz);
}

static void p_get_pwm(void *ctx, hwt_output_t o, uint32_t *duty, uint32_t *hz)
{
    (void)ctx;
    *duty = (o == HWT_OUT_PUMP) ? s_pump_duty : 0u;
    *hz = (o == HWT_OUT_PUMP) ? s_pump_hz : 0u;
}

static bool p_read_digital(void *ctx, hwt_input_t i)
{
    (void)ctx;
    if (i >= HWT_IN_COUNT || !k_din[i].port) return false;
    return HAL_GPIO_ReadPin(k_din[i].port, k_din[i].pin) == GPIO_PIN_SET;
}

static uint32_t p_read_adc_raw(void *ctx, hwt_input_t i)
{
    (void)ctx;
    if (i >= HWT_IN_COUNT || hwt_inputs[i].kind != HWT_KIND_ANALOG) return 0;
    return adc_read(k_adc_ch[i]);
}

static uint32_t p_read_freq_mhz(void *ctx, hwt_input_t i)
{
    (void)ctx;
    switch (i) {
    case HWT_IN_PRECH_F1: return s_freq[0].mhz;
    case HWT_IN_PRECH_F2: return s_freq[1].mhz;
    default:              return 0;
    }
}

static uint32_t s_reset_flags;
extern uint32_t _sidata, _sdata, _edata; /* from STM32H723xx_FLASH.ld */

static void p_get_info(void *ctx, hwt_sysinfo_t *s)
{
    (void)ctx;
    memset(s, 0, sizeof *s);
    s->build = __DATE__ " " __TIME__;
    s->clock = hw_clock_source();
    s->uid[0] = HAL_GetUIDw0();
    s->uid[1] = HAL_GetUIDw1();
    s->uid[2] = HAL_GetUIDw2();
    s->sysclk_hz = HAL_RCC_GetSysClockFreq();
    s->reset_flags = s_reset_flags;
    s->image_addr = FLASH_BANK1_BASE;
    s->image_size = (uint32_t)&_sidata + ((uint32_t)&_edata - (uint32_t)&_sdata) - FLASH_BANK1_BASE;
    s->image_crc32 = hwt_crc32(0, (const void *)FLASH_BANK1_BASE, s->image_size);
    s->air_faults = s_air_faults;
}

static void p_system_reset(void *ctx)
{
    (void)ctx;
    hw_safe_state();
    uint32_t t0 = HAL_GetTick();
    while (!(USART3->ISR & USART_ISR_TC) && (HAL_GetTick() - t0) < 20u) { } /* drain UART */
    NVIC_SystemReset();
}

static int  p_can_send(void *ctx, const hwt_can_frame_t *f) { (void)ctx; return hw_can_send(f); }
static bool p_can_recv(void *ctx, hwt_can_frame_t *f) { (void)ctx; return hw_can_recv(f); }
static void p_can_status(void *ctx, hwt_can_status_t *s) { (void)ctx; hw_can_status(s); }
static bool p_can_set_mode(void *ctx, hwt_can_mode_t m) { (void)ctx; return hw_can_set_mode(m); }

static const hwt_port_t s_port = {
    .ctx = NULL,
    .write = p_write,
    .millis = p_millis,
    .set_output = p_set_output,
    .set_pwm = p_set_pwm,
    .get_pwm = p_get_pwm,
    .get_output = p_get_output,
    .read_digital = p_read_digital,
    .read_adc_raw = p_read_adc_raw,
    .read_freq_mhz = p_read_freq_mhz,
    .get_info = p_get_info,
    .system_reset = p_system_reset,
    .can_send = p_can_send,
    .can_recv = p_can_recv,
    .can_status = p_can_status,
    .can_set_mode = p_can_set_mode,
};

const hwt_port_t *hw_board_port(void) { return &s_port; }

/* ---------------------------------------------------------------- init */

static void capture_reset_cause(void)
{
    uint32_t rsr = RCC->RSR;
    uint32_t f = 0;
    if (rsr & RCC_RSR_PORRSTF)   f |= HWT_RST_POR;
    if (rsr & RCC_RSR_PINRSTF)   f |= HWT_RST_PIN;
    if (rsr & RCC_RSR_BORRSTF)   f |= HWT_RST_BOR;
    if (rsr & RCC_RSR_SFTRSTF)   f |= HWT_RST_SW;
    if (rsr & RCC_RSR_IWDG1RSTF) f |= HWT_RST_IWDG;
    if (rsr & RCC_RSR_WWDG1RSTF) f |= HWT_RST_WWDG;
    if (rsr & RCC_RSR_LPWRRSTF)  f |= HWT_RST_LPWR;
    s_reset_flags = f;
    RCC->RSR |= RCC_RSR_RMVF;
}

void hw_board_init(void)
{
    GPIO_InitTypeDef g = {0};

    /* 1. Outputs low first, AIR+ pin forced to GPIO low */
    hw_safe_state();
    s_air_on = false;

    capture_reset_cause();

    /* 2. PE6 IMD Fault Sense is missing from the .ioc */
    g.Pin = GPIO_PIN_6;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOE, &g);

    /* 3. AMS Fault Sense is on the PC2_C pad: close the analog switch so the
     *    PC2 GPIO input actually sees it (CubeMX does not do this). */
    HAL_SYSCFG_AnalogSwitchConfig(SYSCFG_SWITCH_PC2, SYSCFG_SWITCH_PC2_CLOSE);

    adc_init();
    freq_init();
    (void)hw_can_init(); /* 'can' reports if it failed */
}

void hw_board_service(void)
{
    air_supervise();
    freq_service(HAL_GetTick());
    hw_can_service();
}

/* ------------------------------------------------------- safety / IWDG */

void hw_safe_state(void)
{
    /* AIR+: pin to GPIO low, then kill the timer output */
    GPIOA->BSRR = GPIO_BSRR_BR5;
    GPIOA->MODER = (GPIOA->MODER & ~GPIO_MODER_MODE5) | (1u << GPIO_MODER_MODE5_Pos);
    TIM8->BDTR &= ~TIM_BDTR_MOE;
    TIM8->CCER &= ~(TIM_CCER_CC1E | TIM_CCER_CC1NE);
    TIM8->CR1 &= ~TIM_CR1_CEN;
    s_air_on = false;

    /* Pump(Backup) PWM: pin to GPIO low, stop TIM15 */
    GPIOC->BSRR = GPIO_BSRR_BR12;
    GPIOC->MODER = (GPIOC->MODER & ~GPIO_MODER_MODE12) | (1u << GPIO_MODER_MODE12_Pos);
    TIM15->BDTR &= ~TIM_BDTR_MOE;
    TIM15->CCER &= ~TIM_CCER_CC1E;
    TIM15->CR1 &= ~TIM_CR1_CEN;
    s_pump_duty = 0;

    /* Every other control output low */
    GPIOA->BSRR = GPIO_BSRR_BR7;
    GPIOB->BSRR = GPIO_BSRR_BR8 | GPIO_BSRR_BR9 | GPIO_BSRR_BR14;
    GPIOD->BSRR = GPIO_BSRR_BR14 | GPIO_BSRR_BR15;
    GPIOE->BSRR = GPIO_BSRR_BR0;
}

void hw_iwdg_start(void)
{
    /* Freeze IWDG1 while the core is halted by the debugger */
    DBGMCU->APB4FZ1 |= DBGMCU_APB4FZ1_DBG_IWDG1;

    /* LSI 32 kHz / 32 = 1 kHz -> 1000 counts = ~1 s timeout */
    IWDG1->KR = 0xCCCCu;  /* start */
    IWDG1->KR = 0x5555u;  /* unlock */
    IWDG1->PR = 3u;       /* /32 */
    IWDG1->RLR = 1000u;
    uint32_t t0 = HAL_GetTick();
    while (IWDG1->SR != 0u && (HAL_GetTick() - t0) < 100u) { }
    IWDG1->KR = 0xAAAAu;
}

void hw_iwdg_kick(void)
{
    IWDG1->KR = 0xAAAAu;
}
