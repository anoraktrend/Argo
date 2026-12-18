# Argo tiny archives: Base92 packaging and LZMA2-only decoder

Date: 2026-12-15
Status: implemented (2026-12-18)

## Intent

Argo generates self-extracting C archives: one C file that, when compiled,
writes the original file or files back out. The goal is to make those
archives as small as possible while keeping the generated C strictly C90
and portable, and while accepting long encoding times and parallel
compression on the build machine.

Two costs dominate today:

1. **The embedded decoder.** Every archive embeds the minified decoder
   template. Today `template.c` carries 12,967 bytes of minified decoder
   source (13,768 bytes as a C file), including legacy format decoders and
   multi-file machinery even for a single-file archive.
2. **The payload source encoding.** The compressed payload is stored as a
   decimal `unsigned char D[]` array of Base85 ASCII codes. Each symbol
   costs about 3.5 source bytes (digits and commas), so the payload string
   is roughly 4.4 bytes per payload byte: 5 Base85 characters per 4 bytes,
   each written as three decimal digits plus a comma.

The encoding itself (LZMA2) is separate from how it is packaged into C
source. This design fixes the packaging first, removes the legacy decoders,
and shrinks the generated archive dramatically without growing the
decoder. Encoder ratio work (better parsing and match finding) is a
follow-up with a separate design.

## Goals

- Cut generated archive sizes substantially. Measured target on the
  existing corpus: 44% to 75% smaller per archive.
- Keep generated archives strict C90, warning-clean, self-contained, and
  compilable with a plain `cc` (single-file archives without `-lpthread`).
- Keep a single archive format and a single compressed representation:
  LZMA2, with the existing x86 E8/E9 prefilter as a variant.
- Keep encoding parallel and unconstrained in time.
- Preserve extraction behavior: single and multi-file archives, directory
  paths, filename escaping, empty files, and the >64 input rejection.
- Keep `tools/decoder.c` readable and `template*.c` generated; never
  hand-edit a generated template.
- Keep production code (`compress.c`) compiling against the expanded
  `banned.h`.

## Non-goals

- Adding a second codec (PPMd, bzip2, zlib) or a portfolio of formats.
- BCJ2, delta, or long-range prefilters. Earlier measurements showed no
  meaningful gain on the corpus.
- Extended-byte (CP-1252) or Unicode payload alphabets. See Rejected
  approaches for the measurements.
- Integrity checks, checksums, encryption, or CLI changes beyond the
  version string and size reporting.
- Changing the LZMA2 compressor's ratio in this milestone. Porting the
  already-validated LZMA2 encoder fixes is in scope; new parsing or match
  finder work is not.

## Anti-goals

- A decoder change that grows the template for a small ratio gain.
- Per-archive comments, formatting, or whitespace in the generated C.
- A format change that breaks extraction of archives already published.
  (Old archives embed their own decoder, so they remain self-contained;
  the new encoder simply stops emitting legacy flags.)

## Constraints

- Generated archives and the embedded decoder are strictly C90. The
  compressor itself is C23.
- POSIX pthreads, `sysconf`, and `mkdir` are allowed in the generated
  decoder; "C90" is a language-level requirement, not a pure ISO API one.
- The MSVC path in the multi-file decoder uses the existing Win32 thread
  shim. Single-file archives do not need it.
- `banned.h` forbids `printf`, `fprintf`, `memset`, `memcpy`, `strerror`,
  and the other expanded-list functions in production code.
- The decoder template is the dominant fixed cost for tiny archives;
  every template byte matters.
- Existing formats must keep extracting. The new decoder only needs to
  decode the new format because old archives carry their old decoder.
- `lzip` and `lrzip` are ratio baselines, not validators: `lzip` is LZMA1
  and `lrzip` has its own container. `xz` and `7z` are the independent
  LZMA2 validators.
- The working tree has unrelated uncommitted work (Cosmopolitan support,
  directory-path support, test changes, and untracked artifacts). This
  work must not overwrite or revert it.

## Current state (measured in this tree)

- Current encoder emits legacy flag 1 (LZ77/Huffman) and a decimal
  Base85 `D[]` array. The LZMA2 encoder in the experimental copy
  `/tmp/opencode/argo-exp/compress.c` produces standard LZMA2 streams
  (flags 6/7) that `xz --format=raw --lzma2=dict=64MiB` decodes
  byte-for-byte.
- Current minified decoder: 12,967 bytes (4 literal chunks). Current
  `template.c`: 13,768 bytes.
- Current archive sizes versus the measured packaging result:

| input | original | current archive | new archive | reduction |
|---|---:|---:|---:|---:|
| `mixed.txt` | 11,123 | 36,563 | 11,979 | 67.2% |
| `compress.c` | 10,047 | 32,979 | 11,281 | 65.8% |
| `compress_new.c` | 26,385 | 57,667 | 15,945 | 72.4% |
| `random.bin` | 50,000 | 218,702 | 68,905* | 68.5% |
| `far_match.bin` | 105,000 | 423,240 | 107,300 | 74.6% |
| `long_run.bin` | 200,000 | 13,054 | 7,344 | 43.7% |
| `repetitive.bin` | 49,460 | 17,552 | 7,654 | 56.4% |
| `alt_runs.bin` | 175,000 | 13,619 | 7,515 | 44.8% |
| `repeat_offset.bin` | 4,000 | 13,280 | 7,381 | 44.4% |

\* The spike used the experimental encoder, which still falls back to a
raw stored flag for incompressible input. Under always-LZMA2, LZMA2
stored chunks add roughly 4 bytes to `random.bin`'s payload (about 10
bytes to the archive). The other rows use compressed LZMA2 chunks.

- Multi-file example (`mixed.txt` + `repetitive.bin`): 41,277 bytes
  today, 13,771 bytes with the new multi-file template and Base92.
- Measured minified template sizes for the LZMA2-only new format:
  - single-file Base92: 7,307 bytes
  - multi-file Base92: 8,780 bytes
  - single-file Base85 as a string literal: 7,343 bytes (so Base92's
    13-bit pair loop is 36 bytes smaller than Base85's 5-char loop)
- `tools/decoder.c` currently contains legacy decoders (flags 0-5:
  stored, LZ77, RLE, Huffman tables) and `rd_vl`/`rd_bit`/`rd_bits`/
  `rd_huf`/`rd_tbl`, all of which become dead under always-LZMA2.

## Approaches considered

### A. Add a second codec inside one format

Keep LZMA2 but add PPMd or bzip2, selected per file. Rejected: each
decoder is large and permanent template overhead. Measurements showed the
LZMA2 encoder itself is only 4-7% behind `xz -9e` on text; a second codec
cannot pay for its decoder on tiny archives.

### B. Improve the LZMA2 encoder only

Tune parsing and match finding for better ratio. Rejected as the first
milestone: it does not address the 4.4 bytes of source per payload byte
or the 13 KB decoder, which are much larger costs. It remains a follow-up.

### C. Packaging first: string payload, specialized templates, always LZMA2

**Chosen.** Store the payload as a Base92 C string literal, specialize
the decoder template for single-file versus multi-file archives, and drop
all legacy format paths so the decoder only implements LZMA2. This
attacks both dominant costs and shrinks the template instead of growing
it.

### D. Extended-byte alphabets (CP-1252 or Unicode)

Rejected. The analysis used `mixed.txt`'s 3,784-byte LZMA2 payload:

| encoding | source bytes | source B / payload B |
|---|---:|---:|
| Base85 fixed 5-char groups (today's alphabet) | 4,730 | 1.248 |
| Base92 fixed 5-char groups | 4,730 | 1.248 (no gain) |
| Base92 13-bit pairs (chosen) | 4,658 | 1.231 |
| Base92 whole-stream big-number packing | 4,641 | 1.226 |
| raw CP-1252, 9 chars per 8 bytes | 3,907 | 1.033 |

- Raw CP-1252 looks like a 10-17% win, but it requires bytes >= 128 in
  the C source file. Clang warns `illegal character encoding in string
  literal` (`-Winvalid-source-encoding`); strict C90's source character
  set does not include those bytes; MSVC and non-Western Windows
  codepages can reinterpret or transcode them; Shift-JIS can consume the
  following character as a trail byte; editors, Git filters, and mail
  routinely re-save source as UTF-8. One changed byte corrupts the
  archive.
- CP-1252 characters encoded as UTF-8 cost 2-3 source bytes each: 106 of
  the 123 defined high characters are 2 bytes and 17 are 3 bytes. An
  optimal encoder never uses them, so the result is no better than
  Base92.
- Octal-escaping high bytes costs 4 source bytes per symbol (2.27 B per
  payload byte), far worse than Base85.

### E. Whole-stream Base92 big-number packing

Rejected. It is only 0.36% better than 13-bit pairs (4,641 vs 4,658
bytes on the example) and requires a multi-precision multiply/divide
implementation in every decoder. The bignum code is larger than the
saving except for very large payloads, where archive size is no longer
the sensitive case.

### F. Keep one template for both single and multi-file archives

Rejected. Multi-file support adds 1,473 bytes (pthreads, the Win32 shim,
the worker pool, and path/array handling) to every single-file archive.
Single-file archives are the common case, and 1.5 KB is about 12% of a
typical new tiny archive.

## Design

### 1. Payload encoding: Base92 string

**Alphabet.** The 92 printable ASCII characters in 32..126 excluding
`"` (34), `\` (92), and `?` (63). This excludes every character that
needs escaping in a C string literal or can form a C90 trigraph, so the
generated `D` payload contains no backslashes, quotes, or question marks.
Space is a valid symbol.

**Bit packing.** Each pair of symbols carries 13 bits:

- 92^2 = 8,464 >= 8,192 = 2^13, so every 13-bit value 0..8191 fits in two
  symbols as `a = w / 92`, `b = w % 92`.
- The encoder accumulates payload bytes LSB-first in a small integer and
  emits 13 bits at a time as two characters. The decoder accumulates
  13-bit pairs and emits bytes LSB-first.
- Effective rate: 13 bits per 2 source bytes = 8/6.5 = 1.2308 source
  bytes per payload byte (versus 1.25 for Base85's 5/4 groups).
- The final partial group is zero-padded. The decoder emits exactly `C`
  bytes; the padding bits produce at most one extra output byte, which is
  ignored.

**Declaration.** `D` changes from

```c
static const unsigned char D[] = {36,51,...};
```

to

```c
static const char D[] = " ...chunked at most 4000 chars... ";
```

Multiple adjacent literals are concatenated by the compiler; chunk
boundaries do not need to align with 2-character groups. An empty payload
is `""`.

**Decoder mapping.** The compact inverse maps a byte to its alphabet value
with three conditional decrements:

```c
unsigned a = (unsigned char)s[p] - 32;
if (a > 2) a--;
if (a > 30) a--;
if (a > 58) a--;
```

(`b` is mapped the same way.) The thresholds are the hole positions after
each earlier decrement. Characters in the holes alias their neighbour;
they cannot appear in an encoder-produced string. The decoder does not
reject out-of-alphabet bytes. This matches today's Base85 decoder, which
also maps arbitrary bytes without validation, and keeps the template
small. Safety does not depend on validation: the exact payload length is
checked, output writes are bounded by a `C + 2` allocation, and LZMA2's
chunk and output-size checks detect structural damage. If strict
alphabet validation is ever wanted, a checked mapper costs roughly 200
template bytes.

**Length check.** The decoder verifies the literal length before
decoding:

```c
if (sizeof D - 1 != 2 * ((C / 13) * 8 + ((C % 13) * 8 + 12) / 13))
    return 1;
```

This is the overflow-safe form of `2 * ceil(8 * C / 13)` (13-bit groups
per payload byte `C`). It rejects a truncated, extra, or hand-edited
payload string before decoding.

**Encoder side.** `compress.c` gets a `b92` writer replacing `b85e_arr`:
emit characters from the alphabet via the inverse mapping
(`c = v + 32; if (c >= 34) c++; if (c >= 63) c++; if (c >= 92) c++;`),
wrap literals at 4,000 characters, and print `b92` in the size summary
instead of `b85`.

### 2. LZMA2-only decoder

- Accept only flags 6 (LZMA2) and 7 (LZMA2 + x86 E8/E9 filter). The
  payload layout stays: one flag byte followed by the LZMA2 stream.
- Delete flags 0 (stored), 1/2 (legacy LZ77), 3 (RLE), 4/5 (Huffman) and
  their decoders, plus `rd_vl`, `rd_bit`, `rd_bits`, `rd_huf`, `rd_tbl`,
  and the `g_in_n`/`g_in_end` globals that only those paths used.
- LZMA2's stored chunks cover incompressible input, so no raw flag is
  needed. An empty file archive has `C = 0` and an empty `D` string; the
  decoder skips `lz` entirely (same as today).
- Keep the x86 filter and its flag 7.
- Keep `mkpath`/`fixpath` in both templates so single-file archives with
  directory paths still work.

### 3. Single-file and multi-file templates

Keep one readable decoder source by splitting shared code from the two
entry points:

- `tools/decoder_core.h`: includes, the five markers (`D`, `N`, `S`, `C`,
  `F`), Base92 decode, range coder, LZMA2 decoder, x86 filter, `lz`
  dispatcher, path helpers. Shared by both profiles.
- `tools/decoder.c`: multi-file decoder. Includes the pthread headers and
  MSVC shim, includes `decoder_core.h`, and contains the worker pool
  (`EJ`, `xt`) and the multi-file `main`.
- `tools/decoder_single.c`: single-file decoder. Includes
  `decoder_core.h` (no pthreads), and contains a compact `main` that
  checks `F == 1`, validates `D`'s length, decodes, writes `N[0]`, and
  reports `N[0]` with `puts`.
- `tools/mktemplate.py` gains `--single` and accepts two inputs: the
  profile source and the core. It expands the exact
  `#include "decoder_core.h"` line with the core text, then minifies as
  before. Without `--single` it emits `argo_tpl` (multi); with `--single`
  it emits `argo_tpl_single`.
- Both source files compile directly with the real preprocessor for
  `banned.h` auditing; only `mktemplate.py` sees the concatenation.
- Generated files `template.c` (multi) and `template_single.c` (single)
  are committed and regenerated from the documented commands. The
  Makefile compiles and links both into `ccompress`. The encoder selects
  `argo_tpl_single` when `nf == 1`, otherwise `argo_tpl`.
- The single template keeps `static size_t F = %%F%%;` and checks
  `F == 1` so every marker remains used and hand-edited counts fail.

### 4. Encoder changes

- Port the validated LZMA2 encoder from
  `/tmp/opencode/argo-exp/compress.c` into the repo `compress.c`:
  standard distance convention, LZMA2 chunk headers and property byte,
  stored chunks for incompressible chunks, chunk-local state resets,
  x86 filter selection, and the improved match-finder parameters
  (`HB` 20, `HC` 256, 1 MiB window). Re-verify streams with
  `xz --format=raw --lzma2=dict=64MiB` and `7z`.
- Make `cmp()` always emit flag 6 or 7. Delete the RLE encoder, the
  legacy LZ77/Huffman encoders and their tables, and the raw stored
  fallback.
- Replace the experimental copy's `memset`/`strerror`/other banned
  calls with the repo's existing loop/`puterr` patterns so
  `banned.h` passes.
- `gen()` writes `D` as the Base92 string, keeps the `N`/`S`/`C`/`F`
  markers, and chooses the single or multi template by file count.
- Bump the tool version to 2.0.0 (new archive format; old archives still
  extract themselves) and update `README.md` and `RELEASE_NOTES.md`.
- Update the CI/release file bundling to include `template_single.c`.

### 5. Format compatibility

- Old archives embed their old decoder; they keep extracting unchanged.
- The new encoder no longer emits legacy flags 0-5.
- New archives need the new embedded decoder (they carry it), so there is
  no compatibility flag or fallback.

## Rejected details

- **Base92 with 5-character groups.** 92^5 > 2^32 gives the same 5 chars
  per 4 bytes as Base85; no gain. The gain requires the 13-bit pair
  packing.
- **Validated Base92 decoder.** Returning an error on holes or
  out-of-range characters costs roughly 200 template bytes, more than the
  payload gain on the small archives Argo targets. The exact length check
  and LZMA2 structural checks stay.
- **Raw CP-1252, UTF-8 high characters, octal escapes.** See Approach D.
- **Whole-stream Base92 bignum.** See Approach E.
- **Per-archive compression options or comments.** They inflate tiny
  archives; the format is fixed.

## Verification and acceptance

- `make` builds `ccompress`, both template objects, and passes
  `banned.h`.
- Generated archive bytes contain no `"`, `\`, or `?` in `D`.
- Round-trip tests pass for every corpus file, single and multi-file,
  directory paths (`test/input/...`), empty files, filenames with quotes,
  backslashes, and non-ASCII bytes, and the >64 input rejection.
- Strict C90 builds with gcc and clang for both templates: single-file
  archives compile without `-lpthread`; multi-file archives compile with
  it. No new warnings (the existing overlength-string convention is
  unchanged).
- `xz --format=raw --lzma2=dict=64MiB` and `7z` decode every emitted
  LZMA2 stream byte-for-byte.
- ASan/UBSan builds of the encoder and generated decoders complete the
  round-trip corpus.
- Darwin/PureDarwin clang build and extraction pass.
- Corruption checks: wrong `C`, truncated `D`, an extra payload
  character, and an invalid character fail cleanly without a crash.
- Record measured template and archive sizes; each corpus archive must be
  smaller than today's archive.
- Validate the experimental spike's results:
  - single-file Base92 template 7,307 bytes, multi-file 8,780 bytes;
  - `mixed.txt` archive 11,979 bytes; `mixed.txt` + `repetitive.bin`
    archive 13,771 bytes; both round-trip.

## What is left to the builder

- Exact marker/format handling in `mktemplate.py` (core expansion,
  `--single`, symbol name), Makefile rules, and CI bundle updates.
- Exact `banned.h` substitutions while porting the encoder.
- Whether to compare filtered and unfiltered x86 output per archive
  (kept simple in this milestone: keep the existing heuristic).
- Updating the test scripts for the two templates and adding the
  corruption cases.
- Follow-up ratio work after packaging: better parsing/match finding,
  or using liblzma as an encoder with full LZMA2 state handling across
  chunks (which would require the decoder to persist probability and
  position state across `0x80` chunks).
