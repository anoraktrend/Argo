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
   -o /tmp/cc_selftest compress.c template.c template_single.c -lpthread 2>/dev/null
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

    awk '{print; if($0=="#include <stdlib.h>")print "#include \"banned.h\""}' \
        "test/work/$name.c" > "test/work/${name}_audit.c"
    # cosmocc's -fsyntax-only is broken (attempts APE link), fall back to -c
    if ! $CC -I. -fsyntax-only "test/work/${name}_audit.c" 2>/dev/null && \
       ! $CC -I. -c "test/work/${name}_audit.c" -o /tmp/argo_audit.o 2>/dev/null; then
        echo "FAIL (banned.h audit)"; FAIL=$((FAIL+1)); continue
    fi
    rm -f /tmp/argo_audit.o

    if ! $CC -o "test/work/${name}_extract" "test/work/$name.c" 2>/dev/null; then
        echo "FAIL (compile)"; FAIL=$((FAIL+1)); continue
    fi

    (cd test/work && ./"${name}_extract" > /dev/null 2>&1)

    if [ -f "test/work/$f" ] && diff -q "$f" "test/work/$f" >/dev/null 2>&1; then
        extracted=$(wc -c < "test/work/$f")
        printf "OK  %d -> %d\n" "$orig" "$extracted"
        PASS=$((PASS+1))
    else
        echo "FAIL (extract/diff)"; FAIL=$((FAIL+1))
    fi
done

rm -rf test/work
echo "---"

# --- C90 portability: generated archives must build as strict C90 ---
printf "[C90 compile] "
rm -rf test/work_c90
mkdir -p test/work_c90
./ccompress test/input/mixed.txt test/input/repetitive.bin -o test/work_c90/c90.c >/dev/null
if $CC -std=c90 -pedantic -Wall -Wextra -o test/work_c90/extract test/work_c90/c90.c -lpthread 2>/dev/null; then
    (cd test/work_c90 && ./extract > /dev/null 2>&1)
    if diff -q test/input/mixed.txt test/work_c90/test/input/mixed.txt >/dev/null 2>&1 && \
       diff -q test/input/repetitive.bin test/work_c90/test/input/repetitive.bin >/dev/null 2>&1; then
        echo "OK"
        PASS=$((PASS+1))
    else
        echo "FAIL (extract)"
        FAIL=$((FAIL+1))
    fi
else
    echo "FAIL (compile)"
    FAIL=$((FAIL+1))
fi

# An archive whose payload is empty has C=0 and a dummy one-element D array;
# make sure that special case also builds and extracts as C90.
printf "[C90 empty archive] "
./ccompress test/input/empty.bin -o test/work_c90/empty.c >/dev/null
if $CC -std=c90 -pedantic -Wall -Wextra -o test/work_c90/empty_extract test/work_c90/empty.c 2>/dev/null; then
    (cd test/work_c90 && ./empty_extract > /dev/null 2>&1)
    if [ -f test/work_c90/test/input/empty.bin ] && [ ! -s test/work_c90/test/input/empty.bin ]; then
        echo "OK"
        PASS=$((PASS+1))
    else
        echo "FAIL (extract)"
        FAIL=$((FAIL+1))
    fi
else
    echo "FAIL (compile)"
    FAIL=$((FAIL+1))
fi
rm -rf test/work_c90

# --- Corruption checks: bad archives must fail cleanly, not crash ---
printf "[corruption checks] "
rm -rf test/work_corrupt
mkdir -p test/work_corrupt
./ccompress test/input/tiny.txt -o test/work_corrupt/base.c >/dev/null
sed 's/static const size_t C=[0-9]*;/static const size_t C=1;/' \
    test/work_corrupt/base.c > test/work_corrupt/wrong_c.c
sed 's/\(static const char D\[\]="[^"]*\)."/\1"/' \
    test/work_corrupt/base.c > test/work_corrupt/trunc_d.c
sed 's/\(static const char D\[\]="[^"]*\)"/\1X"/' \
    test/work_corrupt/base.c > test/work_corrupt/extra_d.c
sed 's/\(static const char D\[\]="[^"]*\)"/\1?"/' \
    test/work_corrupt/base.c > test/work_corrupt/invalid_d.c
corrupt_ok=1
for c in wrong_c trunc_d extra_d invalid_d; do
    if ! $CC -std=c90 -pedantic -Wall -Wextra \
        -o test/work_corrupt/$c test/work_corrupt/$c.c 2>/dev/null; then
        corrupt_ok=0
        echo "FAIL (compile $c)"
        break
    fi
    if (cd test/work_corrupt && ./$c >/dev/null 2>&1); then
        rc=0
    else
        rc=$?
    fi
    if [ $rc -eq 0 ] || [ $rc -ge 128 ]; then
        corrupt_ok=0
        echo "FAIL ($c exit $rc)"
        break
    fi
done
if [ $corrupt_ok -eq 1 ]; then
    echo "OK"
    PASS=$((PASS+1))
else
    FAIL=$((FAIL+1))
fi
rm -rf test/work_corrupt

# --- Filename escaping: non-ASCII, trigraphs, quote, backslash ---
# The generated source must not let octal/hex escapes swallow following
# characters or let C90 trigraphs rewrite the name.
case "$(uname -s)" in
MINGW*|MSYS*|CYGWIN*)
    echo "[filename escapes] SKIP (Windows)"
    ;;
*)
    printf "[filename escapes] "
    rm -rf test/work_names
    mkdir -p test/work_names/src test/work_names/out
    printf 'one\n' > 'test/work_names/src/é1.txt'
    printf 'two\n' > 'test/work_names/src/??!x.txt'
    printf 'three\n' > 'test/work_names/src/a"b.txt'
    printf 'four\n' > 'test/work_names/src/a\b.txt'
    (cd test/work_names/src && \
        ../../../ccompress 'é1.txt' '??!x.txt' 'a"b.txt' 'a\b.txt' \
        -o ../names.c >/dev/null)
    if $CC -std=c90 -pedantic -Wall -Wextra \
        -o test/work_names/extract test/work_names/names.c -lpthread 2>/dev/null; then
        (cd test/work_names/out && ../extract > /dev/null 2>&1)
        if diff -r test/work_names/src test/work_names/out >/dev/null 2>&1; then
            echo "OK"
            PASS=$((PASS+1))
        else
            echo "FAIL (extract/diff)"
            FAIL=$((FAIL+1))
        fi
    else
        echo "FAIL (compile)"
        FAIL=$((FAIL+1))
    fi
    rm -rf test/work_names
    ;;
esac

echo "---"

# --- Argo.c self-extracting archive test ---
printf "[Argo.c self-extract] "
rm -rf test/work_argo
mkdir -p test/work_argo
ARGO_FILES="compress.c template.c template_single.c banned.h Makefile README.md LICENSE RELEASE_NOTES.md tools/decoder.c tools/decoder_single.c tools/decoder_core.h tools/mktemplate.py"
./ccompress $ARGO_FILES -o test/work_argo/Argo.c
$CC -o test/work_argo/extract test/work_argo/Argo.c -lpthread
(cd test/work_argo && ./extract > /dev/null 2>&1)
argo_ok=1
for f in $ARGO_FILES; do
    if ! diff -q "$f" "test/work_argo/$f" >/dev/null 2>&1; then
        argo_ok=0
        break
    fi
done
if [ $argo_ok -eq 1 ]; then
    echo "OK"
    PASS=$((PASS+1))
else
    echo "FAIL"
    FAIL=$((FAIL+1))
fi
rm -rf test/work_argo

# --- More than 64 input files must be rejected ---
printf "[>64 input files] "
rm -rf test/work_many
mkdir -p test/work_many
many_ok=1
for i in $(seq 1 65); do
    : > "test/work_many/f$i"
done
if (cd test/work_many && ../../ccompress f1 f2 f3 f4 f5 f6 f7 f8 f9 f10 \
    f11 f12 f13 f14 f15 f16 f17 f18 f19 f20 \
    f21 f22 f23 f24 f25 f26 f27 f28 f29 f30 \
    f31 f32 f33 f34 f35 f36 f37 f38 f39 f40 \
    f41 f42 f43 f44 f45 f46 f47 f48 f49 f50 \
    f51 f52 f53 f54 f55 f56 f57 f58 f59 f60 \
    f61 f62 f63 f64 f65 -o out.c >/dev/null 2>&1); then
    many_ok=0
fi
if [ $many_ok -eq 1 ]; then
    echo "OK"
    PASS=$((PASS+1))
else
    echo "FAIL"
    FAIL=$((FAIL+1))
fi
rm -rf test/work_many

echo "---"
echo "Passed: $PASS  Failed: $FAIL"
test $FAIL -eq 0
