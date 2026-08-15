#!/bin/sh
# SPDX-License-Identifier: MIT
# Argo - Self-Extracting C Archives
# Copyright (c) 2026 Lucy Ada Randall
# See LICENSE file for full MIT license text.
set -e
CC="${CC:-cc}"
PASS=0 FAIL=0

# --- Selftest: build ccompress exactly as the Makefile does ---
printf "[selftest] "
std=c23; $CC -std=$std -E -x c /dev/null -o /dev/null 2>/dev/null || std=c2x
$CC -Wall -Wextra -pedantic -std=$std -O2 -Wno-overlength-strings \
   -D_POSIX_C_SOURCE=200809L \
   -o /tmp/cc_selftest compress.c template.c -lpthread 2>/dev/null
if /tmp/cc_selftest test/input/compress.c -o /tmp/cc_selftest_out.c >/dev/null 2>&1 && \
   /tmp/cc_selftest --version >/dev/null 2>&1; then
    echo "OK"; PASS=$((PASS+1))
else
    echo "FAIL"; FAIL=$((FAIL+1))
fi

# --- Round-trip tests ---
mkdir -p test/work
for f in test/input/*; do
    name=$(basename "$f")
    printf "  %-25s " "$name"
    orig=$(wc -c < "$f")

    ./ccompress "$f" -o "test/work/$name.c" 2>/dev/null

    awk '{if($0=="#define M 3")print "#include \"banned.h\"";print}' \
        "test/work/$name.c" > "test/work/${name}_audit.c"
    if ! $CC -I. -fsyntax-only "test/work/${name}_audit.c" 2>/dev/null; then
        echo "FAIL (banned.h audit)"; FAIL=$((FAIL+1)); continue
    fi

    if ! $CC -o "test/work/${name}_extract" "test/work/$name.c" -lpthread 2>/dev/null; then
        echo "FAIL (compile)"; FAIL=$((FAIL+1)); continue
    fi

    (cd test/work && ./"${name}_extract" > /dev/null 2>&1)

    if [ -f "test/work/$name" ] && diff -q "$f" "test/work/$name" >/dev/null 2>&1; then
        extracted=$(wc -c < "test/work/$name")
        printf "OK  %d -> %d\n" "$orig" "$extracted"
        PASS=$((PASS+1))
    else
        echo "FAIL (extract/diff)"; FAIL=$((FAIL+1))
    fi
done

rm -rf test/work
echo "---"

# --- Argo.c self-extracting archive test ---
printf "[Argo.c self-extract] "
rm -rf test/work_argo
mkdir -p test/work_argo
./ccompress compress.c Makefile README.md -o test/work_argo/Argo.c
$CC -o test/work_argo/extract test/work_argo/Argo.c -lpthread
(cd test/work_argo && ./extract > /dev/null 2>&1)
if diff -q compress.c test/work_argo/compress.c && \
   diff -q Makefile test/work_argo/Makefile && \
   diff -q README.md test/work_argo/README.md; then
    echo "OK"
    PASS=$((PASS+1))
else
    echo "FAIL"
    FAIL=$((FAIL+1))
fi
rm -rf test/work_argo

echo "---"
echo "Passed: $PASS  Failed: $FAIL"
test $FAIL -eq 0
