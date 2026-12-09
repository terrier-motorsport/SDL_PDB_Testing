/**
 * hwt_cli.h - Terminal command interpreter + live display state (portable).
 *
 * Feed received characters to hwt_cli_rx_char() and call hwt_cli_poll()
 * from the main loop. All hardware access goes through hwt_port_t.
 */
#ifndef HWT_CLI_H
#define HWT_CLI_H

#include <stdbool.h>
#include <stdint.h>
#include "hwt_port.h"

#define HWT_CLI_LINE_MAX      80
#define HWT_CLI_ARGS_MAX      12
#define HWT_CLI_PERIOD_DEF_MS 500u
#define HWT_CLI_PERIOD_MIN_MS 50u
#define HWT_CLI_PERIOD_MAX_MS 10000u
#define HWT_CLI_ARM_WINDOW_MS 5000u /* time to re-type a guarded "on" */
#define HWT_CLI_CANQ          16u   /* received frames held while you type */
#define HWT_CLI_SELFTEST_MS   100u
#define HWT_CAN_BITRATE       250000u /* car bus */

typedef struct {
    const hwt_port_t *port;
    char     line[HWT_CLI_LINE_MAX];
    uint32_t len;
    char     prev_char;
    uint32_t show_mask;     /* bit i = live display of input i enabled */
    bool     show_outputs;  /* append output states to the live line   */
    uint32_t period_ms;
    uint32_t last_disp_ms;
    bool     armed[HWT_OUT_COUNT];
    uint32_t armed_ms[HWT_OUT_COUNT];

    /* CAN */
    bool     can_mon;                   /* print received frames */
    uint32_t can_rx;                    /* frames received */
    hwt_can_frame_t can_q[HWT_CLI_CANQ];
    uint32_t can_q_head, can_q_tail, can_q_drop;
    bool     per_on;                    /* periodic transmit */
    bool     per_counter;               /* payload = running counter */
    uint32_t per_ms, per_last, per_count, per_fail;
    hwt_can_frame_t per_frame;
    uint8_t  st_state;                  /* self-test: 0 idle, 1 waiting */
    hwt_can_mode_t st_mode;
    uint32_t st_t0;
    hwt_can_frame_t st_frame;
} hwt_cli_t;

void hwt_cli_init(hwt_cli_t *c, const hwt_port_t *port);
void hwt_cli_banner(hwt_cli_t *c);
void hwt_cli_rx_char(hwt_cli_t *c, char ch);
void hwt_cli_exec(hwt_cli_t *c, const char *line); /* run one command line */
void hwt_cli_poll(hwt_cli_t *c);                   /* periodic live display */

#endif
