# Xamix, the AMIX X server (X11R6.3, DDX hw/amix): one server for every
# graphics card, the cards are drivers in it (z3660 for the Z3660 RTG, zz9000
# for the MNT ZZ9000, cirrus for the Picasso II).  Built from x11/x11r6.3's
# tree (pristine xc-1/2/3 + its port patch, which holds the RTG fork's
# patches) and the local patches.  Was x11/xzz9000 with the binary Xzz9000
# until 2026-11-16.
# 2.1: the tree from the pristine archives only (no hand-made port tree).
# 2: card z3660 (/dev/z3660rtg), depths from RTGIOC_GETCAPS, -device.
# src, disk and sysroot-mirror hold AMIX material: links into private/, git ignores them.
COMPONENT_NAME    = xserver-amix
COMPONENT_VERSION = 2.1

include ../../../make-rules/shared.mk

XS    = src/xc/programs/Xserver
GCC27_TOOLS ?= $(HOME)/opt/amix-cross/bin
STRIP = $(GCC27_TOOLS)/m68k-cbm-sysv4-strip
X11   = $(STAGE_DIR)/usr/x11r6

# RandR's DIX and headers, pristine from x.org (SOURCES.sha256); the X11R6.3
# archives come with x11/x11r6.3's install.sh, into the same distfiles/
DISTFILES = $(CURDIR)/distfiles
RANDR_FILES = $(DISTFILES)/randrproto-1.1.2.tar.bz2 $(DISTFILES)/xorg-server-1.0.2.tar.bz2
$(DISTFILES)/randrproto-1.1.2.tar.bz2:
	mkdir -p $(DISTFILES)
	curl -fL --retry 3 -o $@.part https://www.x.org/releases/individual/proto/randrproto-1.1.2.tar.bz2
	mv $@.part $@
$(DISTFILES)/xorg-server-1.0.2.tar.bz2:
	mkdir -p $(DISTFILES)
	curl -fL --retry 3 -o $@.part https://www.x.org/releases/individual/xserver/xorg-server-1.0.2.tar.bz2
	mv $@.part $@

build: $(XS)/Xamix

# the server, the X link, rgb.txt (the colour names, UseRgbTxt), the SECURITY extension's policy (the server reads
# /usr/x11r6/lib/X11/xserver/SecurityPolicy at start and complains without
# it) and the server's manual page (Xserver(1): the DIX
# options).  hw/amix/Xamix.man is not installed: it is still Xsun's page with
# the name replaced (Sun frame buffers, none of -card, -mode, -rtgdepth).
# The dtlogin wrapper Xamix-dt is CDE's (desktop/cde files/dtlogin).
stage: $(XS)/Xamix
	rm -rf $(STAGE_DIR)
	mkdir -p $(X11)/bin $(X11)/man/man1 $(X11)/lib/X11/xserver
	$(STRIP) -o $(X11)/bin/Xamix $(XS)/Xamix
	chmod 755 $(X11)/bin/Xamix
	ln -s Xamix $(X11)/bin/X
	cp src/xc/programs/rgb/rgb.txt $(X11)/lib/X11/rgb.txt
	chmod 644 $(X11)/lib/X11/rgb.txt
	cp $(XS)/Xserver.man $(X11)/man/man1/Xserver.1
	chmod 644 $(X11)/man/man1/Xserver.1
	cp $(XS)/Xext/SecurityPolicy $(X11)/lib/X11/xserver/SecurityPolicy
	chmod 644 $(X11)/lib/X11/xserver/SecurityPolicy
	chmod -R go-w,a+rX $(STAGE_DIR)
	@$(manifest_files)
	@test "`cd $(STAGE_DIR) && find . -type f -o -type l | wc -l`" = "`grep -c '^file ' xserver-amix.manifest`" || \
		{ echo "the stage and xserver-amix.manifest list different files"; exit 1; }
	tar --format=ustar --numeric-owner --owner=0 --group=0 --mode=go-w -C $(STAGE_DIR) \
		-cf build/$(COMPONENT_NAME)-amix.tar usr

$(XS)/Xamix: $(RANDR_FILES)
	GCC27_TOOLS=$(GCC27_TOOLS) DISTFILES=$(DISTFILES) sh build.sh

.PHONY: build stage
