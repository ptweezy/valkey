/* Check that the branch's register histograms match unstable's on the host's
 * byte order (run on s390x under qemu for big-endian). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HLL_P 14
#define HLL_REGISTERS (1 << HLL_P)
#define HLL_BITS 6
#define HLL_REGISTER_MAX ((1 << HLL_BITS) - 1)
#define HLL_DENSE_SIZE (((HLL_REGISTERS * HLL_BITS) + 7) / 8)

static inline uint64_t bswap64(uint64_t x) { return __builtin_bswap64(x); }
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define intrev64ifbe(v) (v)
#else
#define intrev64ifbe(v) bswap64(v)
#endif

#define HLL_DENSE_GET_REGISTER(target, p, regnum)                 \
    do {                                                          \
        uint8_t *_p = (uint8_t *)p;                               \
        unsigned long _byte = regnum * HLL_BITS / 8;              \
        unsigned long _fb = regnum * HLL_BITS & 7;                \
        unsigned long _fb8 = 8 - _fb;                             \
        unsigned long b0 = _p[_byte];                             \
        unsigned long b1 = _p[_byte + 1];                         \
        target = ((b0 >> _fb) | (b1 << _fb8)) & HLL_REGISTER_MAX; \
    } while (0)
#define HLL_DENSE_SET_REGISTER(p, regnum, val)         \
    do {                                               \
        uint8_t *_p = (uint8_t *)p;                    \
        unsigned long _byte = (regnum) * HLL_BITS / 8; \
        unsigned long _fb = (regnum) * HLL_BITS & 7;   \
        unsigned long _fb8 = 8 - _fb;                  \
        unsigned long _v = (val);                      \
        _p[_byte] &= ~(HLL_REGISTER_MAX << _fb);       \
        _p[_byte] |= _v << _fb;                        \
        _p[_byte + 1] &= ~(HLL_REGISTER_MAX >> _fb8);  \
        _p[_byte + 1] |= _v >> _fb8;                   \
    } while (0)

#include "base_funcs.h"
#include "branch_funcs.h"

static uint64_t rng = 88172645463325252ULL;
static uint64_t next(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

/* kind 0: uniform 0-63, 1: mostly zero, 2: a few adjacent values, 3: HLL-like. */
static unsigned value(int kind, unsigned base) {
    switch (kind) {
    case 0: return next() % 64;
    case 1: return next() % 100 < 5 ? next() % 64 : 0;
    case 2: return base + next() % 4;
    default: { unsigned v = 1; while (v < 51 && (next() & 1)) v++; return v > 63 ? 63 : v; }
    }
}

int main(void) {
    static uint8_t dense[HLL_DENSE_SIZE + 1], raw[HLL_REGISTERS];
    long checks = 0;
    for (int iter = 0; iter < 4000; iter++) {
        int kind = iter % 4;
        unsigned base = next() % 60;
        memset(dense, 0, sizeof(dense));
        for (int i = 0; i < HLL_REGISTERS; i++) {
            unsigned v = value(kind, base);
            HLL_DENSE_SET_REGISTER(dense, i, v);
            raw[i] = (uint8_t)value(kind, base);
        }
        if (iter % 7 == 0) memset(raw + (next() % ((HLL_REGISTERS - 4096) / 8)) * 8, 0, 4096); /* whole zero words */
        int a[64], b[64];
        /* Into a zeroed histogram and into a non-zero one. */
        for (int pre = 0; pre < 2; pre++) {
            for (int j = 0; j < 64; j++) a[j] = b[j] = pre ? j * 3 + 1 : 0;
            baseDenseRegHisto(dense, a);
            hllDenseRegHisto(dense, b);
            if (memcmp(a, b, sizeof(a))) { printf("dense mismatch, iter %d kind %d\n", iter, kind); return 1; }
            for (int j = 0; j < 64; j++) a[j] = b[j] = pre ? j * 5 + 2 : 0;
            baseRawRegHisto(raw, a);
            hllRawRegHisto(raw, b);
            if (memcmp(a, b, sizeof(a))) { printf("raw mismatch, iter %d kind %d\n", iter, kind); return 1; }
            checks += 2;
        }
    }
    printf("ok: %ld histogram comparisons match on a %s-endian host\n", checks,
           __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ ? "little" : "big");
    return 0;
}
