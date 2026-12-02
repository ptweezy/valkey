/* Function-level benchmark of the HLL register histogram variants.
 * Registers come from valkey's own hash (MurmurHash64A, seed 0xadc83b19)
 * and register update rule, so the value distributions match PFADD.
 *
 *   hllbench [-s samples] [-n calls] [-v variant,variant,...] [-c case,...]
 *
 * Prints, per case, the median and min ns per histogram call for each
 * variant, plus each variant's speed relative to the first one listed.
 * Every variant's histogram is checked against the first variant's. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "kernels.h"

#define HLL_P 14
#define HLL_Q (64 - HLL_P)
#define HLL_REGISTERS (1 << HLL_P)
#define HLL_P_MASK (HLL_REGISTERS - 1)
#define HLL_BITS 6
#define HLL_REGISTER_MAX ((1 << HLL_BITS) - 1)
#define HLL_DENSE_SIZE (((HLL_REGISTERS * HLL_BITS) + 7) / 8)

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

static uint64_t MurmurHash64A(const void *key, size_t len, unsigned int seed) {
    const uint64_t m = 0xc6a4a7935bd1e995;
    const int r = 47;
    uint64_t h = seed ^ (len * m);
    const uint8_t *data = (const uint8_t *)key;
    const uint8_t *end = data + (len - (len & 7));
    while (data != end) {
        uint64_t k;
        memcpy(&k, data, 8);
        k *= m;
        k ^= k >> r;
        k *= m;
        h ^= k;
        h *= m;
        data += 8;
    }
    switch (len & 7) {
    case 7: h ^= (uint64_t)data[6] << 48; /* fall-thru */
    case 6: h ^= (uint64_t)data[5] << 40; /* fall-thru */
    case 5: h ^= (uint64_t)data[4] << 32; /* fall-thru */
    case 4: h ^= (uint64_t)data[3] << 24; /* fall-thru */
    case 3: h ^= (uint64_t)data[2] << 16; /* fall-thru */
    case 2: h ^= (uint64_t)data[1] << 8;  /* fall-thru */
    case 1: h ^= (uint64_t)data[0]; h *= m;
    };
    h ^= h >> r;
    h *= m;
    h ^= h >> r;
    return h;
}

/* PFADD of n distinct 8-byte elements into a dense HLL (+1 pad byte like
 * the sds terminator). */
static void build_dense(uint8_t *regs, long n, unsigned tag) {
    memset(regs, 0, HLL_DENSE_SIZE + 1);
    for (long i = 0; i < n; i++) {
        uint64_t key = ((uint64_t)tag << 40) | (uint64_t)i;
        uint64_t hash = MurmurHash64A(&key, 8, 0xadc83b19ULL);
        long index = hash & HLL_P_MASK;
        hash >>= HLL_P;
        hash |= ((uint64_t)1 << HLL_Q);
        int count = 1 + __builtin_ctzll(hash);
        unsigned long old;
        HLL_DENSE_GET_REGISTER(old, regs, index);
        if ((unsigned long)count > old) HLL_DENSE_SET_REGISTER(regs, index, count);
    }
}

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e9 + ts.tv_nsec;
}

/* Each wrapper mirrors hllCount(): a zeroed local histogram, the kernel
 * inlined into it, then the result read back. */
#define RUN(name)                                                     \
    __attribute__((noinline)) static void run_##name(uint8_t *regs, int *out) { \
        int reghisto[64] = {0};                                       \
        name(regs, reghisto);                                         \
        memcpy(out, reghisto, sizeof(reghisto));                      \
    }
RUN(d_base) RUN(d_head) RUN(d_1h_words) RUN(d_4h_bytes) RUN(d_2h_words)
RUN(r_base) RUN(r_head) RUN(r_zeros)
RUN(d_head_mc) RUN(d_4h_ilv) RUN(d_4h_pad) RUN(d_2h_ilv) RUN(r_4h_ilv) RUN(d_8h) RUN(d_16h) RUN(r_8h) RUN(r_head_w) RUN(d_pr8) RUN(r_pr8) RUN(d_ptr8) RUN(r_ptr8) RUN(d_4h_padp) RUN(d_8h_padp) RUN(r_4h_padp)
RUN(d_4h_s64) RUN(d_4h_s66) RUN(d_4h_s72) RUN(d_4h_s80) RUN(r_4h_s64) RUN(r_4h_s66) RUN(r_4h_s72) RUN(r_4h_s80) RUN(r_4h_padb)
#ifdef EXTRA_RUNS
EXTRA_RUNS
#endif

typedef void (*runfn)(uint8_t *, int *);
struct variant { const char *name; runfn fn; int raw; };
static struct variant variants[] = {
    {"d_base", run_d_base, 0}, {"d_head", run_d_head, 0}, {"d_1h_words", run_d_1h_words, 0},
    {"d_4h_bytes", run_d_4h_bytes, 0}, {"d_2h_words", run_d_2h_words, 0},
    {"r_base", run_r_base, 1}, {"r_head", run_r_head, 1}, {"r_zeros", run_r_zeros, 1},
    {"d_head_mc", run_d_head_mc, 0}, {"d_4h_ilv", run_d_4h_ilv, 0}, {"d_4h_pad", run_d_4h_pad, 0},
    {"d_2h_ilv", run_d_2h_ilv, 0}, {"r_4h_ilv", run_r_4h_ilv, 1}, {"d_8h", run_d_8h, 0}, {"d_16h", run_d_16h, 0},
    {"r_8h", run_r_8h, 1}, {"r_head_w", run_r_head_w, 1},
    {"d_pr8", run_d_pr8, 0}, {"r_pr8", run_r_pr8, 1},
    {"d_ptr8", run_d_ptr8, 0}, {"r_ptr8", run_r_ptr8, 1},
    {"d_4h_padp", run_d_4h_padp, 0}, {"d_8h_padp", run_d_8h_padp, 0}, {"r_4h_padp", run_r_4h_padp, 1},
    {"d_4h_s64", run_d_4h_s64, 0}, {"d_4h_s66", run_d_4h_s66, 0}, {"d_4h_s72", run_d_4h_s72, 0}, {"d_4h_s80", run_d_4h_s80, 0},
    {"r_4h_s64", run_r_4h_s64, 1}, {"r_4h_s66", run_r_4h_s66, 1}, {"r_4h_s72", run_r_4h_s72, 1}, {"r_4h_s80", run_r_4h_s80, 1}, {"r_4h_padb", run_r_4h_padb, 1},
#ifdef EXTRA_VARIANTS
    EXTRA_VARIANTS
#endif
};
#define NVARIANTS (int)(sizeof(variants) / sizeof(variants[0]))

/* name, keys, elements per key. keys == 1 is a dense case, else raw. */
struct bcase { const char *name; int keys; long n; };
static struct bcase cases[] = {
    {"dense_5k", 1, 5000},       {"dense_20k", 1, 20000},   {"dense_200k", 1, 200000},
    {"dense_1m", 1, 1000000},    {"dense_10m", 1, 10000000}, {"dense_100m", 1, 100000000},
    {"raw_2x500", 2, 500}, {"raw_2x3k", 2, 3000}, {"raw_2x20k", 2, 20000},     {"raw_2x1m", 2, 1000000},  {"raw_5x1m", 5, 1000000},
};
#define NCASES (int)(sizeof(cases) / sizeof(cases[0]))

#define NDATA 4 /* distinct HLLs per case, cycled, so no predictor learns one */

static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static int in_list(const char *list, const char *name) {
    if (!list) return 1;
    size_t n = strlen(name);
    for (const char *p = list; *p;) {
        const char *e = strchr(p, ',');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l == n && !memcmp(p, name, n)) return 1;
        if (!e) break;
        p = e + 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    int samples = 31, calls = 200;
    const char *vlist = NULL, *clist = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc) samples = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) calls = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-v") && i + 1 < argc) vlist = argv[++i];
        else if (!strcmp(argv[i], "-c") && i + 1 < argc) clist = argv[++i];
        else { fprintf(stderr, "usage: %s [-s samples] [-n calls] [-v variants] [-c cases]\n", argv[0]); return 1; }
    }

    /* Keep variant order as given on the command line. */
    int vidx[64], nv = 0;
    if (vlist) {
        for (const char *p = vlist; *p;) {
            const char *e = strchr(p, ',');
            size_t l = e ? (size_t)(e - p) : strlen(p);
            for (int v = 0; v < NVARIANTS; v++)
                if (strlen(variants[v].name) == l && !memcmp(variants[v].name, p, l)) vidx[nv++] = v;
            if (!e) break;
            p = e + 1;
        }
    } else {
        for (int v = 0; v < NVARIANTS; v++) vidx[nv++] = v;
    }

    for (int c = 0; c < NCASES; c++) {
        struct bcase *bc = &cases[c];
        if (!in_list(clist, bc->name)) continue;
        int raw = bc->keys > 1;
        int cv[64], ncv = 0;
        for (int i = 0; i < nv; i++)
            if (variants[vidx[i]].raw == raw) cv[ncv++] = vidx[i];
        if (!ncv) continue;

        /* Build NDATA inputs. */
        uint8_t *data[NDATA];
        for (int d = 0; d < NDATA; d++) {
            data[d] = aligned_alloc(64, 16448);
            if (!raw) {
                build_dense(data[d], bc->n, 1000 * d);
            } else {
                uint8_t *dense = malloc(HLL_DENSE_SIZE + 1);
                memset(data[d], 0, HLL_REGISTERS);
                for (int k = 0; k < bc->keys; k++) {
                    build_dense(dense, bc->n, 1000 * d + 100 + k);
                    for (int i = 0; i < HLL_REGISTERS; i++) {
                        unsigned long v;
                        HLL_DENSE_GET_REGISTER(v, dense, i);
                        if (v > data[d][i]) data[d][i] = v;
                    }
                }
                free(dense);
            }
        }

        /* Reference histogram from the first variant; describe the data. */
        int ref[NDATA][64], out[64];
        for (int d = 0; d < NDATA; d++) variants[cv[0]].fn(data[d], ref[d]);
        int top = 0, topbin = 0;
        for (int b = 0; b < 64; b++)
            if (ref[0][b] > top) top = ref[0][b], topbin = b;
        printf("%-11s zeros %5.1f%%  top bin %2d = %4.1f%%\n", bc->name, 100.0 * ref[0][0] / HLL_REGISTERS,
               topbin, 100.0 * top / HLL_REGISTERS);
        for (int i = 0; i < ncv; i++) {
            for (int d = 0; d < NDATA; d++) {
                variants[cv[i]].fn(data[d], out);
                if (memcmp(out, ref[d], sizeof(out))) {
                    printf("  MISMATCH: %s differs from %s on %s\n", variants[cv[i]].name, variants[cv[0]].name,
                           bc->name);
                    return 1;
                }
            }
        }

        double *t = malloc(sizeof(double) * ncv * samples);
        for (int warm = 0; warm < 2; warm++)
            for (int i = 0; i < ncv; i++)
                for (int k = 0; k < calls; k++) variants[cv[i]].fn(data[k % NDATA], out);
        for (int s = 0; s < samples; s++) {
            for (int ii = 0; ii < ncv; ii++) {
                int i = (ii + s) % ncv; /* rotate order each sample */
                double t0 = now_ns();
                for (int k = 0; k < calls; k++) variants[cv[i]].fn(data[k % NDATA], out);
                t[i * samples + s] = (now_ns() - t0) / calls;
            }
        }
        double med0 = 0;
        for (int i = 0; i < ncv; i++) {
            double *ti = &t[i * samples];
            qsort(ti, samples, sizeof(double), cmpd);
            double med = ti[samples / 2], mn = ti[0];
            if (i == 0) med0 = med;
            printf("  %-14s median %8.0f ns  min %8.0f ns  %5.2fx\n", variants[cv[i]].name, med, mn, med0 / med);
        }
        free(t);
        for (int d = 0; d < NDATA; d++) free(data[d]);
        fflush(stdout);
    }
    return 0;
}
