| crt0.S -- the nextbench payload's start (nb.h): every vector but reset
| points at entry + 4, the error stop.
#include "nbpayload.h"
    .section .text.start,"ax"
    .globl  _start
_start:
    bra.w   start
| any exception: its vector offset (the frame's format word) and the 'X' mark
error:
    move.w  6(%sp),%d0
    and.l   #0xfff,%d0
    move.l  %d0,NB_IO_ARG
    move.l  #NB_MARK_X,NB_IO_MARK
1:  bra.s   1b
start:
    lea     NB_STACK,%sp
    lea     __bss_start,%a0
    lea     _end,%a1
2:  cmp.l   %a1,%a0
    bcc.s   3f
    clr.b   (%a0)+
    bra.s   2b
3:  jsr     nb_mmu_setup            | the MMU on if the parameters ask for it
    jsr     main
    move.l  #NB_MARK_D,NB_IO_MARK   | done: the report is complete
4:  bra.s   4b
