# The LamerCube intros for AMIX: oldskool cube, starfield, copper and
# scroller, music by the mikmod player (audio/mikmod) when the module is there.
#   LamerCubeAMIX     OpenGL and GLUT: Mesa 18's libGL (x11/mesa-183, on the
#                     Z3660's core 1 when it runs, else softpipe on the 060),
#                     library/glu and library/freeglut, all shared
#   LameCubeAMIGA42   TinyGL 0.4.1 with its GLUT subset (library/tinygl, a
#                     source-only component), compiled into the program;
#                     MIT-SHM through the shared libXext and AMIX libc.a's
#                     shmsys.o (make-rules/shmsys.mk: libc.so.1 exports no
#                     shmget/shmat); soft3D on the Z3660's ARM when the
#                     board is there
# Both link lib060's archives (library/lib060, built in its component, not
# put in the sysroot): sin/cos/fmod without the instructions the 060 traps
# on, mem* in longs.  That and TinyGL's soft3D path (move16) make the
# programs 68060 only: -m68060, as demos/lamerintro.
#
#   make build stage    the programs and launchers in build/stage
#   LameCubeSUN       LameCubeAMIGA42 with a bouncing Sun logo; the logo is
#                     Sun's and not in the package: the program reads it at
#                     start from /opt/lamercubeamix/logos/sun.tga (copied by
#                     hand), else it shows our own SUN lettering
#   make host           PC preview of LamerCubeAMIX (system GL/GLUT)
#   make assets         regenerate font.h/logo.h (mkassets.py)
#
# The modules (paranoimia.mod, the default of both programs in
# /opt/lamercubeamix) are third-party and not in the package: without one the
# programs say "no module ..., no music" and run silent.
COMPONENT_NAME    = amixintro
COMPONENT_VERSION = 2

include ../../../make-rules/shared.mk
include ../../../make-rules/shmsys.mk

export PATH := $(AMIX_TOOLS):$(PATH)

CC     = m68k-elf-gcc
TINYGL = ../../library/tinygl
LIB060 = ../../library/lib060

# lib060's routines are called, not inlined
M060_CFLAGS = -fno-builtin-sin -fno-builtin-cos -fno-builtin-tan -fno-builtin-fmod \
	-fno-builtin-sinf -fno-builtin-cosf -fno-builtin-tanf -fno-builtin-fmodf
CFLAGS = -O2 -m68060 -ffast-math -fno-strict-aliasing -fcommon -U__linux__ -Ulinux -D__amix__ -DSVR4 \
	$(M060_CFLAGS) -idirafter $(AMIX_SYSROOT)/usr/local/include
L060   = -L$(LIB060) -lm060 -lc060

# TinyGL as library/tinygl's Makefiles build it (src/Makefile with
# TINYGL_USE_GLX, glut/Makefile), its headers before any other GL/
TGL_SRCS  = api list vertex init matrix texture zsoft3d zs3dx misc clear light clip select get \
	error zbuffer zline zdither ztriangle zmath image_util oscontext msghandling arrays specbuf \
	memory glx
TGL_OBJS  = $(foreach f,$(TGL_SRCS),$(BUILD_DIR)/tinygl/$(f).o) $(BUILD_DIR)/tinygl/glut.o
TGL_FLAGS = -w -Wno-error=implicit-function-declaration -Wno-error=int-conversion \
	-Wno-error=incompatible-pointer-types -I$(TINYGL)/include -DM_PI=3.14159265358979323846 `$(PKG_CONFIG) --cflags xext x11`
TGL_LIBS  = `$(PKG_CONFIG) --libs xext x11` -L$(SHM_LIBS) -lshmsys

PROGRAMS = LamerCubeAMIX LameCubeAMIGA42 LameCubeSUN

build:
	rm -rf $(BUILD_DIR)
	mkdir -p $(BUILD_DIR)/tinygl
	$(MAKE) -C $(LIB060) all
	$(SHMSYS_BUILD)
	$(CC) $(CFLAGS) `$(PKG_CONFIG) --cflags glut` -o $(BUILD_DIR)/LamerCubeAMIX LamerCubeAMIX.c \
		`$(PKG_CONFIG) --libs glut` $(L060) -lm
	for f in $(TGL_SRCS); do \
		$(CC) $(CFLAGS) $(TGL_FLAGS) -c $(TINYGL)/src/$$f.c -o $(BUILD_DIR)/tinygl/$$f.o || exit 1; done
	$(CC) $(CFLAGS) $(TGL_FLAGS) -c $(TINYGL)/glut/glut.c -o $(BUILD_DIR)/tinygl/glut.o
	$(CC) $(CFLAGS) $(TGL_FLAGS) -o $(BUILD_DIR)/LameCubeAMIGA42 LameCubeAMIGA42.c $(TGL_OBJS) \
		$(TGL_LIBS) $(L060) -lm
	$(CC) $(CFLAGS) $(TGL_FLAGS) -o $(BUILD_DIR)/LameCubeSUN LameCubeSUN.c $(TGL_OBJS) \
		$(TGL_LIBS) $(L060) -lm

# as on the box: the programs in /opt/lamercubeamix, the launchers in
# /opt/amix/bin (the modules go beside the programs, they are not part of it)
stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/opt/lamercubeamix $(STAGE_DIR)/opt/amix/bin
	cp $(foreach p,$(PROGRAMS),$(BUILD_DIR)/$(p)) $(STAGE_DIR)/opt/lamercubeamix/
	m68k-elf-strip $(foreach p,$(PROGRAMS),$(STAGE_DIR)/opt/lamercubeamix/$(p))
	cp lamercubeamix.sh $(STAGE_DIR)/opt/amix/bin/lamercubeamix
	cp lamecubeamiga42.sh $(STAGE_DIR)/opt/amix/bin/lamecubeamiga42
	cp lamecubesun.sh $(STAGE_DIR)/opt/amix/bin/lamecubesun
	chmod 755 $(STAGE_DIR)/opt/lamercubeamix/* $(STAGE_DIR)/opt/amix/bin/*
	chmod -R go-w $(STAGE_DIR)
	tar --format=ustar --numeric-owner --owner=0 --group=0 --mode=go-w -C $(STAGE_DIR) \
		-cf $(BUILD_DIR)/$(COMPONENT_NAME)-amix.tar opt
	$(manifest_files)
	$(CPU_SCAN) -a 060 -r "lib060 and TinyGL's soft3D path (move16) are 68060 code" $(STAGE_DIR)

host: LamerCubeAMIX.c font.h logo.h
	gcc -O2 -Wall -o LamerCubeAMIX-host LamerCubeAMIX.c -lglut -lGLU -lGL -lm

host42: LameCubeAMIGA42.c font.h logo.h
	gcc -O2 -Wall -I$(TINYGL)/include -o LameCubeAMIGA42-host LameCubeAMIGA42.c

assets:
	python3 -I mkassets.py

.PHONY: build stage host host42 assets
