# SPDX-License-Identifier: MIT
# Argo - Self-Extracting C Archives
# Copyright (c) 2026 Lucy Ada Randall
# See LICENSE file for full MIT license text.

CC = clang
STD := $(shell $(CC) -std=c23 -E -x c /dev/null -o /dev/null 2>/dev/null && echo c23 || echo c2x)
CFLAGS = -Wall -Wextra -pedantic -std=$(STD)  -Os -ffast-math -march=native -D_POSIX_C_SOURCE=200809L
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

.PHONY: all clean test lint

all: $(TARGET)

$(TARGET): compress.c template.c
	$(CC) -c template.c $(OBJOUT)template.o $(NO_OL) $(CFLAGS)
	$(CC) $(CFLAGS) $(LINKOUT)$@ compress.c template.o $(LDFLAGS)

clean:
	rm -f $(TARGET) template.o test_extract test.*.c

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
