# system/kernel-a3000-z3660-528m: the A3000 + Z3660 (68060, 528 MB) kernel
# the driver way (amix-gate port/docs/A3000-KIT-KERNEL.md): the machine
# profile as /etc/amix/kernel/profile.conf, and through its requirements
# the driver kits it lists that may be shipped.  z3660rtg-font (the Z3660
# RTG with the console font) and audio carry objects made from Commodore's
# usr/sys (KIT.info commodore=): the host makes them into /var/amix/kits/040,
# as it makes /stand/unix.base.  0.2: profile rev 3 (amix-gate
# port/docs/Z3660-DRIVER-NAMES.md): the Z3660's own drivers, the RTG on
# /dev/z3660rtg (c 55 0, made by the kernel install), z3660net-int6,
# vt040-z3660rtg.
# amix-kernel-relink (amix-gate port/tools, on the host with -R) then
# writes /stand/unix.new; /stand/unix stays the default until promoted.
#   make stage   build/stage/etc/amix/kernel/profile.conf
COMPONENT_NAME    = kernel-a3000-z3660-528m
COMPONENT_VERSION = 0.2
PROFILE           = a3000-z3660-528m
AMIX_GATE_COMMIT  = 2be2bf0d3a0eaa946cc9acfd941eeff6ec1809c1

include ../../../make-rules/shared.mk

build: $(BUILD_DIR)/profile.conf

$(BUILD_DIR)/profile.conf: Makefile
	mkdir -p $(BUILD_DIR)
	git -C $(AMIX_GATE) show $(AMIX_GATE_COMMIT):usr/src/uts/amiga/port/profiles/$(PROFILE).conf > $@.part
	mv $@.part $@

stage: build
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/etc/amix/kernel
	cp $(BUILD_DIR)/profile.conf $(STAGE_DIR)/etc/amix/kernel/profile.conf
	chmod 444 $(STAGE_DIR)/etc/amix/kernel/profile.conf
	$(manifest_files)

.PHONY: build stage
