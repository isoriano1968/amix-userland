# mikmod 3.2.9 for AMIX: the MikMod player (curses interface, playlists),
# /usr/local/bin/mikmod, on the shared libmikmod.so.3 of audio/libmikmod and
# ncurses.  The library chooses the output: Paula itself (/dev/paula) when it
# is there, else /dev/audio; patches/0001 moves a module with more than four
# channels from Paula to the mixing driver.
#
# configure knows no AMIX host, so files/config.h is its result, written by
# hand, and the sources are compiled here: upstream's src/Makefile.am list,
# with its own fnmatch and getopt_long fallbacks (AMIX's libc has neither;
# snprintf, usleep and strcasecmp come from libamixc99).
COMPONENT_NAME    = mikmod
COMPONENT_VERSION = 3.2.9
COMPONENT_ARCHIVE = mikmod-$(COMPONENT_VERSION).tar.gz
COMPONENT_URL     = https://downloads.sourceforge.net/project/mikmod/mikmod/$(COMPONENT_VERSION)/$(COMPONENT_ARCHIVE)
COMPONENT_SHA256  = 214c10aa3019807a1eb26b2c709592f63dbcc00b72985aa86a4fb7ac3cd8b901
S                 = mikmod-$(COMPONENT_VERSION)

include ../../../make-rules/shared.mk
include ../../../make-rules/unpack.mk
include ../../../make-rules/shlib.mk

export PATH := $(AMIX_TOOLS):$(PATH)

AMIX_CPU ?= $(AMIX_CPU_BASELINE)
CFLAGS = -O2 $(AMIX_CPU) -fno-strict-aliasing -fcommon -U__linux__ -Ulinux -D__amix__ -DSVR4 -Dunix \
	-DHAVE_CONFIG_H -Ibuild -I$(S)/src `$(PKG_CONFIG) --cflags libmikmod ncurses`
LIBS = `$(PKG_CONFIG) --libs libmikmod ncurses`

SRCS = display marchive mikmod mlist mconfig mwindow mmenu mwidget mdialog mconfedit \
	mutilities mplayer mlistedit rcfile mfnmatch getopt_long

build: $(COMPONENT_ARCHIVE)
	$(unpack)
	cp files/config.h build/
	for f in $(SRCS); do \
		m68k-elf-gcc $(CFLAGS) -c $(S)/src/$$f.c -o build/$$f.o 2>> build/build.log || \
			{ tail -20 build/build.log; exit 1; }; done
	m68k-elf-gcc $(AMIX_CPU) -o build/mikmod $(foreach f,$(SRCS),build/$(f).o) $(LIBS) \
		2>> build/build.log || { tail -20 build/build.log; exit 1; }

# as upstream's make install: the program, its manual page and the
# system-wide mikmodrc (PACKAGE_DATA_DIR)
stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)$(PREFIX)/bin $(STAGE_DIR)$(PREFIX)/man/man1 $(STAGE_DIR)$(PREFIX)/share/mikmod
	cp build/mikmod $(STAGE_DIR)$(PREFIX)/bin/
	m68k-elf-strip $(STAGE_DIR)$(PREFIX)/bin/mikmod
	chmod 755 $(STAGE_DIR)$(PREFIX)/bin/mikmod
	cp $(S)/src/mikmod.1 $(STAGE_DIR)$(PREFIX)/man/man1/
	cp $(S)/mikmodrc $(STAGE_DIR)$(PREFIX)/share/mikmod/
	chmod 644 $(STAGE_DIR)$(PREFIX)/man/man1/mikmod.1 $(STAGE_DIR)$(PREFIX)/share/mikmod/mikmodrc
	$(stage_finish)
	$(manifest_files)
	$(CPU_SCAN) $(STAGE_DIR)

.PHONY: build stage
