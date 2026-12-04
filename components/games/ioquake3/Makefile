# ioquake3 for AMIX: the 060 build with GL on the Z3660's core 1 (zzgl,
# x11/mesa-183) or soft3D, and the whole engine on core 1 (files/core1,
# z3660ARM_Core_q3.bin, run by c1q3; DESIGN-core1.md).
COMPONENT_NAME    = ioquake3
COMPONENT_VERSION = 87a99d1
COMPONENT_ARCHIVE = ioquake3-87a99d1.tar.gz
COMPONENT_URL     = https://github.com/ioquake/ioq3/archive/87a99d18206e878a20289f05ac3c16005dcae5c3.tar.gz
COMPONENT_SHA256  = 8c0c2cdc2326a5f303afe09914b445609780f1ff9337fab5224afc33607bf720
CLEAN_FILES       = $(COMPONENT_ARCHIVE)

include ../../../make-rules/shared.mk
include ../../../make-rules/z3660.mk

SRC = $(BUILD_DIR)/ioq3-87a99d18206e878a20289f05ac3c16005dcae5c3

# the patched source with amix/; build there with amix/build.py
prep: $(COMPONENT_ARCHIVE)
	mkdir -p $(BUILD_DIR)
	tar xzf $(COMPONENT_ARCHIVE) -C $(BUILD_DIR)
	for p in patches/*.patch; do patch -s -p1 -d $(SRC) < $$p; done
	cp -R files/amix $(SRC)/amix

.PHONY: prep

# --- the whole engine on the Z3660's core 1 (DESIGN-core1.md) ---
Z3660_CORE1 ?= $(abspath ../../../../amix-gate/usr/src/firmware/core1)
# Z3660 and ARM: make-rules/z3660.mk
C1MAKE       = PATH=$(ARM):$$PATH $(MAKE) -f $(CURDIR)/files/core1/Makefile SRC=$(SRC) \
               OUT=$(BUILD_DIR)/core1 Z3660_CORE1=$(Z3660_CORE1) Z3660=$(Z3660) MESA=$(MESA_C1)
# Mesa 18.3 for core 1 (libOSMesa.a for the ARM, its headers): x11/mesa-183 builds it
MESA_C1      = $(abspath ../../x11/mesa-183/build/core1)
# the demo's data for the qemu test (not in git)
Q3DATA      ?= $(abspath ../../../../private/quake/data)

# the core 1 image (needs amix-gate's build/arm/libOSMesa.a: xbuild.py arm)
# and c1q3, its 68k helper
core1: $(Z3660_TREE)
	test -d $(SRC) || $(MAKE) prep
	$(MAKE) -C ../../library/dlmalloc malloc-2.8.6.c
	$(MAKE) -C ../../x11/mesa-183 arm
	$(C1MAKE)
	$(MAKE) c1q3

# c1q3, the 68k side: it loads the image onto core 1 and passes keys, mouse and
# the window; the game itself runs on the ARM, so the 68020..68060 baseline
c1q3:
	mkdir -p $(BUILD_DIR)/amix
	$(AMIX_CC) -O2 $(AMIX_CPU_BASELINE) -Wall -Wno-implicit-int -I$(Z3660_CORE1)/cores/h264bench -Ifiles/core1 `$(PKG_CONFIG) --cflags rtgdev` \
	    -I$(SRC)/code/client files/amix/c1q3.c -o $(BUILD_DIR)/amix/c1q3 `$(PKG_CONFIG) --cflags --libs x11`

# the real image in qemu's Zynq with fake060.py as the 68k: q3dm1 loads, a
# frame of it is drawn and the config comes back (always before a board test)
check-core1:
	rm -rf $(BUILD_DIR)/check1 && mkdir -p $(BUILD_DIR)/check1/base/demoq3 $(BUILD_DIR)/check1/home
	ln -s $(Q3DATA)/demoq3/pak0.pk3 $(BUILD_DIR)/check1/base/demoq3/pak0.pk3
	files/qemu/run.sh -base $(BUILD_DIR)/check1/base -home $(BUILD_DIR)/check1/home -secs 600 \
	    -at 10 "devmap q3dm1" -shot 240 $(BUILD_DIR)/check1/q3dm1.ppm -at 250 quit -- \
	    +set fs_basepath /base +set fs_homepath /home +set com_basegame demoq3 +set vm_cgame 0 \
	    +set vm_game 0 +set vm_ui 0 +set sv_pure 0 +set r_mode -1 +set r_customwidth 640 \
	    +set r_customheight 480 +set s_mixahead 0.5 | tee $(BUILD_DIR)/check1/log
	grep -q "CL_InitCGame:" $(BUILD_DIR)/check1/log
	test -s $(BUILD_DIR)/check1/home/demoq3/q3config.cfg

# what goes on AMIX for the core 1 game; files/amix/install-c1q3.sh puts it there
stage-core1:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/root/z3660ARMCores $(STAGE_DIR)/opt/amix/bin $(STAGE_DIR)/opt/ioq3
	cp $(BUILD_DIR)/core1/z3660ARM_Core_q3.bin $(STAGE_DIR)/root/z3660ARMCores/
	cp files/amix/q3.sh $(STAGE_DIR)/opt/ioq3/
	cp $(BUILD_DIR)/amix/c1q3 $(STAGE_DIR)/opt/amix/bin/
	cp files/amix/install-c1q3.sh $(STAGE_DIR)/
	# the ELF of every staged image, by its hash: profiles (c1q3 -profile) map
	# only onto the very build that ran
	mkdir -p $(BUILD_DIR)/elf
	cp $(BUILD_DIR)/core1/q3.elf $(BUILD_DIR)/elf/q3-`sha256sum $(BUILD_DIR)/core1/z3660ARM_Core_q3.bin | cut -c1-16`.elf

# the IPS stage (ioquake3.manifest): what stage-core1 puts on the box, without
# its install script: the core 1 image, c1q3 (setuid in the manifest), q3.sh
stage: core1
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/root/z3660ARMCores $(STAGE_DIR)/opt/amix/bin $(STAGE_DIR)/opt/ioq3
	cp $(BUILD_DIR)/core1/z3660ARM_Core_q3.bin $(STAGE_DIR)/root/z3660ARMCores/
	cp files/amix/q3.sh $(STAGE_DIR)/opt/ioq3/
	cp $(BUILD_DIR)/amix/c1q3 $(STAGE_DIR)/opt/amix/bin/
	chmod 755 $(STAGE_DIR)/opt/ioq3/q3.sh $(STAGE_DIR)/opt/amix/bin/c1q3
	@$(manifest_files)

.PHONY: core1 c1q3 check-core1 stage-core1 stage
