/**
 * hw_clock.c - 24 MHz HSE (bypass) clock with HSI fallback (HARDWARE layer).
 *
 *   HSE 24 MHz  /3 = 8 MHz  -> PLL1 x50 = 400 MHz -> P/2 = 200 SYSCLK, Q/10 = 40 FDCAN
 *                           -> PLL2 x30 = 240 MHz -> P/6 = 40 ADC   (set in the .ioc)
 *   fallback HSI 64 MHz /2 = 32 MHz (HSIDIV)
 *               /2 = 16 MHz -> PLL1 x25 = 400 MHz -> same outputs
 *               /3 = 10.7 MHz -> PLL2 (from .ioc) stays in range; hw_board fixes it
 */
#include "hw_clock.h"
#include "main.h"

static bool s_hse;
static volatile bool s_window; /* fallback active, SystemClock_Config not run yet */
static const char *s_src = "HSI (hw_clock_init not run)";

static void clocks_to_hsi(void)
{
    if (__HAL_RCC_GET_SYSCLK_SOURCE() == RCC_SYSCLKSOURCE_STATUS_HSI) return;
    RCC_ClkInitTypeDef clk = {0};
    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                    RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    clk.SYSCLKDivider = RCC_SYSCLK_DIV1;
    clk.AHBCLKDivider = RCC_HCLK_DIV1;
    clk.APB3CLKDivider = RCC_APB3_DIV2;
    clk.APB1CLKDivider = RCC_APB1_DIV2;
    clk.APB2CLKDivider = RCC_APB2_DIV2;
    clk.APB4CLKDivider = RCC_APB4_DIV2;
    (void)HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2);
}

static HAL_StatusTypeDef clocks_to_pll(void)
{
    RCC_ClkInitTypeDef clk = {0};
    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                    RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.SYSCLKDivider = RCC_SYSCLK_DIV1;
    clk.AHBCLKDivider = RCC_HCLK_DIV1;
    clk.APB3CLKDivider = RCC_APB3_DIV2;
    clk.APB1CLKDivider = RCC_APB1_DIV2;
    clk.APB2CLKDivider = RCC_APB2_DIV2;
    clk.APB4CLKDivider = RCC_APB4_DIV2;
    return HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2);
}

static void pll1(RCC_OscInitTypeDef *o, uint32_t src, uint32_t m, uint32_t n)
{
    o->PLL.PLLState = RCC_PLL_ON;
    o->PLL.PLLSource = src;
    o->PLL.PLLM = m;
    o->PLL.PLLN = n;
    o->PLL.PLLP = 2;
    o->PLL.PLLQ = 10;
    o->PLL.PLLR = 4;
    o->PLL.PLLRGE = RCC_PLL1VCIRANGE_3;   /* 8..16 MHz input */
    o->PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
    o->PLL.PLLFRACN = 0;
}

void hw_clock_init(void)
{
    /* Already on HSE (the generated SystemClock_Config did it): keep it. */
    if (__HAL_RCC_GET_SYSCLK_SOURCE() == RCC_SYSCLKSOURCE_STATUS_PLLCLK &&
        __HAL_RCC_GET_PLL_OSCSOURCE() == RCC_PLLSOURCE_HSE &&
        __HAL_RCC_GET_FLAG(RCC_FLAG_HSERDY)) {
        s_hse = true;
        s_src = "HSE 24 MHz";
        HAL_RCC_EnableCSS();
        return;
    }

    /* Same supply / voltage scale as the generated code (LDO, VOS1). */
    (void)HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) { }

    /* PLL1 can't be changed while it drives SYSCLK */
    clocks_to_hsi();

    RCC_OscInitTypeDef o = {0};
    o.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    o.HSEState = RCC_HSE_BYPASS;            /* MEMS oscillator drives PH0 */
    pll1(&o, RCC_PLLSOURCE_HSE, 3, 50);
    if (HAL_RCC_OscConfig(&o) == HAL_OK && clocks_to_pll() == HAL_OK) {
        s_hse = true;
        s_src = "HSE 24 MHz";
        HAL_RCC_EnableCSS();
        return;
    }

    /* ---- fallback: HSI ---- */
    clocks_to_hsi();
    RCC_OscInitTypeDef off = {0};
    off.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    off.HSEState = RCC_HSE_OFF;
    off.PLL.PLLState = RCC_PLL_NONE;
    (void)HAL_RCC_OscConfig(&off);

    RCC_OscInitTypeDef h = {0};
    h.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    h.HSIState = RCC_HSI_DIV2;              /* 32 MHz keeps the .ioc PLL2 /3 in range */
    h.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    pll1(&h, RCC_PLLSOURCE_HSI, 2, 25);
    if (HAL_RCC_OscConfig(&h) != HAL_OK || clocks_to_pll() != HAL_OK) {
        Error_Handler();
    }
    s_hse = false;
    s_src = "HSI (HSE did NOT start, check Y1 / PH0)";
    s_window = true;
}

bool hw_clock_absorb_error(void)
{
    return s_window;
}

void hw_clock_done(void)
{
    if (!s_window) return;
    s_window = false;
    /* the generated code switched HSE on again while trying it: turn it off */
    RCC_OscInitTypeDef off = {0};
    off.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    off.HSEState = RCC_HSE_OFF;
    off.PLL.PLLState = RCC_PLL_NONE;
    (void)HAL_RCC_OscConfig(&off);
}

bool hw_clock_on_hse(void) { return s_hse; }
const char *hw_clock_source(void) { return s_src; }
