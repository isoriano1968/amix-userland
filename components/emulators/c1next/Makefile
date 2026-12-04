# c1next: the Previous NeXT emulator (by way of BMNeXT, Previous SVN r1858)
# as a program for the Z3660's ARM core 1: a NeXTcube/NeXTstation running
# NeXTSTEP or OPENSTEP beside AMIX, picture in the RTG overlay, sound on HDMI,
# the NeXT's disk an image on the Z3660's SD card.  See DESIGN.md.
COMPONENT_NAME    = c1next
COMPONENT_VERSION = 0.1
BMNEXT_COMMIT     = d47ba4ee37bfd6980da617668b931d301555c349
COMPONENT_ARCHIVE = bmnext-$(BMNEXT_COMMIT).tar.gz
COMPONENT_URL     = https://github.com/jhonnaker1/bmnext/archive/$(BMNEXT_COMMIT).tar.gz
# from git archive --format=tar.gz of the commit (what GitHub serves); if
# GitHub's gzip ever differs, check the tree with git instead
COMPONENT_SHA256  = 4d35d5e7a49cc6eac0f9d8a7a811b5a0967cceb04f2a392d7a686eca427dfb4f
CLEAN_FILES       = $(COMPONENT_ARCHIVE)

include ../../../make-rules/shared.mk
include ../../../make-rules/z3660.mk

SRC       = $(BUILD_DIR)/bmnext
# the core 1 harness (bench.h, lscript.ld, Xilinx.spec)
Z3660_CORE1 ?= $(AMIX_GATE)/usr/src/firmware/core1
ZLIB_TGZ     = $(abspath ../../library/zlib/zlib-1.3.1.tar.gz)
C1MAKE       = PATH=$(ARM):$$PATH $(MAKE) -f $(CURDIR)/files/core1/Makefile BMNEXT=$(SRC) \
               ZLIB_TGZ=$(ZLIB_TGZ) Z3660_CORE1=$(Z3660_CORE1) Z3660=$(Z3660)

# the pristine archive, then our patches
prep: $(COMPONENT_ARCHIVE)
	rm -rf $(SRC)
	mkdir -p $(BUILD_DIR)
	tar xzf $(COMPONENT_ARCHIVE) -C $(BUILD_DIR)
	mv $(BUILD_DIR)/bmnext-$(BMNEXT_COMMIT) $(SRC)
	for p in patches/*.patch; do patch -s -p1 -d $(SRC) < $$p || exit 1; done

$(ZLIB_TGZ):
	$(MAKE) -C ../../library/zlib zlib-1.3.1.tar.gz

# the core 1 image and the AMIX helper
build: $(ZLIB_TGZ) $(Z3660_TREE)
	test -d $(SRC) || $(MAKE) prep
	$(C1MAKE) OUT=$(BUILD_DIR)/core1
	mkdir -p $(BUILD_DIR)/amix
	$(AMIX_CC) -O2 $(AMIX_CPU_BASELINE) -Wall -I$(Z3660_CORE1)/cores/h264bench -Ifiles/core1 `$(PKG_CONFIG) --cflags rtgdev` \
	    files/amix/c1next.c -o $(BUILD_DIR)/amix/c1next

# on the PC: the real core 1 image in qemu-system-arm's Zynq, fakenext.py as
# core 0 and AMIX; a NeXT ROM and a disk image of your own
#   make check ROM=<Rev_2.5_v66.BIN> DISK=<NeXT disk image> [SECS=600]
SECS ?= 600
check:
	@test -n "$(ROM)" -a -n "$(DISK)" || { echo "make check ROM=<NeXT ROM> DISK=<disk image>"; exit 2; }
	mkdir -p $(BUILD_DIR)/check
	sed -e "s|@ROM@|/roms/$$(basename $(ROM))|" -e 's|@DISK@|SD:/next/disk.dd|' files/qemu/station.cfg > $(BUILD_DIR)/check/previous.cfg
	files/qemu/run.sh -elf $(BUILD_DIR)/core1/next.elf -rom $(ROM) -cfg $(BUILD_DIR)/check/previous.cfg \
	    -sd SD:/next/disk.dd=$(DISK) -secs $(SECS) -ppm $(BUILD_DIR)/check | tee $(BUILD_DIR)/check/log

stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/root/z3660ARMCores $(STAGE_DIR)/opt/amix/bin
	cp $(BUILD_DIR)/core1/z3660ARM_Core_next.bin $(STAGE_DIR)/root/z3660ARMCores/
	cp $(BUILD_DIR)/amix/c1next $(STAGE_DIR)/opt/amix/bin/
	$(manifest_files)

.PHONY: prep build check stage
