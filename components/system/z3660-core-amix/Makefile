# z3660-core-amix: the amix core, core 1's program on the Z3660 for AMIX
# (z3660ARM_Core_amix.bin in /root/z3660ARMCores): the GL server (Mesa 18.3
# softpipe), the H.264 player, zzcrypto's public-key jobs and core 1's own
# network, from amix-gate's firmware/core1 (cores/amix) at a pinned commit.
# Built from pristine archives: amix-gate, FFmpeg 4.4.8 (core1's
# configure-arm.sh), OpenSSL 3.5.4 (configure-openssl-arm.sh, its patch in
# the gate), the Z3660 firmware for the BSP and lwIP (make-rules/z3660.mk),
# Mesa 18.3's libOSMesa.a for the ARM from x11/mesa-183 (make arm).
# Test on the PC first: core1's tests/qemu (run.sh, sndorphan.py).
COMPONENT_NAME    = z3660-core-amix
COMPONENT_VERSION = 1.6
COMPONENT_ARCHIVE = ffmpeg-4.4.8.tar.xz
COMPONENT_URL     = https://ffmpeg.org/releases/$(COMPONENT_ARCHIVE)
COMPONENT_SHA256  = c73848c4ae283d9eaee7be3b276affbc3543380483555500d0dd2c9b7e1c39c3
GATE_COMMIT       = 89ff5b9ba61003dd7f76f7fc654906b9a17755c1
GATE_ARCHIVE      = amix-gate-$(GATE_COMMIT).tar.gz
GATE_URL          = https://github.com/isoriano1968/amix-gate/archive/$(GATE_COMMIT).tar.gz
GATE_SHA256       = 941be6c95d018b054b63279b70f90eaba4a613bc4e8ca626a720222c98ddf153
OSSL_ARCHIVE      = openssl-3.5.4.tar.gz
OSSL_URL          = https://github.com/openssl/openssl/releases/download/openssl-3.5.4/$(OSSL_ARCHIVE)
OSSL_SHA256       = 967311f84955316969bdb1d8d4b983718ef42338639c621ec4c34fddef355e99
CLEAN_FILES       = $(COMPONENT_ARCHIVE) $(GATE_ARCHIVE) $(OSSL_ARCHIVE)

include ../../../make-rules/shared.mk
include ../../../make-rules/z3660.mk

C1    = $(BUILD_DIR)/core1
MESA  = ../../x11/mesa-183/build/core1
LWIP  = $(Z3660)/z3660-firmware/Z-TURN/vitis_ide/design_1_wrapper/ps7_cortexa9_0/standalone_domain/bsp/ps7_cortexa9_0/libsrc/lwip213_v1_1/src/lwip-2.1.3/src
JOBS ?= 4
# the Arm GNU Toolchain, pinned (make-rules/z3660.mk: Debian's has no PRIu64 for FFmpeg)
C1ENV = PATH=$(ARM_GNU):$$PATH

$(GATE_ARCHIVE):
	curl -fL --retry 3 -o $@.part $(GATE_URL)
	echo "$(GATE_SHA256)  $@.part" | sha256sum -c -
	mv $@.part $@

$(OSSL_ARCHIVE):
	curl -fL --retry 3 -o $@.part $(OSSL_URL)
	echo "$(OSSL_SHA256)  $@.part" | sha256sum -c -
	mv $@.part $@

# the gate's core1 with FFmpeg unpacked in it, OpenSSL's archive in dl/
$(C1)/.unpacked: $(COMPONENT_ARCHIVE) $(GATE_ARCHIVE) $(OSSL_ARCHIVE)
	rm -rf $(C1)
	mkdir -p $(C1)
	tar xzf $(GATE_ARCHIVE) -C $(C1) --strip-components=5 \
		amix-gate-$(GATE_COMMIT)/usr/src/firmware/core1
	tar xJf $(COMPONENT_ARCHIVE) -C $(C1)
	mkdir -p $(C1)/dl
	cp $(OSSL_ARCHIVE) $(C1)/dl/
	touch $@

build: $(Z3660_TREE) $(ARM_GNU_TREE) $(C1)/.unpacked
	$(MAKE) -C ../../x11/mesa-183 arm ARM=$(ARM_GNU)
	mkdir -p $(C1)/build/arm $(C1)/src
	ln -sf $(abspath $(MESA))/build/arm/libOSMesa.a $(C1)/build/arm/libOSMesa.a
	ln -sfn $(abspath $(MESA))/src/mesa-18.3.6 $(C1)/src/mesa-18.3.6
	$(C1ENV) sh $(C1)/configure-arm.sh > $(BUILD_DIR)/ffmpeg-configure.log
	$(C1ENV) $(MAKE) -C $(C1)/build-arm -j$(JOBS) > $(BUILD_DIR)/ffmpeg-make.log
	$(C1ENV) sh $(C1)/configure-openssl-arm.sh > $(BUILD_DIR)/openssl-configure.log
	$(C1ENV) $(MAKE) -C $(C1)/openssl-3.5.4 -j$(JOBS) build_libs > $(BUILD_DIR)/openssl-make.log
	$(C1ENV) $(MAKE) -C $(C1)/cores/amix Z3660=$(Z3660) LWIP=$(LWIP)

stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/root/z3660ARMCores
	cp $(C1)/cores/amix/build/z3660ARM_Core_amix.bin $(STAGE_DIR)/root/z3660ARMCores/
	chmod 644 $(STAGE_DIR)/root/z3660ARMCores/z3660ARM_Core_amix.bin
	$(manifest_files)

# the image in qemu-system-arm (needs QEMU_SYSTEM_ARM or ~/opt/qemu): a
# sound-only session (the sound limit, the orphaned server's end), then an
# effect session (the Halloween spook and the Christmas demo, their times)
check:
	sh $(C1)/tests/qemu/run.sh $(C1)/cores/amix/build/amix.elf $(C1)/tests/qemu/sndorphan.py
	sh $(C1)/tests/qemu/run.sh $(C1)/cores/amix/build/amix.elf $(C1)/tests/qemu/effect.py

.PHONY: build stage check
