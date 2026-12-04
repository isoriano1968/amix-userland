# The AMIX Christmas demo: every pixel is computed on the Z3660's core 1, by the
# amix core's effect ZFX_XMAS (amix-gate firmware/core1/zzgl/xmasfx.c, amix
# 1.6); the 060 hands it the logos, sends the time and the music's level each
# frame and mixes the music.  All of it is ours: the font and the shapes are
# made by xmasfx.c, the AMIX logo comes from doc/assets, the music is written
# by mkmod.py (our arrangement of two public-domain carols), the icons by
# mkassets.py.
#
#   make build stage    the program, xmas.mod, amix.tga and the CDE files
#   make host-shots     PC pictures: xmas.c with xmasfx.c itself (xmas_host.c),
#                       build/host/xmas-<n>.png at the seconds in SHOTS, at the
#                       music level LEVEL (0..1)
#   make extra-logo SRC=picture   logos/sun.tga for the tribute, a LOCAL file
#                       (not in git, not in the package): see README.md
COMPONENT_NAME    = xmas
COMPONENT_VERSION = 2

include ../../../make-rules/shared.mk

# amix-gate: AMIX_GATE (the Build tab's copy), else beside amix-userland:
# zzfx.h (the effect's number and its pictures' slots) and, for the PC,
# xmasfx.c; lib060's archives (mem* in longs, sin/cos without the
# instructions the 060 traps on, for the mixing) built in their component,
# not put in the sysroot, as demos/amixintro takes them
GATE = $(AMIX_GATE)/usr/src/firmware/core1
L060 = ../../library/lib060
X    = $(AMIX_SYSROOT)/usr/x11r6
CC   = $(AMIX_TOOLS)/m68k-elf-gcc
CFLAGS = -O2 -DNDEBUG -m68060 -ffast-math -fno-strict-aliasing -fcommon -w -U__linux__ -Ulinux \
	-D__amix__ -DSVR4 -fno-builtin-sin -fno-builtin-cos -fno-builtin-tan -fno-builtin-fmod \
	-fno-builtin-sinf -fno-builtin-cosf -I$(GATE)/zzgl -I$(AMIX_SYSROOT)/usr/local/include \
	-I$(GATE)/compat/amix -I$(GATE)/cores/h264bench -I$(X)/include
DT   = $(STAGE_DIR)/etc/dt/appconfig-hw/z3660-core1

# libmikmod with its HDMI and Paula drivers comes from the sysroot: audio/libmikmod's
# sysroot-install; libzzgl (zzgl_effect_run, zzgl_effect_image) x11/mesa-183's
build:
	mkdir -p $(BUILD_DIR)
	$(MAKE) -C $(L060) all
	$(CC) $(CFLAGS) `$(PKG_CONFIG) --cflags libmikmod` -c xmas.c -o $(BUILD_DIR)/xmas.o
	$(CC) -m68060 -Wl,--allow-multiple-definition -o $(BUILD_DIR)/xmas $(BUILD_DIR)/xmas.o \
		`$(PKG_CONFIG) --libs libmikmod zzgl x11` -lsocket -lnsl -L$(L060) -lm060 -lc060 -lm
	python3 -I mkmod.py $(BUILD_DIR)/xmas.mod
	python3 -I mkassets.py logo ../../../doc/assets/amix-logo.png $(BUILD_DIR)/amix.tga

# the stage: /opt/xmas (program, launcher, music, logo; logos/ for the
# optional local logo is made by the local step) and the CDE control in the
# hardware root, shown only with the board (Xsession.d/0013.amix-hw)
stage: build
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/opt/xmas $(DT)/types/C $(DT)/icons/C $(DT)/appmanager/C/Desktop_Apps
	cp $(BUILD_DIR)/xmas xmas.sh $(STAGE_DIR)/opt/xmas/
	$(AMIX_TOOLS)/m68k-elf-strip $(STAGE_DIR)/opt/xmas/xmas
	cp $(BUILD_DIR)/xmas.mod $(BUILD_DIR)/amix.tga $(STAGE_DIR)/opt/xmas/
	cp files/xmas.dt files/xmas.fp $(DT)/types/C/
	python3 -I mkassets.py icons $(DT)/icons/C
	: > $(DT)/appmanager/C/Desktop_Apps/Xmas
	chmod 755 $(STAGE_DIR)/opt/xmas/xmas $(STAGE_DIR)/opt/xmas/xmas.sh $(DT)/appmanager/C/Desktop_Apps/Xmas
	chmod 644 $(STAGE_DIR)/opt/xmas/xmas.mod $(STAGE_DIR)/opt/xmas/amix.tga $(DT)/types/C/* $(DT)/icons/C/*
	chmod -R go-w,a+rX $(STAGE_DIR)
	@$(manifest_files)

# the PC: core 1's own effect code (xmasfx.c, built here without NEON: the
# same arithmetic, the same pixels), frames to PNG
SHOTS ?= 6,13,30,50
LEVEL ?= 0
HOST  = $(BUILD_DIR)/host
host-shots:
	mkdir -p $(HOST)/logos
	cc -O2 -DXMAS_HOST -I$(GATE)/zzgl xmas.c xmas_host.c $(GATE)/zzgl/xmasfx.c -o $(HOST)/xmas-host -lm
	python3 -I mkassets.py logo ../../../doc/assets/amix-logo.png $(HOST)/amix.tga
	[ -z "$(EXTRA_LOGO)" ] || cp "$(EXTRA_LOGO)" $(HOST)/logos/sun.tga
	cd $(HOST) && XMAS_SHOTS=$(SHOTS) XMAS_LEVEL=$(LEVEL) XMAS_565=1 ./xmas-host
	cd $(HOST) && for f in xmas-*.ppm; do python3 -I -c 'import sys; from PIL import Image; \
		Image.open(sys.argv[1]).save(sys.argv[1][:-4] + ".png")' $$f && rm $$f; done
	ls -l $(HOST)/*.png

# the tribute's optional logo, kept out of git and out of the package
extra-logo:
	@[ -n "$(SRC)" ] || { echo "make extra-logo SRC=picture [OUT=file.tga]"; exit 2; }
	python3 -I mkassets.py extra "$(SRC)" $${OUT:-sun.tga}

.PHONY: build stage host-shots extra-logo
