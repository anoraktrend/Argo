#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Argo - Self-Extracting C Archives
# Copyright (c) 2026 Lucy Ada Randall
# See LICENSE file for full MIT license text.
#
# Generate template.c from tools/decoder.c:
# the decoder source (which contains the %%D%%/%%N%%/%%S%%/%%C%%/%%F%%
# markers) is escaped into a C string literal, split into chunks of at
# most 4000 characters (staying within the C99 limit of 4095 required
# characters in a string literal) so it compiles on any conforming
# compiler. The header comment must never contain the markers verbatim,
# since ccompress substitutes the first occurrence of each marker.
# The banned.h audit include is stripped from the payload so generated
# archives remain self-contained; the decoder source itself is audited
# against banned.h in the repository and by the test suite.

import sys

LIT_MAX = 4000


def esc(src):
    out = []
    for ch in src:
        if ch == '"':
            out.append('\\"')
        elif ch == '\\':
            out.append('\\\\')
        elif ch == '\n':
            out.append('\\n')
        else:
            out.append(ch)
    return ''.join(out)


def chunk(body):
    chunks = []
    start = 0
    while len(body) - start > LIT_MAX:
        cut = start + LIT_MAX
        nl = body.rfind('\\n', start, cut)
        if nl == -1:
            sys.exit('template: no \\n boundary within %d chars' % LIT_MAX)
        chunks.append(body[start:nl + 2])
        start = nl + 2
    chunks.append(body[start:])
    if any(len(c) > 4095 for c in chunks):
        sys.exit('template: chunk exceeds 4095 chars')
    return chunks


def main():
    if len(sys.argv) != 4 or sys.argv[1] != '-o':
        sys.exit('usage: mktemplate.py -o template.c decoder.c')
    out_path, dec_path = sys.argv[2], sys.argv[3]
    dec = open(dec_path).read()
    for mk in ('%%D%%', '%%N%%', '%%S%%', '%%C%%', '%%F%%'):
        if dec.count(mk) != 1:
            sys.exit('decoder must contain exactly one %r marker' % mk)
    dec = '\n'.join(l for l in dec.splitlines()
                    if l != '#include "banned.h"') + '\n'
    body = esc(dec)
    lit = '"\n"'.join(chunk(body))
    header = (
        '// SPDX-License-Identifier: MIT\n'
        '// Argo - Self-Extracting C Archives\n'
        '// Copyright (c) 2026 Lucy Ada Randall\n'
        '// See LICENSE file for full MIT license text.\n'
        '//\n'
        '// GENERATED FILE: do not edit by hand; regenerate with\n'
        '// tools/mktemplate.py -o template.c tools/decoder.c\n'
        '//\n'
        '// This file is the decoder embedded into every archive ccompress\n'
        '// generates. It is emitted verbatim, with the payload markers\n'
        '// (D, N, S, C, F placeholders between %% signs) replaced by the\n'
        '// compressed payload, filenames, sizes, and counts. Keep the\n'
        '// encoder (compress.c) and the decoder (tools/decoder.c) in lock-step.\n'
    )
    with open(out_path, 'w') as f:
        f.write(header)
        f.write('\nconst char argo_tpl[] =\n')
        f.write('"' + lit + '";\n')
    print('%s: %d bytes, %d literal chunks' % (out_path, len(dec), len(chunk(esc(dec)))))


if __name__ == '__main__':
    main()