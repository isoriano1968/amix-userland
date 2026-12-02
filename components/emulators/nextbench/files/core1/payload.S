/* payload.S -- the 68k payload (files/m68k, PAYLOAD = its payload.bin) in the program */
    .section .rodata
    .balign 4
    .global nb_payload, nb_payload_end
nb_payload:
    .incbin PAYLOAD
nb_payload_end:
