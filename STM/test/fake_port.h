/* fake_port.h - in-memory hwt_port_t for host tests. */
#ifndef FAKE_PORT_H
#define FAKE_PORT_H
#include "hwt_port.h"

typedef struct {
    char     out[16384];
    size_t   out_len;
    uint32_t now_ms;
    bool     outputs[HWT_OUT_COUNT];
    int      set_calls[HWT_OUT_COUNT];
    uint32_t duty[HWT_OUT_COUNT];
    uint32_t hz[HWT_OUT_COUNT];
    bool     digital[HWT_IN_COUNT];
    uint32_t adc[HWT_IN_COUNT];
    uint32_t freq_mhz[HWT_IN_COUNT];
    int      resets;
    hwt_sysinfo_t info;
    /* CAN */
    hwt_can_status_t can;
    hwt_can_frame_t  can_tx[32];
    int              can_tx_n;
    int              can_send_rc;      /* forced return of can_send */
    bool             can_loop_works;   /* loopback modes echo frames */
    hwt_can_frame_t  can_rxq[32];
    int              can_rx_head, can_rx_tail;
    int              can_mode_calls;
} fake_t;

void fake_can_inject(const hwt_can_frame_t *f);

extern fake_t fake;
extern const hwt_port_t fake_port;
void fake_reset(void);
void fake_clear_out(void);
#endif
