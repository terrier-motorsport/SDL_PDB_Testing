/**
 * hwt_can.h - CAN helpers for the hardware test (PORTABLE, unit tested).
 */
#ifndef HWT_CAN_H
#define HWT_CAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HWT_CAN_STD_MAX 0x7FFu
#define HWT_CAN_EXT_MAX 0x1FFFFFFFu

typedef struct {
    uint32_t id;
    bool     ext;      /* 29-bit identifier */
    uint8_t  len;      /* 0..8 */
    uint8_t  data[8];
} hwt_can_frame_t;

typedef struct {
    uint32_t prescaler; /* 1..512 */
    uint32_t seg1;      /* prop + phase1, in time quanta */
    uint32_t seg2;
    uint32_t sjw;
} hwt_can_timing_t;

/*
 * Parse "<id> [b0 .. b7]" from argv. id is hex (0x optional); a trailing
 * 'x' or an id above 0x7FF makes it extended. Bytes are 1-2 hex digits.
 * Returns 0, or a negative code (see hwt_can_parse_error()).
 */
int hwt_can_parse(int argc, char **argv, hwt_can_frame_t *f);
const char *hwt_can_parse_error(int code);

/* "123 [2] 01 02" / "18FF50E5x [0]" */
int hwt_can_fmt(char *buf, size_t n, const hwt_can_frame_t *f);

bool hwt_can_equal(const hwt_can_frame_t *a, const hwt_can_frame_t *b);

/*
 * Pick classic-CAN nominal timing for kernel_hz / bitrate: exact bit rate,
 * 8..25 quanta per bit, sample point closest to sp_permille (e.g. 875).
 * Returns false if no exact solution exists.
 */
bool hwt_can_timing(uint32_t kernel_hz, uint32_t bitrate, uint32_t sp_permille,
                    hwt_can_timing_t *t);

/* Bit rate and sample point (per mille) of a timing. 0 if invalid. */
uint32_t hwt_can_bitrate(uint32_t kernel_hz, const hwt_can_timing_t *t);
uint32_t hwt_can_sample_permille(const hwt_can_timing_t *t);

/* Name of an M_CAN "last error code" (PSR.LEC). */
const char *hwt_can_lec_name(uint32_t lec);

#endif
