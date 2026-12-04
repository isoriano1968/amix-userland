#!/bin/sh
# xmas.sh -- the AMIX Christmas demo, every pixel on the Z3660's core 1; /opt/xmas
# The picture is the amix core's effect ZFX_XMAS (amix 1.6 and later):
# another core, or an older amix, is replaced by the installed amix image.
PATH=/usr/local/bin:$PATH; export PATH
C=/root/z3660ARMCores
core=`/opt/amix/bin/ztop | grep "ARM core 1"`
case "$core" in
*" amix,"*", v1."[0-5][\ .]*)	reload=yes ;;	# amix before 1.6
*" amix,"*", v"*)		reload=no ;;
*)				reload=yes ;;	# another core, or amix before versions
esac
if [ $reload = yes ]; then
	$C/armbench -reload $C/z3660ARM_Core_amix.bin || exit 1
fi
cd /opt/xmas
exec ./xmas xmas.mod
