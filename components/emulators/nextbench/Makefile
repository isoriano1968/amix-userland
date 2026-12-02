# nextbench -- step 1 of "a NeXT on core 1": how fast Previous's 68030/68040
# CPU core runs on the Z3660's ARM core 1.  Measurement only (no NeXT, no
# picture): Previous's CPU core, unchanged, runs CoreMark 1.01 as bare 68k
# code with the MMU off and on (identity map, 8 KB pages, as NeXTSTEP).
#
#   make prep build          Previous r1847 + gencpu, the payload, the PC,
#                            qemu-arm and core 1 builds, the job files
#   make check               PC + qemu-arm runs (CoreMark must validate)
#
# On the board (via amix-box): armbench -reload z3660ARM_Core_nextbench.bin,
# armbench 030-mmu.par (and 030, 040, 040-mmu), then -reload the core that
# ran before.
#
# Board, 2026-12-02, ARM 866 MHz (PLL), 100 iterations, crc 988c validated:
#   68030 MMU off  4.40 MIPS  34.5 emulated MHz (Previous's cycles)  13.2 CoreMark
#   68030 MMU on   2.65 MIPS  20.8 MHz = 83 % of a 25 MHz NeXT        8.0 CoreMark
#   68040 MMU off  5.58 MIPS  13.4 MHz                                16.8 CoreMark
#   68040 MMU on   3.34 MIPS   8.0 MHz = 32 % of a 25 MHz NeXTstation 10.0 CoreMark
# (CPU alone: no devices, video or events yet; uae4arm's 68020 on core 1: 24.8 CoreMark)
COMPONENT_NAME    = nextbench
COMPONENT_VERSION = 0.1
# Previous (previous.alternative-system.com) has its sources in SVN only:
# trunk r1847 = the Previous 4.4 release, from the git-svn mirror
PREVIOUS_COMMIT   = ce84b442f570ec58c227c2ab6826f06b8dd7c5c5
COMPONENT_ARCHIVE = previous-r1847.tar.gz
COMPONENT_URL     = https://github.com/jfabienke/previous/archive/$(PREVIOUS_COMMIT).tar.gz
COMPONENT_SHA256  = 93d5c883db43b3fed206727cc5b29ebf78e6d2414cc4606018c6c2f55d8a5e02
COREMARK_TGZ      = coremark-1.01.tar.gz
COREMARK_URL      = https://github.com/eembc/coremark/archive/refs/tags/v1.01.tar.gz
CLEAN_FILES       = $(COMPONENT_ARCHIVE) $(COREMARK_TGZ)

include ../../../make-rules/shared.mk
include ../../../make-rules/z3660.mk

SRC       = $(BUILD_DIR)/src
QEMU_ARM ?= $(HOME)/opt/qemu/usr/bin/qemu-arm
Z3660_CORE1 ?= $(AMIX_GATE)/usr/src/firmware/core1
ITER     ?= 300
NBMAKE    = $(MAKE) -f $(CURDIR)/files/core1/Makefile SRC=$(SRC) PAYLOAD=$(BUILD_DIR)/payload/payload.bin

$(COREMARK_TGZ):
	curl -fL --retry 3 -o $@.part $(COREMARK_URL) && mv $@.part $@

prep: $(COMPONENT_ARCHIVE)
	rm -rf $(SRC)
	mkdir -p $(BUILD_DIR)
	tar xzf $(COMPONENT_ARCHIVE) -C $(BUILD_DIR)
	mv $(BUILD_DIR)/previous-$(PREVIOUS_COMMIT) $(SRC)

build: $(COREMARK_TGZ) $(Z3660_TREE)
	test -d $(SRC) || $(MAKE) prep
	COREMARK_TGZ=$(CURDIR)/$(COREMARK_TGZ) sh files/m68k/build.sh $(BUILD_DIR)/payload
	$(NBMAKE) TARGET=pc OUT=$(BUILD_DIR)/pc
	PATH=$(ARM):$$PATH $(NBMAKE) TARGET=host OUT=$(BUILD_DIR)/host
	PATH=$(ARM):$$PATH $(NBMAKE) TARGET=core1 OUT=$(BUILD_DIR)/core1 Z3660=$(Z3660) Z3660_CORE1=$(Z3660_CORE1)
	$(MAKE) params

# armbench job files: "NXBN", cpu level, flags (1 = MMU), iterations, MHz, timeout s
params:
	mkdir -p $(BUILD_DIR)/par
	for j in 030:3:0 030-mmu:3:1 040:4:0 040-mmu:4:1; do \
	    python3 -I -c 'import struct,sys; n,l,f,i=sys.argv[1:5]; open(n,"wb").write(struct.pack(">6I",0x4E58424E,int(l),int(f),int(i),25,300))' \
	        $(BUILD_DIR)/par/$${j%%:*}.par $$(echo $$j | cut -d: -f2) $$(echo $$j | cut -d: -f3) $(ITER) || exit 1; \
	done

check:
	$(BUILD_DIR)/pc/nbhost $(ITER) | tee $(BUILD_DIR)/check-pc.log
	$(QEMU_ARM) -cpu cortex-a9 $(BUILD_DIR)/host/nbhost.elf 30 | tee $(BUILD_DIR)/check-qemu.log
	test $$(grep -c ': status 0, validated' $(BUILD_DIR)/check-qemu.log) = 4

.PHONY: prep build params check
