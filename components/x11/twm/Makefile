# twm 6.3 (X11R6.3's "Tom's Window Manager") for AMIX: /usr/x11r6/bin/twm and
# its default configuration /usr/x11r6/lib/X11/twm/system.twmrc, from the
# pristine X11R6.3 xc-1 archive (the one x11/x11r6.3 builds from), only its
# programs/twm, on x11r6.3's shared client libraries.  dtlogin's TWM session
# (desktop/cde-dtlogin, Xsession.wm) runs it.
COMPONENT_NAME    = twm
COMPONENT_VERSION = 6.3
COMPONENT_ARCHIVE = xc-1.tar.gz
COMPONENT_URL     = https://www.x.org/archive/X11R6.3/tars/$(COMPONENT_ARCHIVE)
COMPONENT_SHA256  = a1324ca19ea7a46abacb5a1a72e14e944140e73449dc524403829a694ba370b8
PREFIX            = /usr/x11r6
S                 = xc
UNPACK_MEMBERS    = xc/programs/twm
TWMDIR            = $(PREFIX)/lib/X11/twm

include ../../../make-rules/shared.mk
include ../../../make-rules/unpack.mk
include ../../../make-rules/xtinherit.mk

export PATH := $(AMIX_TOOLS):$(PATH)
AMIX_CPU ?= $(AMIX_CPU_BASELINE)
T = $(S)/programs/twm
# K&R C of 1989: gnu89.  As R6.3's Imakefile: XkbClientDefines/Libs are empty without XKB in the
# clients; AMIX's libc has putenv
CFLAGS = -O2 $(AMIX_CPU) -std=gnu89 -fcommon -w -Wno-error=implicit-function-declaration \
	-Wno-error=int-conversion -Wno-error=incompatible-pointer-types -Wno-error=implicit-int \
	-U__linux__ -Ulinux -DSVR4 -DAMIX -D__amix__ -I$(T) -Ibuild \
	`$(PKG_CONFIG) --cflags xmu xt x11`
# xt.pc names -lXtInherit: the program's own (make-rules/xtinherit.mk)
LIBS = $(XTINHERIT_LIBS) `$(PKG_CONFIG) --libs xmu xt x11` -lsocket -lnsl
SRCS = add_window.c gc.c list.c twm.c menus.c events.c resize.c util.c version.c \
	iconmgr.c cursor.c icons.c session.c

build: $(COMPONENT_ARCHIVE)
	$(unpack)
	$(XTINHERIT_BUILD)
	# gram.y and lex.l with the host's yacc and lex, as the Imakefile's
	# YaccFile(gram, -d) and LexFile(lex)
	cd build && bison -y -d ../$(T)/gram.y -o gram.c
	cd build && flex -l -o lex.c ../$(T)/lex.l
	# deftwmrc.c: system.twmrc built in, by the Imakefile's own sed
	{ echo '/* generated from system.twmrc as the twm Imakefile does */'; \
	  echo 'char *defTwmrc[] = {'; \
	  sed -e '/^#/d' -e 's/"/\\"/g' -e 's/^/    "/' -e 's/$$/",/' $(T)/system.twmrc; \
	  echo '    (char *) 0 };'; } > build/deftwmrc.c
	m68k-elf-gcc $(CFLAGS) -DSYSTEM_INIT_FILE='"$(TWMDIR)/system.twmrc"' -c $(T)/parse.c -o build/parse.o
	m68k-elf-gcc $(CFLAGS) -o build/twm $(SRCS:%=$(T)/%) build/gram.c build/lex.c \
		build/deftwmrc.c build/parse.o $(LIBS) 2> build/build.log || { tail -30 build/build.log; exit 1; }
	m68k-elf-strip build/twm
	../../../tools/amix-fix-needed build/twm > /dev/null

stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)$(PREFIX)/bin $(STAGE_DIR)$(PREFIX)/man/man1 $(STAGE_DIR)$(TWMDIR)
	cp build/twm $(STAGE_DIR)$(PREFIX)/bin/
	cp $(T)/system.twmrc $(STAGE_DIR)$(TWMDIR)/
	sed -e 's/\\\*\[.*\]//' $(T)/twm.man > $(STAGE_DIR)$(PREFIX)/man/man1/twm.1
	chmod 755 $(STAGE_DIR)$(PREFIX)/bin/twm
	chmod 644 $(STAGE_DIR)$(TWMDIR)/system.twmrc $(STAGE_DIR)$(PREFIX)/man/man1/twm.1
	$(manifest_files)
	$(CPU_SCAN) $(STAGE_DIR)

.PHONY: build stage
