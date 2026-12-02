#!/bin/sh
# build.sh OUT -- the nextbench payload: CoreMark 1.01 (pristine archive) as
# bare 68030 code at the NeXT's RAM base -> OUT/payload.bin
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:?OUT}
TGZ=${COREMARK_TGZ:?COREMARK_TGZ}
CFLAGS_68K=${CFLAGS_68K:--m68030 -O2}
GCC=${AMIX_TOOLS:-$HOME/opt/m68k-amix/bin}/m68k-elf-gcc
OBJCOPY=${AMIX_TOOLS:-$HOME/opt/m68k-amix/bin}/m68k-elf-objcopy
mkdir -p "$OUT"
echo "99c5a6d63af85a281b4e4d6ccb522c446653c435dfec9455ad73ef9e71f28bde  $TGZ" | sha256sum -c --quiet -
rm -rf "$OUT/coremark-1.01"
tar xzf "$TGZ" -C "$OUT"
CM=$OUT/coremark-1.01
SRCS="$CM/core_list_join.c $CM/core_main.c $CM/core_matrix.c $CM/core_state.c $CM/core_util.c"
# the 68040's MMU instructions only assemble for the 68040: their own object
$GCC -m68040 -c "$HERE/mmu040.S" -o "$OUT/mmu040.o"
$GCC $CFLAGS_68K -ffreestanding -fno-builtin -nostdlib -I"$HERE" -I"$CM" \
    -DFLAGS_STR="\"$CFLAGS_68K\"" -Wl,--no-warn-rwx-segments,-T,"$HERE/link.ld" \
    "$HERE/crt0.S" "$HERE/mmu030.S" "$OUT/mmu040.o" $SRCS "$HERE/core_portme.c" -lgcc -o "$OUT/payload.elf"
$OBJCOPY -O binary "$OUT/payload.elf" "$OUT/payload.bin"
ls -l "$OUT/payload.bin"
