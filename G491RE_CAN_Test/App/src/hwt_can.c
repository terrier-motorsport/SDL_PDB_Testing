/**
 * hwt_can.c - CAN helpers (PORTABLE).
 */
#include "hwt_can.h"
#include <stdio.h>
#include <string.h>

enum { E_NOID = -1, E_BADID = -2, E_RANGE = -3, E_BYTE = -4, E_LEN = -5 };

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int hwt_can_parse(int argc, char **argv, hwt_can_frame_t *f)
{
    const char *s;
    uint32_t id = 0;
    int digits = 0;
    bool force_ext = false;

    memset(f, 0, sizeof *f);
    if (argc < 1 || !argv[0] || !*argv[0]) return E_NOID;
    s = argv[0];
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (; *s; s++) {
        if ((*s == 'x' || *s == 'X') && s[1] == '\0' && digits) { force_ext = true; break; }
        int v = hexval(*s);
        if (v < 0 || digits >= 8) return E_BADID;
        id = (id << 4) | (uint32_t)v;
        digits++;
    }
    if (!digits) return E_BADID;
    if (id > HWT_CAN_EXT_MAX) return E_RANGE;
    f->id = id;
    f->ext = force_ext || id > HWT_CAN_STD_MAX;

    if (argc - 1 > 8) return E_LEN;
    for (int i = 1; i < argc; i++) {
        s = argv[i];
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
        size_t n = strlen(s);
        if (n < 1 || n > 2) return E_BYTE;
        int hi = hexval(s[0]);
        int lo = n == 2 ? hexval(s[1]) : 0;
        if (hi < 0 || lo < 0) return E_BYTE;
        f->data[i - 1] = (uint8_t)(n == 2 ? (hi << 4) | lo : hi);
    }
    f->len = (uint8_t)(argc - 1);
    return 0;
}

const char *hwt_can_parse_error(int code)
{
    switch (code) {
    case E_NOID:  return "missing id";
    case E_BADID: return "id must be hex, e.g. 123 or 18FF50E5";
    case E_RANGE: return "id above 0x1FFFFFFF";
    case E_BYTE:  return "data bytes must be hex 00..FF";
    case E_LEN:   return "at most 8 data bytes";
    default:      return "ok";
    }
}

int hwt_can_fmt(char *buf, size_t n, const hwt_can_frame_t *f)
{
    int w = snprintf(buf, n, f->ext ? "%08lXx [%u]" : "%03lX [%u]",
                     (unsigned long)f->id, (unsigned)f->len);
    if (w < 0) return w;
    size_t used = (size_t)w;
    for (unsigned i = 0; i < f->len && i < 8 && used < n; i++) {
        w = snprintf(buf + used, n - used, " %02X", f->data[i]);
        if (w < 0) break;
        used += (size_t)w;
    }
    return (int)(used < n ? used : n - 1);
}

bool hwt_can_equal(const hwt_can_frame_t *a, const hwt_can_frame_t *b)
{
    return a->id == b->id && a->ext == b->ext && a->len == b->len &&
           memcmp(a->data, b->data, a->len) == 0;
}

bool hwt_can_timing(uint32_t kernel_hz, uint32_t bitrate, uint32_t sp_permille,
                    hwt_can_timing_t *t)
{
    bool found = false;
    uint32_t best_err = 0xFFFFFFFFu, best_tq = 0;

    if (!kernel_hz || !bitrate) return false;
    for (uint32_t tq = 25; tq >= 8; tq--) {          /* prefer more quanta */
        if (kernel_hz % (bitrate * tq)) continue;
        uint32_t presc = kernel_hz / (bitrate * tq);
        if (presc < 1 || presc > 512) continue;
        /* sample point = (1 + seg1) / tq; seg2 >= 2 */
        uint32_t s1 = (sp_permille * tq + 500u) / 1000u; /* 1 + seg1 */
        if (s1 < 2) s1 = 2;
        if (s1 > tq - 2) s1 = tq - 2;
        uint32_t sp = s1 * 1000u / tq;
        uint32_t err = sp > sp_permille ? sp - sp_permille : sp_permille - sp;
        if (err < best_err || (err == best_err && tq > best_tq)) {
            best_err = err;
            best_tq = tq;
            t->prescaler = presc;
            t->seg1 = s1 - 1u;
            t->seg2 = tq - s1;
            t->sjw = t->seg2 < 4u ? t->seg2 : 4u;
            found = true;
        }
    }
    return found;
}

uint32_t hwt_can_bitrate(uint32_t kernel_hz, const hwt_can_timing_t *t)
{
    uint32_t tq = 1u + t->seg1 + t->seg2;
    if (!t->prescaler || tq < 3) return 0;
    return kernel_hz / (t->prescaler * tq);
}

uint32_t hwt_can_sample_permille(const hwt_can_timing_t *t)
{
    uint32_t tq = 1u + t->seg1 + t->seg2;
    return tq ? (1u + t->seg1) * 1000u / tq : 0;
}

const char *hwt_can_lec_name(uint32_t lec)
{
    static const char *const names[8] = {
        "none", "stuff", "form", "ack (nobody acknowledged)", "bit1", "bit0", "crc", "-"};
    return names[lec & 7u];
}
