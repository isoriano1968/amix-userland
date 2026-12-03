# amix-tools: small AMIX helpers in /opt/amix/bin.
#   netget, netput  one file over TCP from/to the PC (tools/net, with
#                   netsend.py/netrecv.py on the PC side)
#   xrun            an X client on :0 with the server's authorization
#   xshot           a screenshot of :0 to the PC (xrun, xwd, netput)
#   dns-enable.sh   DNS lookups instead of /etc/hosts only (tools/dns-enable.sh)
COMPONENT_NAME    = amix-tools
COMPONENT_VERSION = 1

include ../../../make-rules/shared.mk

export PATH := $(AMIX_TOOLS):$(PATH)
NET    = ../../../tools/net
CFLAGS = -O2 $(AMIX_CPU_BASELINE) -fcommon -w -U__linux__ -Ulinux -D__amix__ -DSVR4

build:
	mkdir -p $(BUILD_DIR)
	sh -n files/xrun && sh -n files/xshot && sh -n ../../../tools/dns-enable.sh
	for p in netget netput; do \
		m68k-elf-gcc $(CFLAGS) -o $(BUILD_DIR)/$$p $(NET)/$$p.c -lsocket -lnsl && \
		m68k-elf-strip $(BUILD_DIR)/$$p && \
		../../../tools/amix-fix-needed $(BUILD_DIR)/$$p > /dev/null || exit 1; done

stage:
	rm -rf $(STAGE_DIR)
	mkdir -p $(STAGE_DIR)/opt/amix/bin
	cp $(BUILD_DIR)/netget $(BUILD_DIR)/netput files/xrun files/xshot ../../../tools/dns-enable.sh \
		$(STAGE_DIR)/opt/amix/bin/
	chmod 755 $(STAGE_DIR)/opt/amix/bin/*
	$(manifest_files)
	$(CPU_SCAN) $(STAGE_DIR)

.PHONY: build stage
