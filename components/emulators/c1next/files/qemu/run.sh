#!/bin/sh
# run.sh -- the REAL core 1 image (next.elf) in qemu-system-arm's Zynq-7000
# (Cortex-A9, MMU, GIC, private timer), its 1 GB of DDR a shared file, and
# fakenext.py as the 68k and core 0: what the board does, on the PC.
# (uae4arm's files/qemu/run.sh, for c1next.)
#
#   files/qemu/run.sh [-gdb] [-elf ELF] fakenext-options...     (see fakenext.py)
#
# -gdb: a gdb stub on :12345 (arm-none-eabi-gdb next.elf, target remote :12345)
here=$(cd "$(dirname "$0")" && pwd)
top=$here/../..
QEMU=${QEMU_SYSTEM_ARM:-$(command -v qemu-system-arm || echo "$HOME/opt/qemu/usr/bin/qemu-system-arm")}
elf=$top/build/core1/next.elf
ddr=${TMPDIR:-/tmp}/zynq-c1next.$$
[ -d /dev/shm ] && ddr=/dev/shm/zynq-c1next.$$
gdb=
while :; do
	case $1 in
	-gdb) gdb="-gdb tcp::12345"; shift ;;
	-elf) elf=$2; shift 2 ;;
	*) break ;;
	esac
done
rm -f "$ddr"
# shellcheck disable=SC2086
"$QEMU" -M xilinx-zynq-a9 -m 1G -nographic -monitor none -serial null $gdb \
    -object memory-backend-file,id=ddr,size=1G,mem-path="$ddr",share=on -machine memory-backend=ddr \
    -device loader,file="$elf",cpu-num=0 &
q=$!
trap 'kill $q 2>/dev/null; rm -f "$ddr"' EXIT INT TERM
while [ ! -s "$ddr" ]; do sleep 0.2; done
python3 -I "$here/fakenext.py" "$ddr" "$@"
