# GNU coreutils 9.12 for AMIX, in /usr/gnu/bin: ls, cp, mv, df, sort... beside
# AMIX's own in /usr/bin.
COMPONENT_NAME    = coreutils
COMPONENT_VERSION = 9.12
COMPONENT_ARCHIVE = coreutils-$(COMPONENT_VERSION).tar.xz
COMPONENT_URL     = https://ftp.gnu.org/gnu/coreutils/$(COMPONENT_ARCHIVE)
COMPONENT_SHA256  = a480198559733e9b3da999e90543ac6f888a2caa544d8d664c5a1f17e528e210
CLEAN_FILES       = coreutils-$(COMPONENT_VERSION) $(COMPONENT_ARCHIVE)
# every program upstream installs by default, but stdbuf: it works by
# LD_PRELOAD of its libstdbuf.so and a constructor in it, which AMIX's ld.so.1
# (SVR4.0) and our shared libraries (tools/amix-mkshlib) do not give.
# install is staged as ginstall (GNU's name for it on systems with their
# own install): AMIX's SVR4 /usr/sbin/install takes other options, and
# /usr/gnu/bin comes first in bash's PATH.
PROGS             = $(addprefix src/, \
	[ b2sum base32 base64 basename basenc cat chgrp chmod chown chroot cksum \
	comm cp csplit cut date dd df dir dircolors dirname du echo env expand \
	expr factor false fmt fold ginstall groups head id join link ln logname ls \
	md5sum mkdir mkfifo mknod mktemp mv nice nl nohup nproc numfmt od paste \
	pathchk pinky pr printenv printf ptx pwd readlink realpath rm rmdir seq \
	sha1sum sha224sum sha256sum sha384sum sha512sum shred shuf sleep sort split \
	stat stty sum sync tac tail tee test timeout touch tr true truncate tsort \
	tty uname unexpand uniq unlink users vdir wc who whoami yes)
EXTRA_CONF        = --disable-acl --disable-xattr --disable-libcap --disable-libsmack \
	--without-selinux --without-openssl --without-libgmp --disable-threads
# C11 as for the other GNU tools: in C23 AMIX's K&R declarations, such as
# gethostbyname() in <netdb.h>, would mean "no arguments".
# getservbyname is in AMIX's libsocket, which needs libnsl but does not say
# so (no NEEDED): only who and pinky (getaddrinfo) link them.
EXTRA_ENV         = ac_cv_prog_cc_c23=no ac_cv_search_getservbyname='-lsocket -lnsl'
# the programs only, not gnulib-tests (make check's, which do not run here)
MAKE_TARGET       = SUBDIRS=.
include ../gnu.mk
