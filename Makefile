# SPDX-License-Identifier: MIT
# Argo - Self-Extracting C Archives
# Copyright (c) 2026 Lucy Ada Randall
# See LICENSE file for full MIT license text.

# Cosmopolitan support: ensure cosmocc from /opt/cosmocc/bin is in PATH
ifeq ($(COSMOPOLITAN),1)
export PATH := /opt/cosmocc/bin:$(PATH)
CC := cosmocc
else
CC ?= clang
endif
STD := $(shell $(CC) -std=c23 -E -x c /dev/null -o /dev/null 2>/dev/null && echo c23 || echo c2x)
CFLAGS = -Wall -Wextra -pedantic -std=$(STD)  -Os -ffast-math -D_POSIX_C_SOURCE=200809L
ifeq ($(COSMOPOLITAN),1)
CFLAGS += -DCOSMOPOLITAN
else
CFLAGS += -march=native
endif
LDFLAGS = -lpthread

TARGET = ccompress

LINT = flawfinder
LINT_FAIL_LEVEL ?= 3

ifeq ($(CC),cl)
NO_OL =
OBJOUT = /Fo
LINKOUT = /Fe
else
NO_OL = -Wno-overlength-strings
OBJOUT = -o
LINKOUT = -o
endif

.PHONY: all clean test lint templates

all: $(TARGET)

$(TARGET): compress.c template.c template_single.c
	$(CC) -c template.c $(OBJOUT)template.o $(NO_OL) $(CFLAGS)
	$(CC) -c template_single.c $(OBJOUT)template_single.o $(NO_OL) $(CFLAGS)
	$(CC) $(CFLAGS) $(LINKOUT)$@ compress.c template.o template_single.o $(LDFLAGS)

templates:
	python3 tools/mktemplate.py -o template.c tools/decoder.c tools/decoder_core.h
	python3 tools/mktemplate.py --single -o template_single.c tools/decoder_single.c tools/decoder_core.h

clean:
	rm -f $(TARGET) template.o template_single.o test_extract test.*.c

test: $(TARGET)
	@echo "Testing ccompress..."
	@echo "int main(void) { printf(\"hello\\n\"); return 0; }" > test_input.c
	./$(TARGET) test_input.c -o test_output.c
	$(CC) -o test_extract test_output.c
	@echo "Extracted output:"
	./test_extract
	@rm -f test_input.c test_output.c test_extract
	@echo "Test passed!"

lint:
	@report=$$($(LINT) compress.c 2>&1); \
	echo "$$report"; \
	if echo "$$report" | grep -qE "Hits@level\+ = .*\[$(LINT_FAIL_LEVEL)\+\] *[1-9]"; then \
		echo "Lint failed: flawfinder found issues at level $(LINT_FAIL_LEVEL)+"; \
		exit 1; \
	fi
