/* Register histogram kernels for valkey PR 5226 investigation.
 * d_* take the packed 6-bit dense registers (12288 bytes), r_* take one
 * byte per register (16384 bytes). All add into reghisto[64]. */
#include <stdint.h>
#ifndef KERNELS_FREESTANDING
#include <string.h>
#else
#define memset __builtin_memset
#define memcpy __builtin_memcpy
#endif


#define KINL static inline __attribute__((always_inline))

/* ---- unstable (merge base) ---- */
KINL void d_base(uint8_t *registers, int *reghisto) {
    uint8_t *r = registers;
    unsigned long r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, r13, r14, r15;
    for (int j = 0; j < 1024; j++) {
        r0 = r[0] & 63;
        r1 = (r[0] >> 6 | r[1] << 2) & 63;
        r2 = (r[1] >> 4 | r[2] << 4) & 63;
        r3 = (r[2] >> 2) & 63;
        r4 = r[3] & 63;
        r5 = (r[3] >> 6 | r[4] << 2) & 63;
        r6 = (r[4] >> 4 | r[5] << 4) & 63;
        r7 = (r[5] >> 2) & 63;
        r8 = r[6] & 63;
        r9 = (r[6] >> 6 | r[7] << 2) & 63;
        r10 = (r[7] >> 4 | r[8] << 4) & 63;
        r11 = (r[8] >> 2) & 63;
        r12 = r[9] & 63;
        r13 = (r[9] >> 6 | r[10] << 2) & 63;
        r14 = (r[10] >> 4 | r[11] << 4) & 63;
        r15 = (r[11] >> 2) & 63;
        reghisto[r0]++; reghisto[r1]++; reghisto[r2]++; reghisto[r3]++;
        reghisto[r4]++; reghisto[r5]++; reghisto[r6]++; reghisto[r7]++;
        reghisto[r8]++; reghisto[r9]++; reghisto[r10]++; reghisto[r11]++;
        reghisto[r12]++; reghisto[r13]++; reghisto[r14]++; reghisto[r15]++;
        r += 12;
    }
}

KINL void r_base(uint8_t *registers, int *reghisto) {
    uint64_t *word = (uint64_t *)registers;
    uint8_t *bytes;
    for (int j = 0; j < 16384 / 8; j++) {
        if (*word == 0) {
            reghisto[0] += 8;
        } else {
            bytes = (uint8_t *)word;
            reghisto[bytes[0]]++; reghisto[bytes[1]]++;
            reghisto[bytes[2]]++; reghisto[bytes[3]]++;
            reghisto[bytes[4]]++; reghisto[bytes[5]]++;
            reghisto[bytes[6]]++; reghisto[bytes[7]]++;
        }
        word++;
    }
}

/* ---- PR head (c6b0676d4) ---- */
#define LOAD_A(r) ((uint64_t)r[0] | (uint64_t)r[1] << 8 | (uint64_t)r[2] << 16 | (uint64_t)r[3] << 24 | \
                   (uint64_t)r[4] << 32 | (uint64_t)r[5] << 40 | (uint64_t)r[6] << 48 | (uint64_t)r[7] << 56)
#define LOAD_B(r) ((uint64_t)r[4] | (uint64_t)r[5] << 8 | (uint64_t)r[6] << 16 | (uint64_t)r[7] << 24 | \
                   (uint64_t)r[8] << 32 | (uint64_t)r[9] << 40 | (uint64_t)r[10] << 48 | (uint64_t)r[11] << 56)

KINL void d_head(uint8_t *registers, int *reghisto) {
    int h1[64] = {0}, h2[64] = {0}, h3[64] = {0};
    int *h0 = reghisto;
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) {
        uint64_t a = LOAD_A(r);
        uint64_t b = LOAD_B(r);
        b >>= 16;
        h0[a & 63]++; h1[(a >> 6) & 63]++; h2[(a >> 12) & 63]++; h3[(a >> 18) & 63]++;
        h0[(a >> 24) & 63]++; h1[(a >> 30) & 63]++; h2[(a >> 36) & 63]++; h3[(a >> 42) & 63]++;
        h0[b & 63]++; h1[(b >> 6) & 63]++; h2[(b >> 12) & 63]++; h3[(b >> 18) & 63]++;
        h0[(b >> 24) & 63]++; h1[(b >> 30) & 63]++; h2[(b >> 36) & 63]++; h3[(b >> 42) & 63]++;
        r += 12;
    }
    for (int j = 0; j < 64; j++) reghisto[j] += h1[j] + h2[j] + h3[j];
}

KINL void r_head(uint8_t *registers, int *reghisto) {
    uint64_t *word = (uint64_t *)registers;
    uint8_t *bytes;
    int h1[64] = {0}, h2[64] = {0}, h3[64] = {0};
    int *h0 = reghisto;
    int zeros = 0;
    for (int j = 0; j < 16384 / 8; j++) {
        if (*word == 0) {
            zeros += 8;
        } else {
            bytes = (uint8_t *)word;
            h0[bytes[0]]++; h1[bytes[1]]++; h2[bytes[2]]++; h3[bytes[3]]++;
            h0[bytes[4]]++; h1[bytes[5]]++; h2[bytes[6]]++; h3[bytes[7]]++;
        }
        word++;
    }
    reghisto[0] += zeros;
    for (int j = 0; j < 64; j++) reghisto[j] += h1[j] + h2[j] + h3[j];
}

/* ---- ablations ---- */

/* One histogram, 64-bit word extraction (isolates the extraction change). */
KINL void d_1h_words(uint8_t *registers, int *h0) {
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) {
        uint64_t a = LOAD_A(r);
        uint64_t b = LOAD_B(r) >> 16;
        for (int k = 0; k < 48; k += 6) h0[(a >> k) & 63]++;
        for (int k = 0; k < 48; k += 6) h0[(b >> k) & 63]++;
        r += 12;
    }
}

/* Four histograms, unstable's byte extraction ("four histograms alone"). */
KINL void d_4h_bytes(uint8_t *registers, int *reghisto) {
    int h1[64] = {0}, h2[64] = {0}, h3[64] = {0};
    int *h0 = reghisto;
    uint8_t *r = registers;
    unsigned long r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, r13, r14, r15;
    for (int j = 0; j < 1024; j++) {
        r0 = r[0] & 63;
        r1 = (r[0] >> 6 | r[1] << 2) & 63;
        r2 = (r[1] >> 4 | r[2] << 4) & 63;
        r3 = (r[2] >> 2) & 63;
        r4 = r[3] & 63;
        r5 = (r[3] >> 6 | r[4] << 2) & 63;
        r6 = (r[4] >> 4 | r[5] << 4) & 63;
        r7 = (r[5] >> 2) & 63;
        r8 = r[6] & 63;
        r9 = (r[6] >> 6 | r[7] << 2) & 63;
        r10 = (r[7] >> 4 | r[8] << 4) & 63;
        r11 = (r[8] >> 2) & 63;
        r12 = r[9] & 63;
        r13 = (r[9] >> 6 | r[10] << 2) & 63;
        r14 = (r[10] >> 4 | r[11] << 4) & 63;
        r15 = (r[11] >> 2) & 63;
        h0[r0]++; h1[r1]++; h2[r2]++; h3[r3]++;
        h0[r4]++; h1[r5]++; h2[r6]++; h3[r7]++;
        h0[r8]++; h1[r9]++; h2[r10]++; h3[r11]++;
        h0[r12]++; h1[r13]++; h2[r14]++; h3[r15]++;
        r += 12;
    }
    for (int j = 0; j < 64; j++) reghisto[j] += h1[j] + h2[j] + h3[j];
}

/* Two histograms, word extraction. */
KINL void d_2h_words(uint8_t *registers, int *reghisto) {
    int h1[64] = {0};
    int *h0 = reghisto;
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) {
        uint64_t a = LOAD_A(r);
        uint64_t b = LOAD_B(r) >> 16;
        h0[a & 63]++; h1[(a >> 6) & 63]++; h0[(a >> 12) & 63]++; h1[(a >> 18) & 63]++;
        h0[(a >> 24) & 63]++; h1[(a >> 30) & 63]++; h0[(a >> 36) & 63]++; h1[(a >> 42) & 63]++;
        h0[b & 63]++; h1[(b >> 6) & 63]++; h0[(b >> 12) & 63]++; h1[(b >> 18) & 63]++;
        h0[(b >> 24) & 63]++; h1[(b >> 30) & 63]++; h0[(b >> 36) & 63]++; h1[(b >> 42) & 63]++;
        r += 12;
    }
    for (int j = 0; j < 64; j++) reghisto[j] += h1[j];
}

/* Raw: only the local zero counter (no split). */
KINL void r_zeros(uint8_t *registers, int *reghisto) {
    uint64_t *word = (uint64_t *)registers;
    uint8_t *bytes;
    int zeros = 0;
    for (int j = 0; j < 16384 / 8; j++) {
        if (*word == 0) {
            zeros += 8;
        } else {
            bytes = (uint8_t *)word;
            reghisto[bytes[0]]++; reghisto[bytes[1]]++;
            reghisto[bytes[2]]++; reghisto[bytes[3]]++;
            reghisto[bytes[4]]++; reghisto[bytes[5]]++;
            reghisto[bytes[6]]++; reghisto[bytes[7]]++;
        }
        word++;
    }
    reghisto[0] += zeros;
}

/* ---- layout / extraction variants ---- */

/* Little-endian 64-bit load that compilers keep as one load (the harness
 * only runs on little-endian hosts; a real patch would swap on BE). */
KINL uint64_t load64le(const uint8_t *p) {
    uint64_t v;
    __builtin_memcpy(&v, p, 8);
    return v;
}

/* PR head, but the two words come from memcpy loads. */
KINL void d_head_mc(uint8_t *registers, int *reghisto) {
    int h1[64] = {0}, h2[64] = {0}, h3[64] = {0};
    int *h0 = reghisto;
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) {
        uint64_t a = load64le(r);
        uint64_t b = load64le(r + 4) >> 16;
        h0[a & 63]++; h1[(a >> 6) & 63]++; h2[(a >> 12) & 63]++; h3[(a >> 18) & 63]++;
        h0[(a >> 24) & 63]++; h1[(a >> 30) & 63]++; h2[(a >> 36) & 63]++; h3[(a >> 42) & 63]++;
        h0[b & 63]++; h1[(b >> 6) & 63]++; h2[(b >> 12) & 63]++; h3[(b >> 18) & 63]++;
        h0[(b >> 24) & 63]++; h1[(b >> 30) & 63]++; h2[(b >> 36) & 63]++; h3[(b >> 42) & 63]++;
        r += 12;
    }
    for (int j = 0; j < 64; j++) reghisto[j] += h1[j] + h2[j] + h3[j];
}

/* Four histograms interleaved: counter for (copy k, value v) at h[v*4+k],
 * so all copies of one value share a 16-byte block. */
#define ILV4(v, k) h[((v) << 2) | (k)]++
KINL void d_4h_ilv(uint8_t *registers, int *reghisto) {
    int h[256] = {0};
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) {
        uint64_t a = load64le(r);
        uint64_t b = load64le(r + 4) >> 16;
        ILV4(a & 63, 0); ILV4((a >> 6) & 63, 1); ILV4((a >> 12) & 63, 2); ILV4((a >> 18) & 63, 3);
        ILV4((a >> 24) & 63, 0); ILV4((a >> 30) & 63, 1); ILV4((a >> 36) & 63, 2); ILV4((a >> 42) & 63, 3);
        ILV4(b & 63, 0); ILV4((b >> 6) & 63, 1); ILV4((b >> 12) & 63, 2); ILV4((b >> 18) & 63, 3);
        ILV4((b >> 24) & 63, 0); ILV4((b >> 30) & 63, 1); ILV4((b >> 36) & 63, 2); ILV4((b >> 42) & 63, 3);
        r += 12;
    }
    for (int j = 0; j < 64; j++) reghisto[j] += h[4 * j] + h[4 * j + 1] + h[4 * j + 2] + h[4 * j + 3];
}

/* Four separate histograms with a 272-byte stride, so the same value in
 * different copies lands 16 bytes apart within a line instead of at the
 * same offset. */
KINL void d_4h_pad(uint8_t *registers, int *reghisto) {
    int h[4][68] = {{0}};
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) {
        uint64_t a = load64le(r);
        uint64_t b = load64le(r + 4) >> 16;
        h[0][a & 63]++; h[1][(a >> 6) & 63]++; h[2][(a >> 12) & 63]++; h[3][(a >> 18) & 63]++;
        h[0][(a >> 24) & 63]++; h[1][(a >> 30) & 63]++; h[2][(a >> 36) & 63]++; h[3][(a >> 42) & 63]++;
        h[0][b & 63]++; h[1][(b >> 6) & 63]++; h[2][(b >> 12) & 63]++; h[3][(b >> 18) & 63]++;
        h[0][(b >> 24) & 63]++; h[1][(b >> 30) & 63]++; h[2][(b >> 36) & 63]++; h[3][(b >> 42) & 63]++;
        r += 12;
    }
    for (int j = 0; j < 64; j++) reghisto[j] += h[0][j] + h[1][j] + h[2][j] + h[3][j];
}

/* Two interleaved histograms. */
#define ILV2(v, k) h[((v) << 1) | (k)]++
KINL void d_2h_ilv(uint8_t *registers, int *reghisto) {
    int h[128] = {0};
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) {
        uint64_t a = load64le(r);
        uint64_t b = load64le(r + 4) >> 16;
        ILV2(a & 63, 0); ILV2((a >> 6) & 63, 1); ILV2((a >> 12) & 63, 0); ILV2((a >> 18) & 63, 1);
        ILV2((a >> 24) & 63, 0); ILV2((a >> 30) & 63, 1); ILV2((a >> 36) & 63, 0); ILV2((a >> 42) & 63, 1);
        ILV2(b & 63, 0); ILV2((b >> 6) & 63, 1); ILV2((b >> 12) & 63, 0); ILV2((b >> 18) & 63, 1);
        ILV2((b >> 24) & 63, 0); ILV2((b >> 30) & 63, 1); ILV2((b >> 36) & 63, 0); ILV2((b >> 42) & 63, 1);
        r += 12;
    }
    for (int j = 0; j < 64; j++) reghisto[j] += h[2 * j] + h[2 * j + 1];
}

/* Raw: four interleaved histograms plus the zero counter, bytes taken from
 * one 64-bit load. */
KINL void r_4h_ilv(uint8_t *registers, int *reghisto) {
    int h[256] = {0};
    int zeros = 0;
    for (int j = 0; j < 16384; j += 8) {
        uint64_t w = load64le(registers + j);
        if (w == 0) {
            zeros += 8;
        } else {
            ILV4(w & 0xff, 0); ILV4((w >> 8) & 0xff, 1); ILV4((w >> 16) & 0xff, 2); ILV4((w >> 24) & 0xff, 3);
            ILV4((w >> 32) & 0xff, 0); ILV4((w >> 40) & 0xff, 1); ILV4((w >> 48) & 0xff, 2); ILV4(w >> 56, 3);
        }
    }
    reghisto[0] += zeros;
    for (int j = 0; j < 64; j++) reghisto[j] += h[4 * j] + h[4 * j + 1] + h[4 * j + 2] + h[4 * j + 3];
}

/* N separate histograms, register slot s goes to copy s % N. */
#define DEF_NH(NAME, N)                                                             \
KINL void NAME(uint8_t *registers, int *reghisto) {                                 \
    int h[N][64];                                                                   \
    memset(h, 0, sizeof(h));                                                        \
    uint8_t *r = registers;                                                         \
    for (int j = 0; j < 1024; j++) {                                                \
        uint64_t a = load64le(r);                                                   \
        uint64_t b = load64le(r + 4) >> 16;                                         \
        for (int k = 0; k < 8; k++) h[k % N][(a >> (6 * k)) & 63]++;                \
        for (int k = 0; k < 8; k++) h[(8 + k) % N][(b >> (6 * k)) & 63]++;          \
        r += 12;                                                                    \
    }                                                                               \
    for (int j = 0; j < 64; j++) {                                                  \
        int s = 0;                                                                  \
        for (int k = 0; k < N; k++) s += h[k][j];                                   \
        reghisto[j] += s;                                                           \
    }                                                                               \
}
DEF_NH(d_8h, 8)
DEF_NH(d_16h, 16)

/* Raw: 8 copies plus the zero counter, bytes from one 64-bit load. */
KINL void r_8h(uint8_t *registers, int *reghisto) {
    int h[8][64];
    memset(h, 0, sizeof(h));
    int zeros = 0;
    for (int j = 0; j < 16384; j += 8) {
        uint64_t w = load64le(registers + j);
        if (w == 0) {
            zeros += 8;
        } else {
            for (int k = 0; k < 8; k++) h[k][(w >> (8 * k)) & 0xff]++;
        }
    }
    reghisto[0] += zeros;
    for (int j = 0; j < 64; j++) {
        int s = 0;
        for (int k = 0; k < 8; k++) s += h[k][j];
        reghisto[j] += s;
    }
}

/* Raw: PR head but bytes from one 64-bit load (gcc otherwise reloads each byte). */
KINL void r_head_w(uint8_t *registers, int *reghisto) {
    int h1[64] = {0}, h2[64] = {0}, h3[64] = {0};
    int *h0 = reghisto;
    int zeros = 0;
    for (int j = 0; j < 16384; j += 8) {
        uint64_t w = load64le(registers + j);
        if (w == 0) {
            zeros += 8;
        } else {
            h0[w & 0xff]++; h1[(w >> 8) & 0xff]++; h2[(w >> 16) & 0xff]++; h3[(w >> 24) & 0xff]++;
            h0[(w >> 32) & 0xff]++; h1[(w >> 40) & 0xff]++; h2[(w >> 48) & 0xff]++; h3[w >> 56]++;
        }
    }
    reghisto[0] += zeros;
    for (int j = 0; j < 64; j++) reghisto[j] += h1[j] + h2[j] + h3[j];
}

/* ---- 8 separate histograms, an earlier candidate (intrev64ifbe is a no-op on LE) ---- */
#ifndef intrev64ifbe
#define intrev64ifbe(v) (v)
#endif
KINL void d_pr8(uint8_t *registers, int *reghisto) {
    int j;
        /* Most registers hold one of a few values, so incrementing a single
         * histogram makes each increment wait on the previous store to the
         * same counter. Spread the increments over eight histograms and add
         * them up at the end. */
        int h1[64] = {0}, h2[64] = {0}, h3[64] = {0}, h4[64] = {0};
        int h5[64] = {0}, h6[64] = {0}, h7[64] = {0};
        int *h0 = reghisto;
        uint8_t *r = registers;
        for (j = 0; j < 1024; j++) {
            /* Handle 16 registers (12 bytes) per iteration. Bytes 0-5 hold
             * registers 0-7 and bytes 6-11 hold registers 8-15. Both 64 bit
             * words stay within the 12 bytes: the second one starts at byte 4
             * and is shifted down by 16 bits. */
            uint64_t a, b;
            memcpy(&a, r, sizeof(a));
            memcpy(&b, r + 4, sizeof(b));
            a = intrev64ifbe(a);
            b = intrev64ifbe(b) >> 16;

            h0[a & 63]++;
            h1[(a >> 6) & 63]++;
            h2[(a >> 12) & 63]++;
            h3[(a >> 18) & 63]++;
            h4[(a >> 24) & 63]++;
            h5[(a >> 30) & 63]++;
            h6[(a >> 36) & 63]++;
            h7[(a >> 42) & 63]++;
            h0[b & 63]++;
            h1[(b >> 6) & 63]++;
            h2[(b >> 12) & 63]++;
            h3[(b >> 18) & 63]++;
            h4[(b >> 24) & 63]++;
            h5[(b >> 30) & 63]++;
            h6[(b >> 36) & 63]++;
            h7[(b >> 42) & 63]++;

            r += 12;
        }
        for (j = 0; j < 64; j++) {
            reghisto[j] += h1[j] + h2[j] + h3[j] + h4[j] + h5[j] + h6[j] + h7[j];
        }
}
KINL void r_pr8(uint8_t *registers, int *reghisto) {
    /* Eight histograms and a separate zero count, so that back to back
     * increments of the same counter don't wait on each other. See
     * hllDenseRegHisto(). */
    int h1[64] = {0}, h2[64] = {0}, h3[64] = {0}, h4[64] = {0};
    int h5[64] = {0}, h6[64] = {0}, h7[64] = {0};
    int *h0 = reghisto;
    int zeros = 0;
    int j;

    for (j = 0; j < 16384; j += 8) {
        uint64_t w;
        memcpy(&w, registers + j, sizeof(w));
        if (w == 0) {
            zeros += 8;
        } else {
            /* One register per byte. The byte order doesn't matter, since
             * every byte is counted once. */
            h0[w & 0xff]++;
            h1[(w >> 8) & 0xff]++;
            h2[(w >> 16) & 0xff]++;
            h3[(w >> 24) & 0xff]++;
            h4[(w >> 32) & 0xff]++;
            h5[(w >> 40) & 0xff]++;
            h6[(w >> 48) & 0xff]++;
            h7[w >> 56]++;
        }
    }
    reghisto[0] += zeros;
    for (j = 0; j < 64; j++) {
        reghisto[j] += h1[j] + h2[j] + h3[j] + h4[j] + h5[j] + h6[j] + h7[j];
    }
}

/* ---- 8-copy formulations (gcc on aarch64 spills in d_pr8; d_ptr8 keeps a base register per copy) ---- */
/* 8-copy formulations, to see which one gcc on aarch64 keeps in base registers. */
#ifndef intrev64ifbe
#define intrev64ifbe(v) (v)
#endif
#define INC16(H0, H1, H2, H3, H4, H5, H6, H7)                                            \
    H0[a & 63]++; H1[(a >> 6) & 63]++; H2[(a >> 12) & 63]++; H3[(a >> 18) & 63]++;       \
    H4[(a >> 24) & 63]++; H5[(a >> 30) & 63]++; H6[(a >> 36) & 63]++; H7[(a >> 42) & 63]++; \
    H0[b & 63]++; H1[(b >> 6) & 63]++; H2[(b >> 12) & 63]++; H3[(b >> 18) & 63]++;       \
    H4[(b >> 24) & 63]++; H5[(b >> 30) & 63]++; H6[(b >> 36) & 63]++; H7[(b >> 42) & 63]++;
#define LOADAB uint64_t a, b; memcpy(&a, r, 8); memcpy(&b, r + 4, 8); a = intrev64ifbe(a); b = intrev64ifbe(b) >> 16;

/* separate arrays, reghisto is copy 0 */
KINL void d_sep8(uint8_t *registers, int *reghisto) {
    int h1[64] = {0}, h2[64] = {0}, h3[64] = {0}, h4[64] = {0}, h5[64] = {0}, h6[64] = {0}, h7[64] = {0};
    int *h0 = reghisto;
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) { LOADAB INC16(h0, h1, h2, h3, h4, h5, h6, h7) r += 12; }
    for (int j = 0; j < 64; j++) reghisto[j] += h1[j] + h2[j] + h3[j] + h4[j] + h5[j] + h6[j] + h7[j];
}
/* one 2D array, pointer per copy */
KINL void d_ptr8(uint8_t *registers, int *reghisto) {
    int h[8][64] = {{0}};
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3], *h4 = h[4], *h5 = h[5], *h6 = h[6], *h7 = h[7];
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) { LOADAB INC16(h0, h1, h2, h3, h4, h5, h6, h7) r += 12; }
    for (int j = 0; j < 64; j++) reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j] + h4[j] + h5[j] + h6[j] + h7[j];
}
/* one array, copy-major with 64-int stride, explicit offsets */
KINL void d_flat8(uint8_t *registers, int *reghisto) {
    int h[8 * 64] = {0};
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) {
        LOADAB
        h[(a & 63)]++; h[64 + ((a >> 6) & 63)]++; h[128 + ((a >> 12) & 63)]++; h[192 + ((a >> 18) & 63)]++;
        h[256 + ((a >> 24) & 63)]++; h[320 + ((a >> 30) & 63)]++; h[384 + ((a >> 36) & 63)]++; h[448 + ((a >> 42) & 63)]++;
        h[(b & 63)]++; h[64 + ((b >> 6) & 63)]++; h[128 + ((b >> 12) & 63)]++; h[192 + ((b >> 18) & 63)]++;
        h[256 + ((b >> 24) & 63)]++; h[320 + ((b >> 30) & 63)]++; h[384 + ((b >> 36) & 63)]++; h[448 + ((b >> 42) & 63)]++;
        r += 12;
    }
    for (int j = 0; j < 64; j++) {
        int s = 0;
        for (int k = 0; k < 8; k++) s += h[64 * k + j];
        reghisto[j] += s;
    }
}
#define RINC8(H0, H1, H2, H3, H4, H5, H6, H7)                                             \
    H0[w & 0xff]++; H1[(w >> 8) & 0xff]++; H2[(w >> 16) & 0xff]++; H3[(w >> 24) & 0xff]++; \
    H4[(w >> 32) & 0xff]++; H5[(w >> 40) & 0xff]++; H6[(w >> 48) & 0xff]++; H7[w >> 56]++;
KINL void r_sep8(uint8_t *registers, int *reghisto) {
    int h1[64] = {0}, h2[64] = {0}, h3[64] = {0}, h4[64] = {0}, h5[64] = {0}, h6[64] = {0}, h7[64] = {0};
    int *h0 = reghisto;
    int zeros = 0;
    for (int j = 0; j < 16384; j += 8) {
        uint64_t w;
        memcpy(&w, registers + j, 8);
        if (w == 0) zeros += 8;
        else { RINC8(h0, h1, h2, h3, h4, h5, h6, h7) }
    }
    reghisto[0] += zeros;
    for (int j = 0; j < 64; j++) reghisto[j] += h1[j] + h2[j] + h3[j] + h4[j] + h5[j] + h6[j] + h7[j];
}
KINL void r_ptr8(uint8_t *registers, int *reghisto) {
    int h[8][64] = {{0}};
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3], *h4 = h[4], *h5 = h[5], *h6 = h[6], *h7 = h[7];
    int zeros = 0;
    for (int j = 0; j < 16384; j += 8) {
        uint64_t w;
        memcpy(&w, registers + j, 8);
        if (w == 0) zeros += 8;
        else { RINC8(h0, h1, h2, h3, h4, h5, h6, h7) }
    }
    reghisto[0] += zeros;
    for (int j = 0; j < 64; j++) reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j] + h4[j] + h5[j] + h6[j] + h7[j];
}

/* ---- padded layouts in pointer form: copy k starts 272*k bytes in, so the
 * same value in different copies is 16 bytes apart within a line ---- */
KINL void d_4h_padp(uint8_t *registers, int *reghisto) {
    int h[4][68] = {{0}};
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3];
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) { LOADAB INC16(h0, h1, h2, h3, h0, h1, h2, h3) r += 12; }
    for (int j = 0; j < 64; j++) reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j];
}
KINL void d_8h_padp(uint8_t *registers, int *reghisto) {
    int h[8][68] = {{0}};
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3], *h4 = h[4], *h5 = h[5], *h6 = h[6], *h7 = h[7];
    uint8_t *r = registers;
    for (int j = 0; j < 1024; j++) { LOADAB INC16(h0, h1, h2, h3, h4, h5, h6, h7) r += 12; }
    for (int j = 0; j < 64; j++) reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j] + h4[j] + h5[j] + h6[j] + h7[j];
}
KINL void r_4h_padp(uint8_t *registers, int *reghisto) {
    int h[4][68] = {{0}};
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3];
    int zeros = 0;
    for (int j = 0; j < 16384; j += 8) {
        uint64_t w;
        memcpy(&w, registers + j, 8);
        if (w == 0) zeros += 8;
        else { RINC8(h0, h1, h2, h3, h0, h1, h2, h3) }
    }
    reghisto[0] += zeros;
    for (int j = 0; j < 64; j++) reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j];
}

/* ---- 4 copies in one array with a stride of S counters (68 = d_4h_padp) ---- */
#define DEF_D4S(NAME, S)                                                                  \
KINL void NAME(uint8_t *registers, int *reghisto) {                                       \
    int h[4][S];                                                                          \
    memset(h, 0, sizeof(h));                                                              \
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3];                                   \
    uint8_t *r = registers;                                                               \
    for (int j = 0; j < 1024; j++) { LOADAB INC16(h0, h1, h2, h3, h0, h1, h2, h3) r += 12; } \
    for (int j = 0; j < 64; j++) reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j];            \
}
#define DEF_R4S(NAME, S)                                                                  \
KINL void NAME(uint8_t *registers, int *reghisto) {                                       \
    int h[4][S];                                                                          \
    memset(h, 0, sizeof(h));                                                              \
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3];                                   \
    int zeros = 0;                                                                        \
    for (int j = 0; j < 16384; j += 8) {                                                  \
        uint64_t w;                                                                       \
        memcpy(&w, registers + j, 8);                                                     \
        if (w == 0) zeros += 8;                                                           \
        else { RINC8(h0, h1, h2, h3, h0, h1, h2, h3) }                                    \
    }                                                                                     \
    reghisto[0] += zeros;                                                                 \
    for (int j = 0; j < 64; j++) reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j];            \
}
DEF_D4S(d_4h_s64, 64) DEF_D4S(d_4h_s66, 66) DEF_D4S(d_4h_s72, 72) DEF_D4S(d_4h_s80, 80)
DEF_R4S(r_4h_s64, 64) DEF_R4S(r_4h_s66, 66) DEF_R4S(r_4h_s72, 72) DEF_R4S(r_4h_s80, 80)

/* Raw: padded copies, but the PR's byte loads (gcc on x86 prefers reloading
 * bytes to shifting them out of the word). */
KINL void r_4h_padb(uint8_t *registers, int *reghisto) {
    int h[4][68] = {{0}};
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3];
    uint64_t *word = (uint64_t *)registers;
    int zeros = 0;
    for (int j = 0; j < 16384 / 8; j++) {
        if (*word == 0) {
            zeros += 8;
        } else {
            uint8_t *bytes = (uint8_t *)word;
            h0[bytes[0]]++; h1[bytes[1]]++; h2[bytes[2]]++; h3[bytes[3]]++;
            h0[bytes[4]]++; h1[bytes[5]]++; h2[bytes[6]]++; h3[bytes[7]]++;
        }
        word++;
    }
    reghisto[0] += zeros;
    for (int j = 0; j < 64; j++) reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j];
}
