/* SPDX-License-Identifier: MIT */
/* Argo - Self-Extracting C Archives */
/* Copyright (c) 2026 Lucy Ada Randall */
/* See LICENSE file for full MIT license text. */
/*
 * Shared decoder core.  Included by decoder.c (multi-file) and
 * decoder_single.c (single-file).  Strict C90.
 */
#include <stdio.h>
#include <stdlib.h>
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <sys/types.h>
#define MKDIR(p) mkdir(p, 0777)
#endif
/* The embedded copy is minified, so -Wmisleading-indentation can fire on
 * statements that follow an unbraced if/for on a shared line.  The source
 * itself stays normally formatted; keep generated archives warning-clean. */
#if (defined(__GNUC__) && __GNUC__ >= 6) || defined(__clang__)
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
static const char D[] = %%D%%;
static const char *N[] = {%%N%%};
static const size_t S[] = {%%S%%};
static const size_t C = %%C%%;
static size_t F = %%F%%;
static int g_ok;
static void x86(unsigned char *d, size_t n) {
    size_t i;
    for (i = 0; i + 4 < n; i++) {
        if ((d[i] == 0xE8 || d[i] == 0xE9) &&
            (d[i + 4] == 0 || d[i + 4] == 0xFF)) {
            unsigned a = (unsigned)d[i + 1] | (unsigned)d[i + 2] << 8 |
                         (unsigned)d[i + 3] << 16;
            a -= (unsigned)i;
            d[i + 1] = (unsigned char)a;
            d[i + 2] = (unsigned char)(a >> 8);
            d[i + 3] = (unsigned char)(a >> 16);
            i += 4;
        }
    }
}
static void b92(const char *s, unsigned char *e, size_t c) {
    size_t p = 0, q = 0, acc = 0, nb = 0;
    while (q < c) {
        unsigned a = (unsigned char)s[p++] - 32;
        unsigned b;
        unsigned w;
        if (a > 2) a--;
        if (a > 30) a--;
        if (a > 58) a--;
        b = (unsigned char)s[p++] - 32;
        if (b > 2) b--;
        if (b > 30) b--;
        if (b > 58) b--;
        w = a * 92 + b;
        acc |= (size_t)w << nb;
        nb += 13;
        while (nb >= 8 && q < c) {
            e[q++] = (unsigned char)acc;
            acc >>= 8;
            nb -= 8;
        }
    }
}
#define kTop ((unsigned)1 << 24)
typedef struct {
    unsigned r, c;
    const unsigned char *b;
    size_t *p;
    size_t n;
} RC;
static int rc_init(RC *rc, const unsigned char *b, size_t n, size_t *p) {
    unsigned char z;
    int i;
    rc->r = 0xFFFFFFFFu;
    rc->c = 0;
    rc->b = b;
    rc->p = p;
    rc->n = n;
    if (*p + 5 > n) return 0;
    z = rc->b[(*p)++];
    for (i = 0; i < 4; i++) rc->c = (rc->c << 8) | rc->b[(*p)++];
    return z == 0;
}
static void rc_n(RC *rc) {
    while (rc->r < kTop) {
        rc->r <<= 8;
        rc->c = (rc->c << 8) |
                (*rc->p < rc->n ? rc->b[(*rc->p)++] : 0);
    }
}
static int rc_b(RC *rc, unsigned short *pr) {
    unsigned v = *pr;
    unsigned b = (rc->r >> 11) * v;
    int s;
    if (rc->c < b) {
        v += ((1 << 11) - v) >> 5;
        rc->r = b;
        s = 0;
    } else {
        v -= v >> 5;
        rc->c -= b;
        rc->r -= b;
        s = 1;
    }
    *pr = (unsigned short)v;
    rc_n(rc);
    return s;
}
static unsigned rc_d(RC *rc, unsigned n) {
    unsigned r = 0;
    unsigned i;
    for (i = 0; i < n; i++) {
        unsigned t;
        rc->r >>= 1;
        t = (rc->c - rc->r) >> 31;
        rc->c -= rc->r & (t - 1);
        r = (r << 1) | (1 - t);
        rc_n(rc);
    }
    return r;
}
static int rc_bt(RC *rc, unsigned short *p, int n) {
    int m = 1;
    int i;
    for (i = 0; i < n; i++) m = (m << 1) + rc_b(rc, p + m);
    return m - (1 << n);
}
static int rc_br(RC *rc, unsigned short *p, int n) {
    int m = 1, s = 0;
    int i;
    for (i = 0; i < n; i++) {
        int b = rc_b(rc, p + m);
        m = (m << 1) + b;
        s |= b << i;
    }
    return s;
}
static unsigned short PIV = 2048 / 2;
static size_t lzma2_d(const unsigned char *in, size_t n,
                      unsigned char *out, size_t out_sz) {
    size_t p = 0, op = 0;
    unsigned props = 93;
    while (p < n) {
        unsigned ctl = in[p++];
        unsigned uc_hi, uc, cc, lc, lp, pb;
        RC rc;
        size_t pc, i, chunk_end;
        unsigned short *pr, *im, *ir, *ir0, *ir1, *ir2, *irl;
        unsigned short *ps, *pd, *pa, *lc0, *lc1, *ll, *lm, *lh;
        unsigned short *rc0, *rc1, *rl, *rm, *rh, *lp0;
        unsigned sr, r0, r1, r2, r3;
        size_t ep;
        int j;
        if (ctl == 0) break;
        if (ctl == 1 || ctl == 2) {
            unsigned sz;
            unsigned k;
            if (p + 2 > n) return (size_t)-1;
            sz = ((unsigned)in[p] << 8 | in[p + 1]) + 1;
            p += 2;
            if (p + sz > n || op + sz > out_sz) return (size_t)-1;
            for (k = 0; k < sz; k++) out[op + k] = in[p + k];
            p += sz;
            op += sz;
            continue;
        }
        if (ctl < 0xA0) return (size_t)-1;
        uc_hi = (ctl & 0x1F) << 16;
        if (p + 4 > n) return (size_t)-1;
        uc = uc_hi | (unsigned)in[p] << 8 | in[p + 1];
        uc++;
        p += 2;
        cc = ((unsigned)in[p] << 8 | in[p + 1]) + 1;
        p += 2;
        if (ctl >= 0xC0) {
            if (p >= n) return (size_t)-1;
            props = in[p++];
            if (props >= 225) return (size_t)-1;
        }
        if (p + cc > n) return (size_t)-1;
        chunk_end = p + cc;
        lc = 3;
        lp = 0;
        pb = 2;
        {
            unsigned d = props;
            lc = d % 9;
            d /= 9;
            pb = d / 5;
            lp = d % 5;
        }
        if (!rc_init(&rc, in, chunk_end, &p)) return (size_t)-1;
        pc = 1847 + 768 * (1 << (lp + lc));
        pr = (unsigned short *)calloc(pc, sizeof(unsigned short));
        if (!pr) return (size_t)-1;
        for (i = 0; i < pc; i++) pr[i] = PIV;
        im = pr;
        ir = im + (12 << 4);
        ir0 = ir + 12;
        ir1 = ir0 + 12;
        ir2 = ir1 + 12;
        irl = ir2 + 12;
        ps = irl + (12 << 4);
        pd = ps + (4 << 6);
        pa = pd + (1 + ((1 << (14 >> 1)) - 14));
        lc0 = pa + (1 << 4);
        lc1 = lc0 + 1;
        ll = lc1 + 1;
        lm = ll + (1 << 4) * (1 << 3);
        lh = lm + (1 << 4) * (1 << 3);
        rc0 = lh + (1 << 8);
        rc1 = rc0 + 1;
        rl = rc1 + 1;
        rm = rl + (1 << 4) * (1 << 3);
        rh = rm + (1 << 4) * (1 << 3);
        lp0 = rh + (1 << 8);
        sr = 0;
        r0 = r1 = r2 = r3 = 0;
        ep = 0;
        while (ep < uc && op + ep < out_sz) {
            unsigned ps2 = ep & ((1 << pb) - 1);
            unsigned st2 = (sr << 4) | ps2;
            if (!rc_b(&rc, &im[st2])) {
                unsigned lb = ep > 0 ? out[op + ep - 1] : 0;
                unsigned ls = ((ep & ((1 << lp) - 1)) << lc) |
                              (lb >> (8 - lc));
                unsigned short *lp2 = lp0 + 0x300 * ls;
                if (sr >= 7) {
                    unsigned mb;
                    int sy = 1;
                    if (r0 >= ep) {
                        free(pr);
                        return (size_t)-1;
                    }
                    mb = out[op + ep - r0 - 1];
                    while (sy < 256) {
                        int mbit = (mb >> 7) & 1;
                        int bit;
                        mb <<= 1;
                        bit = rc_b(&rc, &lp2[((1 + mbit) << 8) + sy]);
                        sy = (sy << 1) | bit;
                        if (mbit != bit) break;
                    }
                    while (sy < 256) sy = (sy << 1) | rc_b(&rc, &lp2[sy]);
                    out[op + ep++] = (unsigned char)(sy - 256);
                } else {
                    int sy = 1;
                    while (sy < 256) sy = (sy << 1) | rc_b(&rc, &lp2[sy]);
                    out[op + ep++] = (unsigned char)(sy - 256);
                }
                if (sr < 4) sr = 0;
                else if (sr < 10) sr -= 3;
                else sr -= 6;
            } else {
                if (!rc_b(&rc, &ir[sr])) {
                    int L = rc_b(&rc, &lc0[0]);
                    unsigned ls2, ps2v;
                    if (L == 0) L = rc_bt(&rc, ll + (ps2 << 3), 3);
                    else {
                        L = rc_b(&rc, &lc1[0]);
                        if (L == 0) L = 8 + rc_bt(&rc, lm + (ps2 << 3), 3);
                        else L = 16 + rc_bt(&rc, lh, 8);
                    }
                    r3 = r2;
                    r2 = r1;
                    r1 = r0;
                    ls2 = (unsigned)L;
                    if (ls2 > 3) ls2 = 3;
                    ps2v = (unsigned)rc_bt(&rc, ps + (ls2 << 6), 6);
                    if (ps2v < 4) r0 = ps2v;
                    else {
                        unsigned nd = (ps2v >> 1) - 1;
                        unsigned d0 = (2 | (ps2v & 1)) << nd;
                        if (ps2v < 14)
                            r0 = d0 + (unsigned)rc_br(&rc, pd + d0 - ps2v - 1,
                                                      (int)nd);
                        else
                            r0 = d0 + ((unsigned)rc_d(&rc, nd - 4) << 4) +
                                 (unsigned)rc_br(&rc, pa, 4);
                    }
                    sr = sr < 7 ? 7 : 10;
                    L += 2;
                    if (r0 >= ep || (size_t)L > out_sz - op - ep ||
                        (size_t)L > uc - ep) {
                        free(pr);
                        return (size_t)-1;
                    }
                    for (j = 0; j < L; j++)
                        out[op + ep + j] = out[op + ep + j - r0 - 1];
                    ep += (size_t)L;
                } else {
                    int ri;
                    unsigned d;
                    if (!rc_b(&rc, &ir0[sr])) {
                        ri = 0;
                        if (!rc_b(&rc, &irl[st2])) {
                            if (r0 >= ep) {
                                free(pr);
                                return (size_t)-1;
                            }
                            out[op + ep] = out[op + ep - r0 - 1];
                            ep++;
                            sr = sr < 7 ? 9 : 11;
                            continue;
                        }
                    } else {
                        ri = 1 + rc_b(&rc, &ir1[sr]);
                        if (ri == 2) ri += rc_b(&rc, &ir2[sr]);
                    }
                    {
                        int L = rc_b(&rc, &rc0[0]);
                        if (L == 0) L = rc_bt(&rc, rl + (ps2 << 3), 3);
                        else {
                            L = rc_b(&rc, &rc1[0]);
                            if (L == 0) L = 8 + rc_bt(&rc, rm + (ps2 << 3), 3);
                            else L = 16 + rc_bt(&rc, rh, 8);
                        }
                        if (ri == 0) d = r0;
                        else if (ri == 1) {
                            d = r1;
                            r1 = r0;
                            r0 = d;
                        } else if (ri == 2) {
                            d = r2;
                            r2 = r1;
                            r1 = r0;
                            r0 = d;
                        } else {
                            d = r3;
                            r3 = r2;
                            r2 = r1;
                            r1 = r0;
                            r0 = d;
                        }
                        sr = sr < 7 ? 8 : 11;
                        L += 2;
                        if (d >= ep || (size_t)L > out_sz - op - ep ||
                            (size_t)L > uc - ep) {
                            free(pr);
                            return (size_t)-1;
                        }
                        for (j = 0; j < L; j++)
                            out[op + ep + j] = out[op + ep + j - d - 1];
                        ep += (size_t)L;
                    }
                }
            }
        }
        if (ep != uc) {
            free(pr);
            return (size_t)-1;
        }
        op += ep;
        p = chunk_end;
        free(pr);
    }
    return op;
}
static void lz(const unsigned char *i, size_t n, unsigned char *e, size_t es) {
    int flg;
    size_t r;
    if (n == 0) return;
    flg = i[0];
    if (flg != 6 && flg != 7) return;
    r = lzma2_d(i + 1, n - 1, e, es);
    if (r != es) return;
    g_ok = 1;
    if (flg & 1) x86(e, r);
}
static char *dupstr(const char *s) {
    size_t n = 0;
    char *p;
    size_t k;
    while (s[n]) n++;
    p = malloc(n + 1);
    if (!p) return 0;
    for (k = 0; k <= n; k++) p[k] = s[k];
    return p;
}
static int mkpath(const char *path) {
    char *p = dupstr(path);
    char *s;
    char *last = 0;
    if (!p) return 1;
    for (s = p; *s; s++) {
        if (*s == '/'
#if defined(_WIN32)
            || *s == '\\'
#endif
        ) {
            last = s;
            *s = 0;
            MKDIR(p);
            *s = '/';
        }
    }
    if (last) {
        *last = 0;
        MKDIR(p);
        *last = '/';
    }
    free(p);
    return 0;
}
static char *fixpath(const char *path) {
    char *p = dupstr(path);
    char *q;
    if (!p) return 0;
    q = p;
    while (*q == '/'
#if defined(_WIN32)
           || *q == '\\'
#endif
    ) q++;
    if (q != p) {
        char *d = p;
        while ((*d++ = *q++)) ;
    }
#if defined(_MSC_VER)
    for (q = p; *q; q++) if (*q == '/') *q = '\\';
#endif
    return p;
}
