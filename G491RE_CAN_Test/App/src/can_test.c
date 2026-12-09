/**
 * can_test.c - Nucleo-G491RE CAN test node (talks to the SDL PDB test firmware).
 *
 * Hardware: FDCAN1 PA12 TX / PA11 RX -> external 3.3 V transceiver
 * (SN65HVD230, TJA1051T/3, ...) -> CANH/CANL/GND to the PDB.
 * Terminal: BSP COM1 = LPUART1 (ST-Link virtual COM port), 115200 8N1.
 *
 * What it does (all can be toggled from the terminal):
 *   - prints every frame it receives, toggles LD2 for each one
 *   - echoes every received standard frame back with ID + 1
 *   - sends 0x200 with a 4-byte counter every 500 ms
 *
 * Keys: h help, s send one test frame (0x201), e echo on/off,
 *       p periodic on/off, c status, r restart FDCAN.
 *
 * Bit timing: 250 kbit/s, 87.5 % sample point, computed from the real FDCAN
 * kernel clock at start-up, so it is right whatever the .ioc clock tree is.
 */
#include "can_test.h"
#include "hwt_can.h"
#include "main.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

extern FDCAN_HandleTypeDef hfdcan1;
/* Terminal = BSP COM1 (LPUART1 on PA2/PA3 -> ST-Link VCP), set up by BSP_COM_Init in main.c */
#define TERM (&hcom_uart[COM1])

#define BITRATE     250000u
#define SAMPLE      875u
#define PERIOD_MS   500u
#define PERIODIC_ID 0x200u
#define MANUAL_ID   0x201u

static bool s_running, s_echo = true, s_periodic = true;
static uint32_t s_last_tx_ms, s_counter;
static uint32_t s_rx, s_tx_ok, s_tx_fail, s_echoed, s_last_lec, s_errors;
static uint32_t s_pending;

static const uint32_t k_dlc[9] = {
    FDCAN_DLC_BYTES_0, FDCAN_DLC_BYTES_1, FDCAN_DLC_BYTES_2, FDCAN_DLC_BYTES_3,
    FDCAN_DLC_BYTES_4, FDCAN_DLC_BYTES_5, FDCAN_DLC_BYTES_6, FDCAN_DLC_BYTES_7,
    FDCAN_DLC_BYTES_8};

/* ---------------------------------------------------------------- terminal */

static void say(const char *fmt, ...)
{
    char b[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if ((size_t)n >= sizeof b) n = (int)sizeof b - 1;
    HAL_UART_Transmit(TERM, (uint8_t *)b, (uint16_t)n, 100);
}

static int getkey(void)
{
    USART_TypeDef *u = TERM->Instance;
    if (u->ISR & USART_ISR_ORE) u->ICR = USART_ICR_ORECF;
    if (u->ISR & USART_ISR_RXNE_RXFNE) return (int)(u->RDR & 0xFFu);
    return -1;
}

static void stamp(void)
{
    uint32_t t = HAL_GetTick();
    say("%lu.%03lu ", (unsigned long)(t / 1000u), (unsigned long)(t % 1000u));
}

/* --------------------------------------------------------------------- CAN */

static uint32_t psr_read(void)
{
    uint32_t psr = hfdcan1.Instance->PSR;           /* reading resets LEC */
    uint32_t lec = psr & FDCAN_PSR_LEC;
    if (lec != 0u && lec != 7u) { s_last_lec = lec; s_errors++; }
    return psr;
}

static bool can_start(void)
{
    hwt_can_timing_t t;
    FDCAN_FilterTypeDef f = {0};
    uint32_t kernel = HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_FDCAN);

    s_running = false;
    (void)HAL_FDCAN_Stop(&hfdcan1);
    if (!hwt_can_timing(kernel, BITRATE, SAMPLE, &t)) {
        say("!! no exact 250 kbit/s timing from a %lu Hz FDCAN clock\r\n", (unsigned long)kernel);
        return false;
    }
    hfdcan1.Init.FrameFormat = FDCAN_FRAME_CLASSIC;
    hfdcan1.Init.Mode = FDCAN_MODE_NORMAL;
    hfdcan1.Init.AutoRetransmission = ENABLE;
    hfdcan1.Init.NominalPrescaler = t.prescaler;
    hfdcan1.Init.NominalTimeSeg1 = t.seg1;
    hfdcan1.Init.NominalTimeSeg2 = t.seg2;
    hfdcan1.Init.NominalSyncJumpWidth = t.sjw;
    if (hfdcan1.Init.StdFiltersNbr == 0u) hfdcan1.Init.StdFiltersNbr = 1;
    if (HAL_FDCAN_Init(&hfdcan1) != HAL_OK) return false;

    f.IdType = FDCAN_STANDARD_ID;
    f.FilterIndex = 0;
    f.FilterType = FDCAN_FILTER_MASK;
    f.FilterConfig = FDCAN_FILTER_TO_RXFIFO0;
    f.FilterID1 = 0;
    f.FilterID2 = 0;                                 /* mask 0 = accept all */
    if (HAL_FDCAN_ConfigFilter(&hfdcan1, &f) != HAL_OK) return false;
    if (HAL_FDCAN_ConfigGlobalFilter(&hfdcan1, FDCAN_ACCEPT_IN_RX_FIFO0, FDCAN_ACCEPT_IN_RX_FIFO0,
                                     FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE) != HAL_OK)
        return false;
    if (HAL_FDCAN_Start(&hfdcan1) != HAL_OK) return false;

    s_pending = 0;
    s_running = true;
    say("FDCAN1: %lu Hz clock, prescaler %lu, seg1 %lu, seg2 %lu, sjw %lu -> %lu bit/s, "
        "sample %lu.%lu %%\r\n",
        (unsigned long)kernel, (unsigned long)t.prescaler, (unsigned long)t.seg1,
        (unsigned long)t.seg2, (unsigned long)t.sjw,
        (unsigned long)hwt_can_bitrate(kernel, &t),
        (unsigned long)(hwt_can_sample_permille(&t) / 10u),
        (unsigned long)(hwt_can_sample_permille(&t) % 10u));
    return true;
}

static int can_send(const hwt_can_frame_t *fr)
{
    FDCAN_TxHeaderTypeDef h = {0};
    if (!s_running) return -3;
    if (psr_read() & FDCAN_PSR_BO) return -2;
    if (HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) == 0u) return -1;
    h.Identifier = fr->id;
    h.IdType = fr->ext ? FDCAN_EXTENDED_ID : FDCAN_STANDARD_ID;
    h.TxFrameType = FDCAN_DATA_FRAME;
    h.DataLength = k_dlc[fr->len > 8 ? 8 : fr->len];
    h.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    h.BitRateSwitch = FDCAN_BRS_OFF;
    h.FDFormat = FDCAN_CLASSIC_CAN;
    h.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
    h.MessageMarker = 0;
    if (HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &h, (uint8_t *)fr->data) != HAL_OK) return -1;
    s_pending |= HAL_FDCAN_GetLatestTxFifoQRequestBuffer(&hfdcan1);
    return 0;
}

static void send_and_print(const hwt_can_frame_t *fr, const char *why)
{
    char b[48];
    hwt_can_fmt(b, sizeof b, fr);
    int rc = can_send(fr);
    stamp();
    if (rc == 0) {
        say("TX %s  %s\r\n", b, why);
    } else {
        s_tx_fail++;
        say("TX %s  FAILED (%s)\r\n", b,
            rc == -1 ? "TX FIFO full, is the PDB on the bus at 250k?" :
            rc == -2 ? "bus-off, press r" : "CAN not running");
    }
}

static bool can_recv(hwt_can_frame_t *fr)
{
    FDCAN_RxHeaderTypeDef h;
    uint8_t d[64];
    if (!s_running || HAL_FDCAN_GetRxFifoFillLevel(&hfdcan1, FDCAN_RX_FIFO0) == 0u) return false;
    if (HAL_FDCAN_GetRxMessage(&hfdcan1, FDCAN_RX_FIFO0, &h, d) != HAL_OK) return false;
    memset(fr, 0, sizeof *fr);
    fr->id = h.Identifier;
    fr->ext = h.IdType == FDCAN_EXTENDED_ID;
    fr->len = 8;
    for (uint8_t i = 0; i <= 8; i++)
        if (k_dlc[i] == h.DataLength) { fr->len = i; break; }
    memcpy(fr->data, d, fr->len);
    return true;
}

static void status(void)
{
    uint32_t psr = psr_read();
    uint32_t ecr = hfdcan1.Instance->ECR;
    say("state %s, TEC %lu, REC %lu, last error: %s (%lu errors)\r\n",
        (psr & FDCAN_PSR_BO) ? "BUS-OFF" : (psr & FDCAN_PSR_EP) ? "error passive" :
        (psr & FDCAN_PSR_EW) ? "warning" : "ok",
        (unsigned long)((ecr & FDCAN_ECR_TEC) >> FDCAN_ECR_TEC_Pos),
        (unsigned long)((ecr & FDCAN_ECR_REC) >> FDCAN_ECR_REC_Pos),
        hwt_can_lec_name(s_last_lec), (unsigned long)s_errors);
    say("rx %lu, tx ok %lu, tx failed %lu, echoed %lu | echo %s, periodic %s\r\n",
        (unsigned long)s_rx, (unsigned long)s_tx_ok, (unsigned long)s_tx_fail,
        (unsigned long)s_echoed, s_echo ? "on" : "off", s_periodic ? "on" : "off");
    if (s_last_lec == 3u)
        say("hint: nobody is acknowledging. PDB powered? 250k? CANH/CANL swapped? 120 ohm each end?\r\n");
}

static void help(void)
{
    say("keys: h help | s send 0x201 | e echo on/off | p periodic 0x200 on/off |"
        " c status | r restart FDCAN\r\n");
}

/* ------------------------------------------------------------------ public */

void can_test_init(void)
{
    say("\r\n=== Nucleo-G491RE CAN test node ===\r\n");
    say("sysclk %lu Hz, build %s %s\r\n", (unsigned long)HAL_RCC_GetSysClockFreq(),
        __DATE__, __TIME__);
    if (!can_start()) say("!! FDCAN start FAILED\r\n");
    say("echo: received standard frames come back with ID+1\r\n");
    say("periodic: 0x200 with a counter every %u ms\r\n", PERIOD_MS);
    help();
    s_last_tx_ms = HAL_GetTick();
}

void can_test_loop(void)
{
    hwt_can_frame_t fr;
    char b[48];

    /* frames that really left (acknowledged) */
    if (s_running) {
        uint32_t sent = s_pending & hfdcan1.Instance->TXBTO;
        for (uint32_t m = sent; m; m &= m - 1u) s_tx_ok++;
        s_pending &= ~sent;
        (void)psr_read();
    }

    while (can_recv(&fr)) {
        s_rx++;
        BSP_LED_Toggle(LED_GREEN);
        hwt_can_fmt(b, sizeof b, &fr);
        stamp();
        say("RX %s\r\n", b);
        if (s_echo && !fr.ext && fr.id < 0x7FFu) {
            fr.id += 1u;
            s_echoed++;
            send_and_print(&fr, "(echo)");
        }
    }

    if (s_periodic && (uint32_t)(HAL_GetTick() - s_last_tx_ms) >= PERIOD_MS) {
        s_last_tx_ms = HAL_GetTick();
        hwt_can_frame_t p = {PERIODIC_ID, false, 4,
                             {(uint8_t)(s_counter >> 24), (uint8_t)(s_counter >> 16),
                              (uint8_t)(s_counter >> 8), (uint8_t)s_counter}};
        s_counter++;
        send_and_print(&p, "(periodic)");
    }

    switch (getkey()) {
    case 'h': case '?': help(); break;
    case 's': {
        hwt_can_frame_t m = {MANUAL_ID, false, 8, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88}};
        send_and_print(&m, "(manual)");
        break;
    }
    case 'e': s_echo = !s_echo; say("echo %s\r\n", s_echo ? "on" : "off"); break;
    case 'p': s_periodic = !s_periodic; say("periodic %s\r\n", s_periodic ? "on" : "off"); break;
    case 'c': status(); break;
    case 'r': say(can_start() ? "FDCAN restarted\r\n" : "!! FDCAN restart FAILED\r\n"); break;
    default: break;
    }
}
