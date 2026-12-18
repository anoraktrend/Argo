#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Argo - Self-Extracting C Archives
# Copyright (c) 2026 Lucy Ada Randall
# See LICENSE file for full MIT license text.
#
# Generate template.c (multi-file) or template_single.c (single-file) from
# a decoder profile and the shared decoder core:
# the profile source (which includes decoder_core.h and contains the
# %%D%%/%%N%%/%%S%%/%%C%%/%%F%% markers in the core) is expanded with the core,
# minified, and escaped into a C string literal, split into chunks of at most
# 4000 characters (staying within the C99 limit of 4095 required characters
# in a string literal) so it compiles on any conforming compiler.
# Minifying keeps the decoder readable in the repository while not inflating
# every generated archive: the template is embedded in full, so whitespace
# and comments in the decoder sources would otherwise be paid for by every
# archive, which matters for the tiny files Argo targets.
# The header comment must never contain the markers verbatim, since
# ccompress substitutes the first occurrence of each marker.
# The banned.h audit include is stripped from the payload so generated
# archives remain self-contained; the decoder source itself is audited
# against banned.h in the repository and by the test suite.

import sys

LIT_MAX = 4000
WRAP = 160
MARKERS = ('%%D%%', '%%N%%', '%%S%%', '%%C%%', '%%F%%')

# Longest first so the tokenizer never splits e.g. '<<=' into '<' '<'.
PUNCT = sorted((
    '<<=', '>>=', '...', '->', '++', '--', '<<', '>>', '<=', '>=',
    '==', '!=', '&&', '||', '+=', '-=', '*=', '/=', '%=', '&=', '|=',
    '^=', '##',
), key=len, reverse=True)


def strip_comments(src):
    """Remove C comments without touching string or character literals."""
    out = []
    i = 0
    n = len(src)
    while i < n:
        c = src[i]
        if c in '"\'':
            q = c
            out.append(c)
            i += 1
            while i < n:
                out.append(src[i])
                if src[i] == '\\' and i + 1 < n:
                    out.append(src[i + 1])
                    i += 2
                    continue
                if src[i] == q:
                    i += 1
                    break
                i += 1
            continue
        if c == '/' and i + 1 < n and src[i + 1] == '*':
            j = src.find('*/', i + 2)
            if j < 0:
                sys.exit('template: unterminated comment in decoder')
            out.append(' ')
            i = j + 2
            continue
        out.append(c)
        i += 1
    return ''.join(out)


def is_word(c):
    return c.isalnum() or c == '_'


def tokenize(line):
    toks = []
    i = 0
    n = len(line)
    while i < n:
        c = line[i]
        if c.isspace():
            i += 1
            continue
        if c == '%':
            mk = next((m for m in MARKERS if line.startswith(m, i)), None)
            if mk:
                toks.append(('M', mk))
                i += len(mk)
                continue
        if c in '"\'':
            j = i + 1
            while j < n:
                if line[j] == '\\':
                    j += 2
                    continue
                if line[j] == c:
                    j += 1
                    break
                j += 1
            if j > n:
                j = n
            toks.append(('S', line[i:j]))
            i = j
            continue
        if is_word(c):
            j = i + 1
            while j < n and is_word(line[j]):
                j += 1
            toks.append(('W', line[i:j]))
            i = j
            continue
        for p in PUNCT:
            if line.startswith(p, i):
                toks.append(('P', p))
                i += len(p)
                break
        else:
            toks.append(('P', c))
            i += 1
    return toks


def punct_merge(a, b):
    """True if writing a+b without a space would lex differently."""
    if a == '/' and b[0] in '/*':
        return True
    for q in PUNCT:
        if q.startswith(a) and len(q) > len(a) and b.startswith(q[len(a):]):
            return True
    return False


def need_space(prev, cur):
    if prev is None:
        return False
    pk, pv = prev
    ck, cv = cur
    if pk in ('W', 'M') and ck in ('W', 'M'):
        return True
    if pk == 'P' and ck == 'P':
        return punct_merge(pv, cv)
    if pk == 'S' and ck in ('S', 'W', 'M'):
        return True
    if pk in ('W', 'M') and ck == 'S':
        return True
    if pk in ('W', 'M') and ck == 'P' and cv == '.' and pv[0].isdigit():
        return True
    if pk == 'P' and pv == '.' and ck in ('W', 'M') and cv[0].isdigit():
        return True
    return False


def minify(src):
    src = strip_comments(src)
    lines = []
    cur = []
    width = 0
    prev = None

    def flush():
        nonlocal cur, width
        if cur:
            lines.append(''.join(cur))
            cur = []
            width = 0

    for raw in src.splitlines():
        line = raw.strip()
        if not line or line == '#include "banned.h"':
            continue
        if line.startswith('#'):
            flush()
            lines.append(line)
            prev = None
            continue
        for tok in tokenize(line):
            sep = bool(cur) and need_space(prev, tok)
            if cur and width + len(tok[1]) + (1 if sep else 0) > WRAP:
                flush()
                sep = False
            if sep:
                cur.append(' ')
                width += 1
            cur.append(tok[1])
            width += len(tok[1])
            prev = tok
    flush()
    return '\n'.join(lines) + '\n'


def esc(src):
    out = []
    for ch in src:
        if ch == '"':
            out.append('\\"')
        elif ch == '\\':
            out.append('\\\\')
        elif ch == '?':
            out.append('\\?')  # neutralise C90 trigraphs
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


def expand_core(src, core):
    """Replace the single #include "decoder_core.h" line with core text."""
    out = []
    found = 0
    for line in src.splitlines(True):
        if line.strip() == '#include "decoder_core.h"':
            out.append(core)
            if not core.endswith('\n'):
                out.append('\n')
            found += 1
        else:
            out.append(line)
    if found != 1:
        sys.exit('profile must include decoder_core.h exactly once')
    return ''.join(out)


def main():
    args = sys.argv[1:]
    single = False
    if args and args[0] == '--single':
        single = True
        args = args[1:]
    if len(args) != 4 or args[0] != '-o':
        sys.exit('usage: mktemplate.py [--single] -o template.c profile.c decoder_core.h')
    out_path, prof_path, core_path = args[1], args[2], args[3]
    prof = open(prof_path).read()
    core = open(core_path).read()
    dec = expand_core(prof, core)
    for mk in MARKERS:
        if dec.count(mk) != 1:
            sys.exit('decoder must contain exactly one %r marker' % mk)
    dec = minify(dec)
    body = esc(dec)
    chunks = chunk(body)
    lit = '"\n"'.join(chunks)
    sym = 'argo_tpl_single' if single else 'argo_tpl'
    cmd = ('tools/mktemplate.py --single -o template_single.c '
           'tools/decoder_single.c tools/decoder_core.h' if single else
           'tools/mktemplate.py -o template.c tools/decoder.c tools/decoder_core.h')
    header = (
        '// SPDX-License-Identifier: MIT\n'
        '// Argo - Self-Extracting C Archives\n'
        '// Copyright (c) 2026 Lucy Ada Randall\n'
        '// See LICENSE file for full MIT license text.\n'
        '//\n'
        '// GENERATED FILE: do not edit by hand; regenerate with\n'
        '// ' + cmd + '\n'
        '//\n'
        '// This file is the decoder embedded into every archive ccompress\n'
        '// generates. The decoder is minified before embedding, with the\n'
        '// payload markers (D, N, S, C, F placeholders between %% signs)\n'
        '// replaced by the compressed payload, filenames, sizes, and counts.\n'
        '// Keep the encoder (compress.c) and the decoder sources in lock-step.\n'
    )
    with open(out_path, 'w') as f:
        f.write(header)
        f.write('\nconst char %s[] =\n' % sym)
        f.write('"' + lit + '";\n')
    print('%s: %d bytes minified, %d literal chunks' % (out_path, len(dec), len(chunks)))


if __name__ == '__main__':
    main()
