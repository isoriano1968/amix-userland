# z3660-tools: the Z3660's core 1 and HDMI from the AMIX shell.
#   armbench   load/reload a core 1 image, run h264bench, probe (amix-gate core1/tools)
#   zzglstat   the GL core's counters and ring (amix-gate core1/tools)
#   ovloff     the video overlay off (amix-gate core1/tools)
#   ztop       sensors, clocks and what runs on core 1 (amix-gate core1/tools);
#              the launchers of the core 1 programs, ztopcde, amixsysmon and
#              amixtop read it (until now hand-installed in /usr/amiga/bin)
#   c1net      core 1's own network: address, counters, an HTTP GET by core 1
#              (amix-gate core1/tools; until now hand-installed in
#              /root/z3660ARMCores)
#   hdmioff    silence on the HDMI sound ring (tools/net/hdmioff.c)
#   S98z3660core  /etc/rc2.d: the default core 1 program at boot (files/)
# They find the board through library/rtgdev (<amix/rtgdev.h>, rtgls):
# /dev/z3660rtg on a kit kernel, the older kernels' /dev/zz9000 by the
# driver's answer.
# armbench is where the core images are, /root/z3660ARMCores (the launchers of
# vplay, ffplay, amixcast, lamerintro and halloween call it there; the q3,
# uae and wolf cores are packaged there), with a link in /opt/amix/bin.
COMPONENT_NAME    = z3660-tools
COMPONENT_VERSION = 3

include ../../../make-rules/shared.mk

export PATH := $(AMIX_TOOLS):$(PATH)
GATE   = $(AMIX_GATE)/usr/src/firmware/core1
CFLAGS = -O2 $(AMIX_CPU_BASELINE) -fcommon -w -U__linux__ -Ulinux -D__amix__ -DSVR4 -I$(GATE)/zzgl `$(PKG_CONFIG) --cflags rtgdev`
PROGS  = armbench zzglstat ovloff ztop c1net hdmioff

build:
	@test -f $(GATE)/tools/armbench.c || { echo "no amix-gate in $(AMIX_GATE) (AMIX_GATE)"; exit 1; }
	mkdir -p $(BUILD_DIR)
	for p in armbench zzglstat ovloff ztop c1net; do \
		m68k-elf-gcc $(CFLAGS) -o $(BUILD_DIR)/$$p $(GATE)/tools/$$p.c || exit 1; done
	m68k-elf-gcc $(CFLAGS) -o $(BUILD_DIR)/hdmioff ../../../tools/net/hdmioff.c
	for p in $(PROGS); do m68k-elf-strip $(BUILD_DIR)/$$p && \
		../../../tools/amix-fix-needed $(BUILD_DIR)/$$p > /dev/null || exit 1; done

stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/root/z3660ARMCores $(STAGE_DIR)/opt/amix/bin
	cp $(BUILD_DIR)/armbench $(STAGE_DIR)/root/z3660ARMCores/
	ln -s ../../../root/z3660ARMCores/armbench $(STAGE_DIR)/opt/amix/bin/armbench
	cp $(BUILD_DIR)/zzglstat $(BUILD_DIR)/ovloff $(BUILD_DIR)/ztop $(BUILD_DIR)/c1net $(BUILD_DIR)/hdmioff $(STAGE_DIR)/opt/amix/bin/
	chmod 755 $(STAGE_DIR)/root/z3660ARMCores/armbench $(STAGE_DIR)/opt/amix/bin/zzglstat \
		$(STAGE_DIR)/opt/amix/bin/ovloff $(STAGE_DIR)/opt/amix/bin/ztop $(STAGE_DIR)/opt/amix/bin/c1net $(STAGE_DIR)/opt/amix/bin/hdmioff
	mkdir -p $(STAGE_DIR)/etc/rc2.d
	cp files/S98z3660core $(STAGE_DIR)/etc/rc2.d/
	chmod 744 $(STAGE_DIR)/etc/rc2.d/S98z3660core
	$(manifest_files)
	$(CPU_SCAN) $(STAGE_DIR)

.PHONY: build stage
