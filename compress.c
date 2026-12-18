/* SPDX-License-Identifier: MIT */
/*
 * Argo — Self-Extracting C Archives
 * Copyright (c) 2026 Lucy Ada Randall
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include <errno.h>

#ifdef _MSC_VER
#include <windows.h>
#include <process.h>
#include <io.h>
#define fseeko _fseeki64
#define ftello _ftelli64
#else
#include <pthread.h>
#include <unistd.h>
#endif

#ifdef _MSC_VER
typedef HANDLE pthread_t;
static int pthread_create(pthread_t *t, void *a, void *(*f)(void*), void *d) {
    *t = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)f, d, 0, NULL);
    return *t ? 0 : -1;
}
static int pthread_join(pthread_t t, void **r) {
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    return 0;
}
static int hw_threads(void) {
    SYSTEM_INFO si; GetSystemInfo(&si);
    return (int)si.dwNumberOfProcessors;
}
#else
static int hw_threads(void) {
#ifdef _SC_NPROCESSORS_ONLN
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
#else
    return 1;
#endif
}
#endif
#ifdef __SSE2__
#include <emmintrin.h>
#endif

#include "banned.h"

#define MINM 3
#define MAXM 273
#define MXF 64
#define WIN2 (1<<20)
#define WIN1 (1<<21)
#define HB 20
#define HS (1<<HB)
#define HC 256

typedef struct { size_t *hh, *hn; } MState;

static void ms_clear(MState *ms) {
    size_t i;
    for (i = 0; i < HS; i++) ms->hh[i] = (size_t)-1;
}

static MState *ms_new(void) {
    MState *ms = calloc(1, sizeof(MState));
    if (!ms) return NULL;
    ms->hh = malloc(HS * sizeof(size_t));
    ms->hn = calloc(WIN2, sizeof(size_t));
    if (!ms->hh || !ms->hn) { free(ms->hh); free(ms->hn); free(ms); return NULL; }
    ms_clear(ms);
    return ms;
}

static void ms_free(MState *ms) {
    free(ms->hh); free(ms->hn); free(ms);
}

static unsigned ms_hsh(const unsigned char *d, size_t p) {
    return ((unsigned)d[p]*773u + (unsigned)d[p+1]*97u + (unsigned)d[p+2]) & (HS-1);
}

#define kNumBitModelTotalBits 11
#define kNumMoveBits 5
#define PROB_INIT_VAL ((1 << kNumBitModelTotalBits) / 2)
#define kTopValue ((uint32_t)1 << 24)
#define kNumStates 12
#define kNumPosBitsMax 4
#define kNumLenToPosStates 4
#define kEndPosModelIndex 14
#define kNumFullDistances (1 << (kEndPosModelIndex >> 1))
#define kNumAlignBits 4
#define kMatchMinLen 2

typedef struct { unsigned char *d; size_t sz, cp; } Bf;

static void putu(FILE *o, size_t v) {
    char b[24];
    int i = 0;
    do { b[i++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (i) fputc((int)(unsigned char)b[--i], o);
}
static void putoct(FILE *o, unsigned v) {
    fputc((int)('0' + ((v >> 6) & 7)), o);
    fputc((int)('0' + ((v >> 3) & 7)), o);
    fputc((int)('0' + (v & 7)), o);
}
static void puterr(const char *a, const char *b, const char *c) {
    fputs(a, stderr);
    if (b) fputs(b, stderr);
    if (c) fputs(c, stderr);
    fputc('\n', stderr);
}

static void bp(Bf *b, unsigned char c) {
    if (b->sz >= b->cp) {
        size_t ncp = b->cp ? b->cp * 2 : 65536;
        if (ncp < b->cp) { fputs("OOM\n", stderr); exit(1); }
        b->d = realloc(b->d, ncp);
        if (!b->d) { fputs("OOM\n", stderr); exit(1); }
        b->cp = ncp;
    }
    b->d[b->sz++] = c;
}

static int mtch(MState *ms, const unsigned char *d, size_t sz, size_t p, int *l) {
    if (p + MINM > sz) return -1;
    int c = 0;
    size_t i = ms->hh[ms_hsh(d, p)];
    size_t lim = p > WIN2 ? p - WIN2 : 0;
    int bl = 0, bo = 0;
    while (i < sz && i >= lim && i < p && c < HC) {
        if (d[i] == d[p] && d[i+1] == d[p+1] && d[i+2] == d[p+2]) {
            int m = MINM;
#if defined(__SSE2__) && defined(__GNUC__)
            while (m + 16 <= MAXM && p + m + 16 <= sz && i + m + 16 <= sz) {
                int eq = _mm_movemask_epi8(_mm_cmpeq_epi8(
                    _mm_loadu_si128((const __m128i*)(d + i + m)),
                    _mm_loadu_si128((const __m128i*)(d + p + m))));
                if (eq != 0xFFFF) { m += __builtin_ctz(~eq & 0xFFFFu); break; }
                m += 16;
            }
#endif
            while (p + m < sz && d[i+m] == d[p+m] && m < MAXM) m++;
            if (m > bl) { bl = m; bo = (int)(p - i); if (m == MAXM) break; }
        }
        i = ms->hn[i & (WIN2-1)];
        c++;
    }
    ms->hn[p & (WIN2-1)] = ms->hh[ms_hsh(d, p)];
    ms->hh[ms_hsh(d, p)] = p;
    if (bl >= MINM) {
        *l = bl;
        return bo;
    }
    return -1;
}

static int xor86(const unsigned char *d, size_t n) {
    if (n < 8) return 0;
    int c = 0;
    for (size_t i = 0; i + 4 < n; i++)
        if ((d[i] == 0xE8 || d[i] == 0xE9) && (d[i+4] == 0x00 || d[i+4] == 0xFF))
            if (++c > 4) return 1;
    return 0;
}

static unsigned char *e8e9(const unsigned char *d, size_t n) {
    if (!xor86(d, n)) return NULL;
    unsigned char *p = malloc(n);
    if (!p) return NULL;
    for (size_t k = 0; k < n; k++) p[k] = d[k];
    for (size_t i = 0; i + 4 < n; i++)
        if ((p[i] == 0xE8 || p[i] == 0xE9) && (p[i+4] == 0x00 || p[i+4] == 0xFF)) {
            unsigned a = (unsigned)p[i+1] | (unsigned)p[i+2]<<8 | (unsigned)p[i+3]<<16;
            a += (unsigned)i;
            p[i+1] = (unsigned char)a;
            p[i+2] = (unsigned char)(a>>8);
            p[i+3] = (unsigned char)(a>>16);
            i += 4;
        }
    return p;
}

typedef struct {
    uint64_t low;
    uint32_t range;
    uint32_t cache_size;
    uint8_t cache;
    Bf *out;
} RangeEnc;

static void rc_init(RangeEnc *rc, Bf *out) {
    rc->low = 0;
    rc->range = 0xFFFFFFFF;
    rc->cache_size = 1;
    rc->cache = 0;
    rc->out = out;
}

static void rc_shift(RangeEnc *rc) {
    if ((uint32_t)rc->low < 0xFF000000u || (unsigned)(rc->low >> 32) != 0) {
        uint8_t temp = rc->cache;
        do {
            bp(rc->out, (uint8_t)(temp + (uint8_t)(rc->low >> 32)));
            temp = 0xFF;
        } while (--rc->cache_size);
        rc->cache = (uint8_t)((uint32_t)rc->low >> 24);
    }
    rc->cache_size++;
    rc->low = (uint32_t)rc->low << 8;
}

static void rc_norm(RangeEnc *rc) {
    while (rc->range < kTopValue) {
        rc_shift(rc);
        rc->range <<= 8;
    }
}

static void rc_encode_bit(RangeEnc *rc, uint16_t *prob, int symbol) {
    uint32_t bound = (rc->range >> kNumBitModelTotalBits) * (*prob);
    if (symbol == 0) {
        rc->range = bound;
        *prob += ((1 << kNumBitModelTotalBits) - *prob) >> kNumMoveBits;
    } else {
        rc->low += bound;
        rc->range -= bound;
        *prob -= *prob >> kNumMoveBits;
    }
    rc_norm(rc);
}

static void rc_encode_direct(RangeEnc *rc, uint32_t value, int num) {
    for (int i = num - 1; i >= 0; i--) {
        rc->range >>= 1;
        if ((value >> i) & 1)
            rc->low += rc->range;
        if (rc->range < kTopValue) {
            rc->range <<= 8;
            rc_shift(rc);
        }
    }
}

static void rc_flush(RangeEnc *rc) {
    for (int i = 0; i < 5; i++)
        rc_shift(rc);
}

static void rc_encode_bit_tree(RangeEnc *rc, uint16_t *probs, int num_bits, int symbol) {
    int m = 1;
    for (int i = num_bits - 1; i >= 0; i--) {
        int bit = (symbol >> i) & 1;
        rc_encode_bit(rc, &probs[m], bit);
        m = (m << 1) | bit;
    }
}

static void rc_encode_bit_tree_rev(RangeEnc *rc, uint16_t *probs, int num_bits, int symbol) {
    int m = 1;
    for (int i = 0; i < num_bits; i++) {
        int bit = (symbol >> i) & 1;
        rc_encode_bit(rc, &probs[m], bit);
        m = (m << 1) | bit;
    }
}

static unsigned update_state_literal(unsigned state) {
    if (state < 4) return 0;
    else if (state < 10) return state - 3;
    else return state - 6;
}
static unsigned update_state_match(unsigned state) { return state < 7 ? 7 : 10; }
static unsigned update_state_rep(unsigned state) { return state < 7 ? 8 : 11; }
static unsigned update_state_shortrep(unsigned state) { return state < 7 ? 9 : 11; }

static int lzma_encode(const unsigned char *src, size_t n, Bf *out,
                       int lc, int lp, int pb) {
    if (n == 0) return 0;

    size_t prob_count = 1847 + 768 * (1 << (lp + lc));
    uint16_t *probs = calloc(prob_count, sizeof(uint16_t));
    if (!probs) { fputs("OOM\n", stderr); return -1; }
    for (size_t i = 0; i < prob_count; i++) probs[i] = PROB_INIT_VAL;

    uint16_t *is_match = probs;
    uint16_t *is_rep = is_match + (kNumStates << kNumPosBitsMax);
    uint16_t *is_rep_g0 = is_rep + kNumStates;
    uint16_t *is_rep_g1 = is_rep_g0 + kNumStates;
    uint16_t *is_rep_g2 = is_rep_g1 + kNumStates;
    uint16_t *is_rep0_long = is_rep_g2 + kNumStates;
    uint16_t *pos_slot_decoder = is_rep0_long + (kNumStates << kNumPosBitsMax);
    uint16_t *pos_decoders = pos_slot_decoder + (kNumLenToPosStates << 6);
    uint16_t *align_decoder = pos_decoders + (1 + kNumFullDistances - kEndPosModelIndex);
    uint16_t *len_choice = align_decoder + (1 << kNumAlignBits);
    uint16_t *len_choice2 = len_choice + 1;
    uint16_t *len_low_coder = len_choice2 + 1;
    uint16_t *len_mid_coder = len_low_coder + (1 << kNumPosBitsMax) * (1 << 3);
    uint16_t *len_high_coder = len_mid_coder + (1 << kNumPosBitsMax) * (1 << 3);
    uint16_t *rep_len_choice = len_high_coder + (1 << 8);
    uint16_t *rep_len_choice2 = rep_len_choice + 1;
    uint16_t *rep_len_low_coder = rep_len_choice2 + 1;
    uint16_t *rep_len_mid_coder = rep_len_low_coder + (1 << kNumPosBitsMax) * (1 << 3);
    uint16_t *rep_len_high_coder = rep_len_mid_coder + (1 << kNumPosBitsMax) * (1 << 3);
    uint16_t *lit_probs = rep_len_high_coder + (1 << 8);

    MState *ms = ms_new();
    if (!ms) { free(probs); return -1; }

    RangeEnc rc;
    rc_init(&rc, out);

    unsigned state = 0;
    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
    size_t pos = 0;

    while (pos < n) {
        unsigned pos_state = pos & ((1 << pb) - 1);
        unsigned state2 = (state << kNumPosBitsMax) + pos_state;

        int ml, mo = mtch(ms, src, n, pos, &ml);
        int is_match_bit = mo > 0 ? 1 : 0;
        rc_encode_bit(&rc, &is_match[state2], is_match_bit);

        if (is_match_bit == 0) {
            unsigned prev_byte = pos > 0 ? src[pos - 1] : 0;
            unsigned lit_state = ((pos & ((1 << lp) - 1)) << lc) + (prev_byte >> (8 - lc));
            uint16_t *lp_probs = lit_probs + 0x300 * lit_state;

            int symbol = 1;
            int bitpos;
            if (state >= 7) {
                unsigned match_byte = src[pos - rep0 - 1];
                for (bitpos = 7; bitpos >= 0; bitpos--) {
                    unsigned match_bit = (match_byte >> bitpos) & 1;
                    int bit = (src[pos] >> bitpos) & 1;
                    rc_encode_bit(&rc, &lp_probs[((1 + match_bit) << 8) + symbol], bit);
                    symbol = (symbol << 1) | bit;
                    if ((int)match_bit != bit) {
                        bitpos--;
                        break;
                    }
                }
                for (; bitpos >= 0; bitpos--) {
                    int bit = (src[pos] >> bitpos) & 1;
                    rc_encode_bit(&rc, &lp_probs[symbol], bit);
                    symbol = (symbol << 1) | bit;
                }
            } else {
                for (bitpos = 7; bitpos >= 0; bitpos--) {
                    int bit = (src[pos] >> bitpos) & 1;
                    rc_encode_bit(&rc, &lp_probs[symbol], bit);
                    symbol = (symbol << 1) | bit;
                }
            }
            pos++;
            state = update_state_literal(state);
        } else {
            int len;
            uint32_t dist = (uint32_t)mo - 1;
            int rp = -1;
            if (dist == rep0) rp = 0;
            else if (dist == rep1) rp = 1;
            else if (dist == rep2) rp = 2;
            else if (dist == rep3) rp = 3;

            rc_encode_bit(&rc, &is_rep[state], rp >= 0 ? 1 : 0);

            if (rp >= 0) {
                rc_encode_bit(&rc, &is_rep_g0[state], rp > 0 ? 1 : 0);
                if (rp > 0) {
                    rc_encode_bit(&rc, &is_rep_g1[state], rp > 1 ? 1 : 0);
                    if (rp > 1) {
                        rc_encode_bit(&rc, &is_rep_g2[state], rp > 2 ? 1 : 0);
                    }
                }

                if (rp == 0) {
                    rc_encode_bit(&rc, &is_rep0_long[state2], ml > 1 ? 1 : 0);
                    if (ml == 1) {
                        state = update_state_shortrep(state);
                        pos++;
                        continue;
                    }
                }

                len = ml - kMatchMinLen;
                rc_encode_bit(&rc, &rep_len_choice[0], len >= 8 ? 1 : 0);
                if (len < 8) {
                    rc_encode_bit_tree(&rc, rep_len_low_coder + (pos_state << 3), 3, len);
                } else {
                    len -= 8;
                    rc_encode_bit(&rc, &rep_len_choice2[0], len >= 8 ? 1 : 0);
                    if (len < 8) {
                        rc_encode_bit_tree(&rc, rep_len_mid_coder + (pos_state << 3), 3, len);
                    } else {
                        len -= 8;
                        rc_encode_bit_tree(&rc, rep_len_high_coder, 8, len);
                    }
                }

                if (rp == 1) { uint32_t t = rep0; rep0 = rep1; rep1 = t; }
                else if (rp == 2) { uint32_t t = rep0; rep0 = rep2; rep2 = rep1; rep1 = t; }
                else if (rp == 3) { uint32_t t = rep0; rep0 = rep3; rep3 = rep2; rep2 = rep1; rep1 = t; }

                state = update_state_rep(state);
                pos += ml;
            } else {
                len = ml - kMatchMinLen;
                rc_encode_bit(&rc, &len_choice[0], len >= 8 ? 1 : 0);
                if (len < 8) {
                    rc_encode_bit_tree(&rc, len_low_coder + (pos_state << 3), 3, len);
                } else {
                    len -= 8;
                    rc_encode_bit(&rc, &len_choice2[0], len >= 8 ? 1 : 0);
                    if (len < 8) {
                        rc_encode_bit_tree(&rc, len_mid_coder + (pos_state << 3), 3, len);
                    } else {
                        len -= 8;
                        rc_encode_bit_tree(&rc, len_high_coder, 8, len);
                    }
                }

                rep3 = rep2;
                rep2 = rep1;
                rep1 = rep0;
                rep0 = dist;

                state = update_state_match(state);

                unsigned len_state = (unsigned)(ml - kMatchMinLen);
                if (len_state > kNumLenToPosStates - 1)
                    len_state = kNumLenToPosStates - 1;

                unsigned pos_slot;
                if (dist < 4) pos_slot = dist;
                else {
                    unsigned bits = 0;
                    uint32_t t = dist;
                    while (t > 1) { t >>= 1; bits++; }
                    pos_slot = (bits << 1) + ((dist >> (bits - 1)) & 1);
                }

                rc_encode_bit_tree(&rc, pos_slot_decoder + (len_state << 6), 6, pos_slot);

                if (pos_slot >= 4) {
                    unsigned num_direct_bits = (pos_slot >> 1) - 1;
                    uint32_t dist_out = ((2 | (pos_slot & 1)) << num_direct_bits);
                    uint32_t dist_low = dist - dist_out;
                    if (pos_slot < kEndPosModelIndex) {
                        rc_encode_bit_tree_rev(&rc, pos_decoders + dist_out - pos_slot - 1, num_direct_bits, dist_low);
                    } else {
                        rc_encode_direct(&rc, dist_low >> kNumAlignBits, num_direct_bits - kNumAlignBits);
                        rc_encode_bit_tree_rev(&rc, align_decoder, kNumAlignBits, dist_low & ((1 << kNumAlignBits) - 1));
                    }
                }

                pos += ml;
            }
        }
    }

    rc_flush(&rc);

    ms_free(ms);
    free(probs);
    return 0;
}

static void encode_lzma2_props(unsigned char *props, uint32_t dict_size) {
    unsigned p;
    if (dict_size == 0xFFFFFFFF)
        p = 40;
    else {
        unsigned bits = 0;
        uint32_t t = dict_size;
        while (t > 1) { t >>= 1; bits++; }
        p = (unsigned)((bits - 11) * 2 + ((dict_size >> (bits - 1)) & 1));
    }
    props[0] = (unsigned char)p;
    props[1] = (unsigned char)((2 * 5 + 3) * 9 + 3);
}

typedef struct {
    const unsigned char *src;
    size_t n;
    int lc, lp, pb;
    int stored;
    Bf result;
    int ok;
} LZMAWork;

static void *lzma_thread(void *arg) {
    LZMAWork *w = (LZMAWork *)arg;
    w->result = (Bf){0};
    w->stored = 0;
    if (w->n < 32) {
        w->stored = 1;
        w->ok = 1;
        return NULL;
    }
    Bf raw = {0};
    if (lzma_encode(w->src, w->n, &raw, w->lc, w->lp, w->pb) != 0) {
        free(raw.d);
        w->ok = 0;
        return NULL;
    }
    if (raw.sz >= w->n || raw.sz < 5) {
        free(raw.d);
        w->stored = 1;
        w->ok = 1;
        return NULL;
    }
    w->result = raw;
    w->ok = 1;
    return NULL;
}

static int lzma2_encode(const unsigned char *src, size_t n, Bf *out, uint32_t dict_size) {
    if (n == 0) { bp(out, 0); return 0; }

    unsigned char props_buf[2];
    encode_lzma2_props(props_buf, dict_size);
    int lc = 3, lp = 0, pb = 2;
    int lzma_props = (unsigned char)((pb * 5 + lp) * 9 + lc);
    size_t chunk_max = (1 << 16);

    int nchunks = (int)((n + chunk_max - 1) / chunk_max);
    if (nchunks < 1) nchunks = 1;
    int nthreads = hw_threads();
    if (nthreads < 1) nthreads = 1;

    LZMAWork *works = calloc((size_t)nchunks, sizeof(LZMAWork));
    pthread_t *threads = calloc((size_t)nchunks, sizeof(pthread_t));
    unsigned char *started = calloc((size_t)nchunks, 1);
    if (!works || !threads || !started) {
        free(works);
        free(threads);
        free(started);
        return -1;
    }
    size_t off = 0;

    for (int i = 0; i < nchunks; i++) {
        works[i].src = src + off;
        works[i].n = n - off;
        if (works[i].n > chunk_max) works[i].n = chunk_max;
        works[i].lc = lc; works[i].lp = lp; works[i].pb = pb;
        works[i].ok = 0;
        off += works[i].n;
    }

    for (int i = 0; i < nchunks; i++) {
        if (i < nthreads && nchunks > 1) {
            if (pthread_create(&threads[i], NULL, lzma_thread, &works[i]) == 0)
                started[i] = 1;
            else
                lzma_thread(&works[i]);
        } else {
            lzma_thread(&works[i]);
        }
    }

    for (int i = 0; i < nchunks; i++)
        if (started[i]) pthread_join(threads[i], NULL);
    free(started);

    int first = 1;
    for (int i = 0; i < nchunks; i++) {
        size_t uc = works[i].n;
        if (!works[i].ok) {
            for (int j = i; j < nchunks; j++) free(works[j].result.d);
            free(works); free(threads);
            return -1;
        }
        if (works[i].stored) {
            if (first) bp(out, 1); else bp(out, 2);
            bp(out, (unsigned char)((uc - 1) >> 8));
            bp(out, (unsigned char)(uc - 1));
            for (size_t j = 0; j < uc; j++) bp(out, works[i].src[j]);
        } else {
            size_t csz = works[i].result.sz;
            unsigned cc = (unsigned)(csz);
            /* Each chunk is encoded independently, so reset dictionary,
             * state, and properties at every chunk (0xE0). */
            bp(out, (unsigned char)(0xE0 | (((uc - 1) >> 16) & 0x1F)));
            bp(out, (unsigned char)((uc - 1) >> 8));
            bp(out, (unsigned char)(uc - 1));
            bp(out, (unsigned char)((cc - 1) >> 8));
            bp(out, (unsigned char)(cc - 1));
            bp(out, (unsigned char)lzma_props);
            for (size_t j = 0; j < csz; j++) bp(out, works[i].result.d[j]);
            free(works[i].result.d);
        }
        first = 0;
    }

    bp(out, 0);
    free(works); free(threads);
    return 0;
}

static void cmp(const unsigned char *in, size_t n, Bf *out) {
    if (!n) return;
    unsigned char *tx = e8e9(in, n);
    const unsigned char *src = tx ? tx : in;
    int e8 = tx ? 1 : 0;

    uint32_t dict_size = n < (1 << 18) ? (uint32_t)(n + n/2) : (1 << 23);
    if (dict_size < (1 << 12)) dict_size = 1 << 12;
    if (dict_size > (1 << 23)) dict_size = 1 << 23;

    Bf lzma2_data = {0};
    if (lzma2_encode(src, n, &lzma2_data, dict_size) != 0) {
        fputs("OOM\n", stderr);
        exit(1);
    }
    bp(out, (unsigned char)(e8 ? 7 : 6));
    for (size_t i = 0; i < lzma2_data.sz; i++) bp(out, lzma2_data.d[i]);
    free(lzma2_data.d);
    if (tx) free(tx);
}

static void esc(FILE *o, const char *s, size_t n) {
    fputc('"', o);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 32 && c < 127 && c != '"' && c != '\\' && c != '?') fputc((char)c, o);
        else if (c == '"') fputs("\\\"", o);
        else if (c == '\\') fputs("\\\\", o);
        else if (c == '?') fputs("\\?", o); /* keep C90 trigraphs out of names */
        else { fputc('\\', o); putoct(o, c); }
    }
    fputc('"', o);
}

static size_t b92_len(size_t n) {
    return 2 * ((n / 13) * 8 + ((n % 13) * 8 + 12) / 13);
}

static void b92_pair(FILE *o, unsigned w, int *col) {
    unsigned c[2];
    int k;
    c[0] = w / 92;
    c[1] = w % 92;
    for (k = 0; k < 2; k++) {
        unsigned ch = c[k] + 32;
        if (ch >= 34) ch++;
        if (ch >= 63) ch++;
        if (ch >= 92) ch++;
        if (*col == 4000) {
            fputs("\"\n\"", o);
            *col = 0;
        }
        fputc((int)ch, o);
        (*col)++;
    }
}

static void b92e(FILE *o, const unsigned char *d, size_t n) {
    size_t i;
    unsigned long acc = 0;
    int nb = 0;
    int col = 0;
    fputc('"', o);
    for (i = 0; i < n; i++) {
        acc |= (unsigned long)d[i] << nb;
        nb += 8;
        while (nb >= 13) {
            b92_pair(o, (unsigned)(acc & 8191ul), &col);
            acc >>= 13;
            nb -= 13;
        }
    }
    if (nb > 0) b92_pair(o, (unsigned)(acc & 8191ul), &col);
    fputc('"', o);
}

static int gen(const char *path, const char **fn, size_t *fl,
               const unsigned char *cd, size_t *cs, size_t *os, int nf) {
    extern const char argo_tpl[];
    extern const char argo_tpl_single[];
    FILE *o = fopen(path, "w");
    if (!o) { puterr(path, ": open failed", NULL); return 1; }
    const char *t = nf == 1 ? argo_tpl_single : argo_tpl;
    const char *p;

#define MARK(mk) \
    do { p = strstr(t, mk); \
         if (!p) goto werr; \
         if (fwrite(t, 1, (size_t)(p - t), o) != (size_t)(p - t)) { goto werr; } \
         t = p + 5; } while (0)
    MARK("%%D%%");
    b92e(o, cd, cs[0]);
    MARK("%%N%%"); for (int i = 0; i < nf; i++) { esc(o, fn[i], fl[i]); fputc(',', o); fputc('\n', o); }
    MARK("%%S%%"); for (int i = 0; i < nf; i++) { putu(o, os[i]); fputc(',', o); if (i % 16 == 15) fputc('\n', o); }
    MARK("%%C%%"); putu(o, cs[0]);
    MARK("%%F%%"); putu(o, (size_t)nf);
#undef MARK
    if (fwrite(t, 1, strlen(t), o) != strlen(t)) goto werr;
    if (fclose(o) != 0) { o = NULL; goto werr; }
    o = NULL;
    return 0;
werr:
    if (o) fclose(o);
    puterr(path, ": write error", NULL);
    return 1;
}
int main(int argc, char **argv) {
    const char *out = "Argo.c", *in[MXF];
    int ni = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o")) { if (++i >= argc) return 1; out = argv[i]; }
        else if (!strcmp(argv[i], "--version")) { puts("Argo 2.0.0"); return 0; }
        else if (argv[i][0] == '-') return 1;
        else if (ni < MXF) in[ni++] = argv[i];
        else { fputs("ccompress: too many input files (max 64)\n", stderr); return 1; }
    }
    if (!ni) { fputs("usage: ccompress [-o out.c] files...\n", stderr); return 1; }

    unsigned char *db[MXF] = {0};
    size_t osz[MXF], csz[MXF];
    size_t total = 0;
    int ret = 1;

    unsigned char *all = NULL;

    for (int i = 0; i < ni; i++) {
        FILE *f = fopen(in[i], "rb");
        if (!f) { puterr(in[i], ": open failed", NULL); ret = 1; goto cleanup; }
        if (fseeko(f, 0, SEEK_END) != 0) { fclose(f); puterr(in[i], ": seek failed", NULL); ret = 1; goto cleanup; }
        long long n = ftello(f);
        if (n < 0) { fclose(f); puterr(in[i], ": tell failed", NULL); ret = 1; goto cleanup; }
        rewind(f);
        db[i] = malloc((size_t)n + 1);
        if (!db[i]) { fclose(f); puterr(in[i], ": malloc failed", NULL); ret = 1; goto cleanup; }
        if (fread(db[i], 1, (size_t)n, f) != (size_t)n) { fclose(f); puterr(in[i], ": read failed", NULL); ret = 1; goto cleanup; }
        fclose(f);
        osz[i] = (size_t)n;
        total += osz[i];
    }

    all = malloc(total ? total : 1);
    if (!all) { ret = 1; goto cleanup; }
    size_t off = 0;
    for (int i = 0; i < ni; i++) {
        for (size_t k = 0; k < osz[i]; k++) all[off + k] = db[i][k];
        off += osz[i];
    }

    Bf cb = {0};
    if (total) cmp(all, total, &cb);
    csz[0] = cb.sz;
    for (int i = 1; i < ni; i++) csz[i] = 0;

    if (ni == 1) {
        fputs(in[0], stdout); fputs(": ", stdout);
        putu(stdout, osz[0]); fputs(" -> ", stdout);
        putu(stdout, csz[0]); fputs(" -> ", stdout);
        putu(stdout, b92_len(csz[0])); fputs(" b92\n", stdout);
    } else {
        fputs("  (combined: ", stdout);
        putu(stdout, total); fputs(" -> ", stdout);
        putu(stdout, csz[0]); fputs(" -> ", stdout);
        putu(stdout, b92_len(csz[0])); fputs(" b92)\n", stdout);
    }
    const char *bn[MXF];
    size_t fl[MXF];
    for (int i = 0; i < ni; i++) {
        bn[i] = in[i];
        fl[i] = strlen(in[i]);
    }
    if (gen(out, bn, fl, cb.d, csz, osz, ni) != 0) { ret = 1; goto cleanup; }
    fputs(out, stdout); fputc('\n', stdout);
    ret = 0;
cleanup:
    if (all) free(all);
    for (int i = 0; i < ni; i++) free(db[i]);
    free(cb.d);
    return ret;
}
