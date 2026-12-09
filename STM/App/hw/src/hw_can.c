/**
 * hw_can.c - FDCAN1 send/receive for the hardware test (HARDWARE layer).
 *
 * Uses the CubeMX handle hfdcan1 and polls (no FDCAN interrupts needed).
 * If the .ioc bit timing does not give 250 kbit/s, it is replaced with
 * timing computed from the real FDCAN kernel clock, and 'can' says so.
 */
#include "hw_can.h"
#include "main.h"
#include <string.h>

extern FDCAN_HandleTypeDef hfdcan1;

#define BITRATE 250000u
#define SAMPLE  875u   /* 87.5 %, same as Control_Board */

static bool s_running;
static hwt_can_mode_t s_mode;
static bool s_fixed;
static uint32_t s_pending;   /* TX buffers we queued and haven't seen finish */
static uint32_t s_tx_done, s_rx_lost, s_errors, s_last_lec;

static const uint32_t k_dlc[9] = {
    FDCAN_DLC_BYTES_0, FDCAN_DLC_BYTES_1, FDCAN_DLC_BYTES_2, FDCAN_DLC_BYTES_3,
    FDCAN_DLC_BYTES_4, FDCAN_DLC_BYTES_5, FDCAN_DLC_BYTES_6, FDCAN_DLC_BYTES_7,
    FDCAN_DLC_BYTES_8};

static uint8_t dlc_to_len(uint32_t dlc)
{
    for (uint8_t i = 0; i <= 8; i++)
        if (k_dlc[i] == dlc) return i;
    return 8; /* CAN-FD lengths: clamp, classic frames only here */
}

/* Reading PSR resets LEC, so every read goes through here. */
static uint32_t psr_read(void)
{
    uint32_t psr = hfdcan1.Instance->PSR;
    uint32_t lec = (psr & FDCAN_PSR_LEC) >> FDCAN_PSR_LEC_Pos;
    if (lec != 0u && lec != 7u) {
        s_last_lec = lec;
        s_errors++;
    }
    return psr;
}

static uint32_t timing_bitrate(uint32_t kernel)
{
    hwt_can_timing_t t = {hfdcan1.Init.NominalPrescaler, hfdcan1.Init.NominalTimeSeg1,
                          hfdcan1.Init.NominalTimeSeg2, hfdcan1.Init.NominalSyncJumpWidth};
    return hwt_can_bitrate(kernel, &t);
}

static bool can_start(hwt_can_mode_t m)
{
    FDCAN_FilterTypeDef f = {0};
    uint32_t kernel = (uint32_t)HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_FDCAN);

    s_running = false;
    (void)HAL_FDCAN_Stop(&hfdcan1);

    if (timing_bitrate(kernel) != BITRATE) {
        hwt_can_timing_t t;
        if (!hwt_can_timing(kernel, BITRATE, SAMPLE, &t)) return false;
        hfdcan1.Init.NominalPrescaler = t.prescaler;
        hfdcan1.Init.NominalTimeSeg1 = t.seg1;
        hfdcan1.Init.NominalTimeSeg2 = t.seg2;
        hfdcan1.Init.NominalSyncJumpWidth = t.sjw;
        s_fixed = true;
    }
    /* a message RAM with zero elements can't send or receive */
    if (hfdcan1.Init.StdFiltersNbr == 0u)       hfdcan1.Init.StdFiltersNbr = 1;
    if (hfdcan1.Init.RxFifo0ElmtsNbr == 0u)     hfdcan1.Init.RxFifo0ElmtsNbr = 8;
    if (hfdcan1.Init.TxFifoQueueElmtsNbr == 0u) hfdcan1.Init.TxFifoQueueElmtsNbr = 8;
    hfdcan1.Init.FrameFormat = FDCAN_FRAME_CLASSIC;

    switch (m) {
    case HWT_CAN_LOOP_INTERNAL: hfdcan1.Init.Mode = FDCAN_MODE_INTERNAL_LOOPBACK; break;
    case HWT_CAN_LOOP_EXTERNAL: hfdcan1.Init.Mode = FDCAN_MODE_EXTERNAL_LOOPBACK; break;
    default:                    hfdcan1.Init.Mode = FDCAN_MODE_NORMAL; break;
    }
    if (HAL_FDCAN_Init(&hfdcan1) != HAL_OK) return false;

    /* filter 0: everything standard -> FIFO0; non-matching (extended) -> FIFO0 */
    f.IdType = FDCAN_STANDARD_ID;
    f.FilterIndex = 0;
    f.FilterType = FDCAN_FILTER_MASK;
    f.FilterConfig = FDCAN_FILTER_TO_RXFIFO0;
    f.FilterID1 = 0;
    f.FilterID2 = 0;
    if (HAL_FDCAN_ConfigFilter(&hfdcan1, &f) != HAL_OK) return false;
    if (HAL_FDCAN_ConfigGlobalFilter(&hfdcan1, FDCAN_ACCEPT_IN_RX_FIFO0, FDCAN_ACCEPT_IN_RX_FIFO0,
                                     FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE) != HAL_OK)
        return false;
    if (HAL_FDCAN_Start(&hfdcan1) != HAL_OK) return false;

    s_pending = 0;
    s_mode = m;
    s_running = true;
    (void)psr_read();
    return true;
}

bool hw_can_init(void)
{
    s_tx_done = s_rx_lost = s_errors = s_last_lec = 0;
    return can_start(HWT_CAN_NORMAL);
}

bool hw_can_set_mode(hwt_can_mode_t m) { return can_start(m); }

void hw_can_service(void)
{
    if (!s_running) return;
    FDCAN_GlobalTypeDef *r = hfdcan1.Instance;
    uint32_t sent = s_pending & r->TXBTO;
    uint32_t gone = s_pending & r->TXBCF & ~sent; /* single-shot frames that failed */
    for (uint32_t b = sent; b; b &= b - 1u) s_tx_done++;
    s_pending &= ~(sent | gone);
    if (r->IR & FDCAN_IR_RF0L) {
        s_rx_lost++;
        r->IR = FDCAN_IR_RF0L;
    }
    (void)psr_read();
}

int hw_can_send(const hwt_can_frame_t *f)
{
    FDCAN_TxHeaderTypeDef h = {0};
    if (!s_running) return -3;
    if (psr_read() & FDCAN_PSR_BO) return -2;
    if (HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) == 0u) return -1;

    h.Identifier = f->id;
    h.IdType = f->ext ? FDCAN_EXTENDED_ID : FDCAN_STANDARD_ID;
    h.TxFrameType = FDCAN_DATA_FRAME;
    h.DataLength = k_dlc[f->len > 8 ? 8 : f->len];
    h.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    h.BitRateSwitch = FDCAN_BRS_OFF;
    h.FDFormat = FDCAN_CLASSIC_CAN;
    h.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
    h.MessageMarker = 0;
    if (HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &h, (uint8_t *)f->data) != HAL_OK) return -1;
    s_pending |= HAL_FDCAN_GetLatestTxFifoQRequestBuffer(&hfdcan1);
    return 0;
}

bool hw_can_recv(hwt_can_frame_t *f)
{
    FDCAN_RxHeaderTypeDef h;
    uint8_t d[64];
    if (!s_running || HAL_FDCAN_GetRxFifoFillLevel(&hfdcan1, FDCAN_RX_FIFO0) == 0u) return false;
    if (HAL_FDCAN_GetRxMessage(&hfdcan1, FDCAN_RX_FIFO0, &h, d) != HAL_OK) return false;
    memset(f, 0, sizeof *f);
    f->id = h.Identifier;
    f->ext = h.IdType == FDCAN_EXTENDED_ID;
    f->len = dlc_to_len(h.DataLength);
    memcpy(f->data, d, f->len);
    return true;
}

void hw_can_status(hwt_can_status_t *s)
{
    memset(s, 0, sizeof *s);
    s->running = s_running;
    s->mode = s_mode;
    s->kernel_hz = (uint32_t)HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_FDCAN);
    s->timing.prescaler = hfdcan1.Init.NominalPrescaler;
    s->timing.seg1 = hfdcan1.Init.NominalTimeSeg1;
    s->timing.seg2 = hfdcan1.Init.NominalTimeSeg2;
    s->timing.sjw = hfdcan1.Init.NominalSyncJumpWidth;
    s->timing_fixed = s_fixed;
    if (s_running) {
        uint32_t psr = psr_read();
        uint32_t ecr = hfdcan1.Instance->ECR;
        s->bus_off = (psr & FDCAN_PSR_BO) != 0u;
        s->passive = (psr & FDCAN_PSR_EP) != 0u;
        s->warning = (psr & FDCAN_PSR_EW) != 0u;
        s->tec = (ecr & FDCAN_ECR_TEC) >> FDCAN_ECR_TEC_Pos;
        s->rec = (ecr & FDCAN_ECR_REC) >> FDCAN_ECR_REC_Pos;
        s->tx_pending = hfdcan1.Init.TxFifoQueueElmtsNbr - HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1);
    }
    s->last_lec = s_last_lec;
    s->errors = s_errors;
    s->tx_done = s_tx_done;
    s->rx_lost = s_rx_lost;
}
