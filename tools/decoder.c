/* SPDX-License-Identifier: MIT */
/* Argo - Self-Extracting C Archives */
/* Copyright (c) 2026 Lucy Ada Randall */
/* See LICENSE file for full MIT license text. */
/*
 * Multi-file decoder.  Embedded (minified) into archives with more than one
 * file.  Strict C90.
 *
 * cc -std=c90 -Os -lpthread Argo.c -o extract
 * ./extract
 */
#if !defined(_MSC_VER) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if defined(_MSC_VER)
#include <windows.h>
typedef HANDLE pthread_t;
static int pthread_create(pthread_t *t, void *a, void *(*f)(void *), void *d) {
    (void)a;
    *t = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)f, d, 0, NULL);
    return *t ? 0 : -1;
}
static int pthread_join(pthread_t t, void **r) {
    (void)r;
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    return 0;
}
#else
#include <pthread.h>
#include <unistd.h>
#endif
#include "banned.h"
#include "decoder_core.h"
typedef struct {
    unsigned char *d;
    size_t a;
    size_t z;
    int err;
} EJ;
static void *xt(void *p) {
    EJ *j = (EJ *)p;
    size_t i;
    size_t o = 0;
    for (i = 0; i < j->a; i++) o += S[i];
    for (i = j->a; i < j->z; i++) {
        char *fp = fixpath(N[i]);
        FILE *f;
        if (!fp) {
            j->err = 1;
            o += S[i];
            continue;
        }
        if (mkpath(fp)) j->err = 1;
        f = fopen(fp, "wb");
        free(fp);
        if (!f) {
            j->err = 1;
            o += S[i];
            continue;
        }
        if (S[i] && fwrite(j->d + o, 1, S[i], f) != S[i]) {
            j->err = 1;
            fclose(f);
            o += S[i];
            continue;
        }
        if (fclose(f) != 0) {
            j->err = 1;
            o += S[i];
            continue;
        }
        puts(N[i]);
        o += S[i];
    }
    return NULL;
}
int main(void) {
    size_t i, ts = 0;
    unsigned char *b;
    unsigned char *c;
    long nh = 1;
    size_t nt;
    pthread_t *tt;
    EJ *mj;
    int *started;
    size_t cpf;
    int ret = 0;
    /* Reject hand-edited tables before indexing them. */
    if (F > sizeof S / sizeof S[0] || F > sizeof N / sizeof N[0]) return 1;
    if (sizeof D - 1 != 2 * ((C / 13) * 8 + ((C % 13) * 8 + 12) / 13))
        return 1;
    for (i = 0; i < F; i++) {
        if (S[i] > (size_t)-1 - ts) return 1;
        ts += S[i];
    }
    b = calloc(1, ts ? ts : 1);
    if (!b) return 1;
    c = calloc(1, C ? C : 1);
    if (!c) {
        free(b);
        return 1;
    }
    if (C) {
        b92(D, c, C);
        lz(c, C, b, ts);
        if (!g_ok) {
            free(c);
            free(b);
            return 1;
        }
    }
    free(c);
    if (F == 0) {
        free(b);
        return 0;
    }
#ifdef _SC_NPROCESSORS_ONLN
    nh = sysconf(_SC_NPROCESSORS_ONLN);
#endif
#ifdef _MSC_VER
    {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        nh = (long)si.dwNumberOfProcessors;
    }
#endif
    nt = nh > 0 ? (size_t)nh : 1;
    if (nt > F) nt = F;
    if (nt == 0) nt = 1;
    tt = malloc(nt * sizeof(pthread_t));
    mj = malloc(nt * sizeof(EJ));
    started = calloc(nt, sizeof(int));
    if (!tt || !mj || !started) {
        free(tt);
        free(mj);
        free(started);
        free(b);
        return 1;
    }
    cpf = F / nt;
    for (i = 0; i < nt; i++) {
        mj[i].d = b;
        mj[i].a = i * cpf;
        mj[i].z = i == nt - 1 ? F : (i + 1) * cpf;
        mj[i].err = 0;
        if (pthread_create(&tt[i], NULL, xt, &mj[i]) == 0) started[i] = 1;
        else xt(&mj[i]);
    }
    for (i = 0; i < nt; i++)
        if (started[i]) pthread_join(tt[i], NULL);
    for (i = 0; i < nt; i++)
        if (mj[i].err) ret = 1;
    free(started);
    free(tt);
    free(mj);
    free(b);
    return ret;
}
