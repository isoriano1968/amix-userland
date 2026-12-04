#!/bin/sh
# xmas.sh -- the AMIX Christmas demo, its GL on the Z3660's core 1; /opt/xmas
PATH=/usr/local/bin:$PATH; export PATH
C=/root/z3660ARMCores
if /opt/amix/bin/ztop | grep "ARM core 1" | grep -v " gpu," | grep -v " amix," >/dev/null; then
	$C/armbench -reload $C/z3660ARM_Core_amix.bin || exit 1
fi
cd /opt/xmas
exec ./xmas xmas.mod
