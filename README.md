# Argo — Self-Extracting C Archives

[![test](https://github.com/anoraktrend/Argo/actions/workflows/test.yml/badge.svg)](https://github.com/anoraktrend/Argo/actions/workflows/test.yml)

Argo is a compression tool that creates **self-extracting C source archives**.
The output is a single `.c` file that decompresses and restores the original files when compiled and run.

The compressor always uses LZMA2 (stored chunks cover incompressible data);
the generated archive adds a decoder stub (about 7 KB minified for a
single-file archive and about 8.7 KB for a multi-file archive, so tiny
inputs are dominated by the stub rather than the payload).

## Usage

```sh
cc -o ccompress compress.c && ./ccompress compress.c Makefile -o Argo.c
cc -o extract Argo.c && ./extract
```

The compressor (`ccompress`) reads any number of input files and produces `Argo.c`.
The resulting C file is compiled and executed to reproduce the original files.

Recommended flags for the generated archive (produces smaller binaries).
Single-file archives do not need `-lpthread`:

```sh
cc -std=c90 -Os -ffast-math -march=native Argo.c -o extract && ./extract
```

Multi-file archives use POSIX threads, so add `-lpthread`:

```sh
cc -std=c90 -Os -ffast-math -march=native -lpthread Argo.c -o extract && ./extract
```

Drop `-ffast-math -march=native` on older or non-GCC/Clang compilers.

On MSVC:

```
cl /O1 /fp:fast Argo.c /Fe:extract.exe
```

## How it works

1. **LZMA2 compression** with a range-coded, probability-model entropy coder and multithreaded chunked encoding; stored chunks cover incompressible data
2. **Base92 encoding** of the compressed stream as a C string literal, using an alphabet that avoids `"`, `\`, and `?`
3. The decoder (`b92` + `lz` + `lzma2_d`) is embedded in the generated C file. Single-file archives use a compact single-file decoder; multi-file archives embed a threaded file extractor

Multi-file archives decompress and extract files using **POSIX threads** (pthreads) on Linux/macOS/MinGW, and a Win32 thread shim on MSVC. Single-file archives are single-threaded and do not need pthreads.

## Requirements

- A C23 compiler (GCC, Clang) for the compressor
- The generated archive is strict C90 (ANSI C) and compiles with any C90-or-later compiler (GCC, Clang, MSVC, MinGW) on Linux, macOS, or Windows
- Single-file archives need no thread library; multi-file archives use pthreads (or the built-in Win32 shim on MSVC)

## Building

```sh
make
```

## Testing

```sh
make test
```

Or run the full test suite:

```sh
test/run.sh              # Linux, macOS, MinGW
pwsh test/run.ps1        # MSVC on Windows
```

The CI pipeline (`test.yml`) runs tests across 5 environments: Linux (glibc), Alpine Linux (musl), macOS, MinGW (msys2), and MSVC.

## Version

```sh
./ccompress --version
```

## License

MIT — see [LICENSE](LICENSE) for details.
