/**
 * hw_can.h - FDCAN1 (PD0 RX / PD1 TX, TCAN332 transceiver) for the test.
 */
#ifndef HW_CAN_H
#define HW_CAN_H

#include "hwt_port.h"

bool hw_can_init(void);     /* after MX_FDCAN1_Init: 250 kbit/s, accept all, start */
void hw_can_service(void);  /* every main-loop pass */

int  hw_can_send(const hwt_can_frame_t *f);
bool hw_can_recv(hwt_can_frame_t *f);
void hw_can_status(hwt_can_status_t *s);
bool hw_can_set_mode(hwt_can_mode_t m);

#endif
