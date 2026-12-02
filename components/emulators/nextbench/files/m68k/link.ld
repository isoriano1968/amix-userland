/* nextbench payload: linked at the NeXT's RAM base, below the parameters,
   the report and the stack at the top of the 16 MB (nb.h) */
SECTIONS
{
    . = 0x04000000;
    .text : { *(.text.start) *(.text) *(.text.*) *(.rodata) *(.rodata.*) }
    .data : { *(.data) *(.data.*) }
    __bss_start = .;
    .bss : { *(.bss) *(.bss.*) *(COMMON) }
    _end = .;
    ASSERT(_end <= 0x04800000, "nextbench payload too big")
}
