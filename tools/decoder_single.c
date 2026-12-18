/* SPDX-License-Identifier: MIT */
/* Argo - Self-Extracting C Archives */
/* Copyright (c) 2026 Lucy Ada Randall */
/* See LICENSE file for full MIT license text. */
/*
 * Single-file decoder.  Embedded (minified) into archives with one file.
 * Strict C90 and no pthread dependency.
 *
 * cc -std=c90 -Os Argo.c -o extract
 * ./extract
 */
#if !defined(_MSC_VER) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "banned.h"
#include "decoder_core.h"
int main(void) {
    size_t ts;
    unsigned char *b;
    unsigned char *c;
    char *fp;
    FILE *f;
    if (F != 1) return 1;
    if (sizeof D - 1 != 2 * ((C / 13) * 8 + ((C % 13) * 8 + 12) / 13))
        return 1;
    ts = S[0];
    b = calloc(1, ts ? ts : 1);
    if (!b) return 1;
    if (C) {
        c = calloc(1, C);
        if (!c) {
            free(b);
            return 1;
        }
        b92(D, c, C);
        lz(c, C, b, ts);
        free(c);
        if (!g_ok) {
            free(b);
            return 1;
        }
    }
    fp = fixpath(N[0]);
    if (!fp) {
        free(b);
        return 1;
    }
    if (mkpath(fp)) {
        free(fp);
        free(b);
        return 1;
    }
    f = fopen(fp, "wb");
    free(fp);
    if (!f) {
        free(b);
        return 1;
    }
    if (ts && fwrite(b, 1, ts, f) != ts) {
        fclose(f);
        free(b);
        return 1;
    }
    if (fclose(f) != 0) {
        free(b);
        return 1;
    }
    puts(N[0]);
    free(b);
    return 0;
}
