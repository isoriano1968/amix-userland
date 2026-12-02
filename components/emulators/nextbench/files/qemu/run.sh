#!/bin/sh
# run.sh -- the REAL core 1 image (build/core1/nextbench.elf) in qemu-system-arm's
# Zynq-7000 (Cortex-A9, MMU), its 1 GB of DDR a shared file, and
# fakearmbench.py as armbench: the harness, the job and -reload on the PC
# (as emulators/uae4arm/files/qemu/run.sh).  Times are qemu's, not the board's.
#
#   files/qemu/run.sh PAR...      (build/par/*.par)
here=$(cd "$(dirname "$0")" && pwd)
top=$here/../..
QEMU=${QEMU_SYSTEM_ARM:-$HOME/opt/qemu/usr/bin/qemu-system-arm}
ddr=/dev/shm/zynq-nb.$$
"$QEMU" -M xilinx-zynq-a9 -m 1G -nographic -monitor none -serial null \
    -object memory-backend-file,id=ddr,size=1G,mem-path="$ddr",share=on -machine memory-backend=ddr \
    -device loader,file="$top/build/core1/nextbench.elf",cpu-num=0 &
q=$!
trap 'kill $q 2>/dev/null; rm -f "$ddr"' EXIT INT TERM
while [ ! -s "$ddr" ]; do sleep 0.2; done
python3 -I "$here/fakearmbench.py" "$ddr" "$top/build/core1/z3660ARM_Core_nextbench.bin" "$@"
