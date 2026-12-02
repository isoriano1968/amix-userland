| mmu040.S -- the 68040 MMU on (see core_portme.c), assembled for the 68040
| 68040: URP = SRP = 4(sp), TC = 8(sp); transparent translation off
    .globl  nb_mmu040_on
nb_mmu040_on:
    moveq   #0,%d0
    movec   %d0,%itt0
    movec   %d0,%itt1
    movec   %d0,%dtt0
    movec   %d0,%dtt1
    move.l  4(%sp),%d0
    movec   %d0,%urp
    movec   %d0,%srp
    pflusha
    move.l  8(%sp),%d0
    movec   %d0,%tc
    rts
