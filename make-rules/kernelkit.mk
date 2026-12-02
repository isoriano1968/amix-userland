# Kernel driver kits as AMIX packages (driver/<id>): one amix-gate kit,
# made by its make-kit-040.sh from amix-gate at AMIX_GATE_COMMIT (git
# archive of that commit: never the working tree), installed as
# /usr/lib/amix/kits/040/<id>/ for amix-kernel-relink (amix-gate
# port/tools), which links the machine profile's kits into
# /stand/unix.new.  The Makefile sets COMPONENT_NAME, COMPONENT_VERSION
# (the kit's version), KIT_ID, KIT_SCRIPT (under usr/src/uts/amiga),
# KIT_ARGS, AMIX_GATE_COMMIT, includes shared.mk and then this.
#
#   make build   the kit in build/kit (KIT.sha256 checked)
#   make stage   build/stage/usr/lib/amix/kits/040/<id>/
#
# A kit whose KIT.info has commodore= (objects made from Commodore's
# usr/sys: zz9000-z3660's font, audio) is refused: those are made on the
# user's host and never packaged.  Build needs the AMIX cross tools
# (m68k-cbm-sysv4-*, developer/gcc-27), m68k ELF binutils, python3, patch,
# and KIT_AMIX_ROOT: an AMIX tree with usr/sys (headers only).
KIT_AMIX_ROOT ?= /opt/m68k-amix-sysroot
KIT_PATH      ?= /opt/amix-cross/bin:$(HOME)/opt/amix-cross/bin:$(HOME)/opt/m68k-cross/bin:$(AMIX_TOOLS)
KIT_DIR        = /usr/lib/amix/kits/040/$(KIT_ID)

build: $(BUILD_DIR)/kit/KIT.sha256

$(BUILD_DIR)/kit/KIT.sha256: Makefile
	rm -rf $(BUILD_DIR)/gate $(BUILD_DIR)/kit
	mkdir -p $(BUILD_DIR)/gate
	git -C $(AMIX_GATE) archive $(AMIX_GATE_COMMIT) usr/src/uts/amiga | tar -x -C $(BUILD_DIR)/gate
	PATH=$(KIT_PATH):$$PATH AMIX_ROOT=$(KIT_AMIX_ROOT) TMPDIR=$(BUILD_DIR) \
		sh $(BUILD_DIR)/gate/usr/src/uts/amiga/$(KIT_SCRIPT) $(KIT_ARGS) $(BUILD_DIR)/kit
	test "`sed -n 's/^id=//p' $(BUILD_DIR)/kit/KIT.info`" = $(KIT_ID)
	test "`sed -n 's/^version=//p' $(BUILD_DIR)/kit/KIT.info`" = $(COMPONENT_VERSION)
	! grep -q '^commodore=' $(BUILD_DIR)/kit/KIT.info
	cd $(BUILD_DIR)/kit && sha256sum -c --quiet KIT.sha256
	rm -rf $(BUILD_DIR)/gate

stage: build
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)$(KIT_DIR)
	cp $(BUILD_DIR)/kit/* $(STAGE_DIR)$(KIT_DIR)/
	chmod 444 $(STAGE_DIR)$(KIT_DIR)/*
	$(manifest_files)
	awk '$$1 == "file" { print $$2 }' *.manifest | sed 's|.*/||' | sort > $(BUILD_DIR)/m.lst
	ls $(STAGE_DIR)$(KIT_DIR) | sort | cmp -s - $(BUILD_DIR)/m.lst || \
		{ echo "manifest: the kit's files are not the manifest's"; exit 1; }

.PHONY: build stage
