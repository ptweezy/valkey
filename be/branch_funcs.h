/* Extracted from src/hyperloglog.c on hll-histogram-pad. */
static void hllDenseRegHisto(uint8_t *registers, int *reghisto) {
    int j;

    /* Default is to use 16384 registers 6 bits each. The code works
     * with other values by modifying the defines, but for our target value
     * we take a faster path with unrolled loops. */
    if (HLL_REGISTERS == 16384 && HLL_BITS == 6) {
        /* Most registers hold one of a few values, so incrementing a single
         * histogram makes each increment wait on the previous store to the
         * same counter. Spread the increments over four histograms and add
         * them up at the end. The histograms are 68 counters apart, so that a
         * value doesn't sit at the same offset within a cache line in every
         * histogram, which is measurably faster on Neoverse cores. */
        int h[4][68] = {{0}};
        int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3];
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
            h0[(a >> 24) & 63]++;
            h1[(a >> 30) & 63]++;
            h2[(a >> 36) & 63]++;
            h3[(a >> 42) & 63]++;
            h0[b & 63]++;
            h1[(b >> 6) & 63]++;
            h2[(b >> 12) & 63]++;
            h3[(b >> 18) & 63]++;
            h0[(b >> 24) & 63]++;
            h1[(b >> 30) & 63]++;
            h2[(b >> 36) & 63]++;
            h3[(b >> 42) & 63]++;

            r += 12;
        }
        for (j = 0; j < 64; j++) {
            reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j];
        }
    } else {
        for (j = 0; j < HLL_REGISTERS; j++) {
            unsigned long reg;
            HLL_DENSE_GET_REGISTER(reg, registers, j);
            reghisto[reg]++;
        }
    }
}

static void hllRawRegHisto(uint8_t *registers, int *reghisto) {
    /* Four histograms and a separate zero count, so that back to back
     * increments of the same counter don't wait on each other. See
     * hllDenseRegHisto(). */
    int h[4][68] = {{0}};
    int *h0 = h[0], *h1 = h[1], *h2 = h[2], *h3 = h[3];
    int zeros = 0;
    int j;

    for (j = 0; j < HLL_REGISTERS; j += 8) {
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
            h0[(w >> 32) & 0xff]++;
            h1[(w >> 40) & 0xff]++;
            h2[(w >> 48) & 0xff]++;
            h3[w >> 56]++;
        }
    }
    reghisto[0] += zeros;
    for (j = 0; j < 64; j++) {
        reghisto[j] += h0[j] + h1[j] + h2[j] + h3[j];
    }
}
