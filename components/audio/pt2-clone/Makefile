# 8bitbubsy's ProTracker 2.3D clone for AMIX, on SDL 2, the Z3660's HDMI and Paula.  Upstream's
# tree carries Windows and macOS binaries, so it is fetched, not kept here.
COMPONENT_NAME    = pt2-clone
COMPONENT_VERSION = 18954f2
COMPONENT_ARCHIVE = pt2-clone-18954f23c3d0ebd8583e61b65fe4507ae8aff4bd.tar.gz
COMPONENT_URL     = https://github.com/8bitbubsy/pt2-clone/archive/18954f23c3d0ebd8583e61b65fe4507ae8aff4bd.tar.gz
COMPONENT_SHA256  = da236c2ae600684351d86f186242e3b4eebf421badaaa68eee884efe7f523b23
CLEAN_FILES       = $(COMPONENT_ARCHIVE)

include ../../../make-rules/shared.mk
include ../../../make-rules/shmsys.mk

export PATH := $(AMIX_TOOLS):$(PATH)

SRC = $(BUILD_DIR)/pt2-clone-18954f23c3d0ebd8583e61b65fe4507ae8aff4bd
# the HDMI sound helper is library/sdl2's (its zzhdmi audio driver's)
ZZHDMI = ../../library/sdl2/amix/src/audio/zzhdmi

$(SRC)/amix/build.sh: $(COMPONENT_ARCHIVE)
	mkdir -p $(BUILD_DIR)
	tar xzf $(COMPONENT_ARCHIVE) -C $(BUILD_DIR)
	patch -s -p1 -d $(SRC) < patches/0001-amix.patch
	cp -R files/amix $(SRC)/amix

build: $(SRC)/amix/build.sh
	mkdir -p $(SRC)/amix/zzhdmi
	cp $(ZZHDMI)/zzhdmi_board.c $(ZZHDMI)/zzhdmi_board.h $(SRC)/amix/zzhdmi/
	$(SHMSYS_BUILD)
	cd $(SRC)/amix && AMIX_GATE=$(AMIX_GATE) SHM_LIBS=$(SHM_LIBS) \
		RTGDEV_CFLAGS="`$(PKG_CONFIG) --cflags rtgdev`" sh build.sh

# as on the box: the program in /opt/pt2, its launcher pt2 in /opt/amix/bin
stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/opt/pt2 $(STAGE_DIR)/opt/amix/bin
	cp $(SRC)/amix/pt2-clone $(STAGE_DIR)/opt/pt2/pt2-clone
	m68k-elf-strip $(STAGE_DIR)/opt/pt2/pt2-clone
	cp files/amix/pt2.sh $(STAGE_DIR)/opt/amix/bin/pt2
	chmod 755 $(STAGE_DIR)/opt/pt2/pt2-clone $(STAGE_DIR)/opt/amix/bin/pt2
	@$(manifest_files)

.PHONY: build stage
