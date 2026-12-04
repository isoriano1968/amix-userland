# rtgdev: which RTG boards this Amiga has and their device nodes (Z3660 RTG
# /dev/z3660rtg, MNT ZZ9000 /dev/zz9000), for every program that opens an
# RTG driver: <amix/rtgdev.h> (header only, so setuid programs and shared
# libraries need nothing linked), the rtgls command, rtgdev.pc.  Ours: no
# download.  make check runs the unit tests on the build host.
COMPONENT_NAME    = rtgdev
COMPONENT_VERSION = 1.0

include ../../../make-rules/shared.mk
include ../../../make-rules/shlib.mk

export PATH := $(AMIX_TOOLS):$(PATH)
CC     = m68k-elf-gcc $(AMIX_CPU_BASELINE)
CFLAGS = -O2 -Wall -Ifiles

build:
	mkdir -p build
	$(CC) $(CFLAGS) -o build/rtgls files/rtgls.c
	m68k-elf-strip build/rtgls
	../../../tools/amix-fix-needed build/rtgls

check:
	mkdir -p build/test
	cc -Wall -Wextra -Ifiles -o build/test/rtgdev-test test/rtgdev-test.c
	cd build/test && ./rtgdev-test

stage: build
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)$(PREFIX)/bin $(STAGE_DIR)$(PREFIX)/include/amix $(STAGE_DIR)$(PREFIX)/lib/pkgconfig
	cp build/rtgls $(STAGE_DIR)$(PREFIX)/bin/
	cp files/amix/rtgdev.h $(STAGE_DIR)$(PREFIX)/include/amix/
	sed -e 's|@PREFIX@|$(PREFIX)|' -e 's|@VERSION@|$(COMPONENT_VERSION)|' files/rtgdev.pc.in \
		> $(STAGE_DIR)$(PREFIX)/lib/pkgconfig/rtgdev.pc
	$(stage_finish)

.PHONY: build check stage
