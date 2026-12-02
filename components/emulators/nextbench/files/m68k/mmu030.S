| mmu030.S -- the 68030 MMU on (see core_portme.c), assembled for the 68030
| 68030: CRP from (4(sp)), TC from 8(sp); transparent translation off
    .globl  nb_mmu030_on
nb_mmu030_on:
    move.l  4(%sp),%a0
    clr.l   -(%sp)
    pmove   (%sp),%tt0
    pmove   (%sp),%tt1
    addq.l  #4,%sp
    pflusha
    pmove   (%a0),%crp
    pmove   8(%sp),%tc
    rts

