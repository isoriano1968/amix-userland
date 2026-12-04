# rtg-tools: the RTG drivers' tools (amix-gate io/zz9000 tools, for the Z3660
# RTG and the MNT ZZ9000: the same ioctls) and the boot's RTG console:
#   zz9k_test     diagnostics, and the console redirect S99zz9000 runs
#   zz9k_mode     show or set the mode;  zz9k_modes  the mode table
#   zz9k_cat      text onto the RTG;  zz9k_reg, zz9k_rw, zz9k_maptest  tests
#   zz9k_monsw    the monitor switch line (root, /dev/mem)
#   zz9k_console, zz9k_demo  scripts;  colorls
#   S99zz9000     /etc/rc2.d: the console on the first RTG board at boot
# Every tool takes the first RTG board (library/rtgdev: the Z3660 RTG on
# /dev/z3660rtg, else an MNT ZZ9000 on /dev/zz9000) unless given a node.
# Until now these were installed by hand into /usr/amiga/bin; the scripts and
# S99zz9000 no longer look there (amix-gate, 2026-12-04).
COMPONENT_NAME    = rtg-tools
COMPONENT_VERSION = 1

include ../../../make-rules/shared.mk

export PATH := $(AMIX_TOOLS):$(PATH)
ZZ     = $(AMIX_GATE)/usr/src/uts/amiga/io/zz9000/overlay/usr/sys/amiga/driver/zz9000
CFLAGS = -O2 $(AMIX_CPU_BASELINE) -fcommon -w -std=gnu89 -U__linux__ -Ulinux -D__amix__ -DSVR4 -I$(ZZ) `$(PKG_CONFIG) --cflags rtgdev`
PROGS  = zz9k_test zz9k_mode zz9k_modes zz9k_cat zz9k_reg zz9k_rw zz9k_maptest zz9k_monsw colorls
SCRIPTS = zz9k_console zz9k_demo

build:
	@test -f $(ZZ)/tools/zz9k_test.c || { echo "no amix-gate in $(AMIX_GATE) (AMIX_GATE)"; exit 1; }
	mkdir -p $(BUILD_DIR)
	for p in $(PROGS); do \
		m68k-elf-gcc $(CFLAGS) -o $(BUILD_DIR)/$$p $(ZZ)/tools/$$p.c || exit 1; \
		m68k-elf-strip $(BUILD_DIR)/$$p && ../../../tools/amix-fix-needed $(BUILD_DIR)/$$p > /dev/null || exit 1; \
	done

stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/usr/local/bin $(STAGE_DIR)/etc/rc2.d
	for p in $(PROGS); do cp $(BUILD_DIR)/$$p $(STAGE_DIR)/usr/local/bin/ && chmod 755 $(STAGE_DIR)/usr/local/bin/$$p; done
	for s in $(SCRIPTS); do cp $(ZZ)/tools/$$s $(STAGE_DIR)/usr/local/bin/ && chmod 755 $(STAGE_DIR)/usr/local/bin/$$s; done
	cp $(ZZ)/init/S99zz9000 $(STAGE_DIR)/etc/rc2.d/S99zz9000
	chmod 744 $(STAGE_DIR)/etc/rc2.d/S99zz9000
	$(manifest_files)
	$(CPU_SCAN) $(STAGE_DIR)

.PHONY: build stage
