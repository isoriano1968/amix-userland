#!/usr/bin/env python3
"""fakearmbench.py -- armbench's side of a nextbench job against the REAL core 1
image in qemu-system-arm -M xilinx-zynq-a9 (run.sh): the parameters at
HB_DATA_OFF, the job posted in the control block as armbench posts it, the
results read back; then a reload of the same image, as armbench -reload.

  fakearmbench.py DDR_FILE IMAGE.bin PAR...
"""
import mmap
import struct
import sys
import time

RTG = 0x18000000
CTL = RTG + 0x07AFF000          # HB_CTL_OFF
DATA = RTG + 0x06800000         # HB_DATA_OFF (board offset 0x06800000)
(W_MAGIC, W_STATE, W_SEQ, W_DATA_OFF, W_DATA_SIZE, W_FLAGS, W_FRAMES, W_WIDTH, W_HEIGHT,
 W_TICKS_LO, W_TICKS_HI, W_MAX_TICKS, W_CHECKSUM, W_ERRORS, W_ERRCODE, W_CPU_HZ, W_TICK_HZ,
 W_HEARTBEAT, W_PROGRESS, W_NOW, W_FAULT, W_FAULT_ADDR, W_FAULT_PC, W_LOAD, W_STAGE) = range(25)
READY = 0x48425244
IDLE, POSTED, RUNNING, DONE, ERROR, RELOAD = range(6)


def main():
    ddr, image, pars = sys.argv[1], sys.argv[2], sys.argv[3:]
    f = open(ddr, 'r+b')
    m = mmap.mmap(f.fileno(), 0)

    def get(w): return struct.unpack_from('>L', m, CTL + 4 * w)[0]
    def put(w, v): struct.pack_into('>L', m, CTL + 4 * w, v & 0xFFFFFFFF)

    def wait_ready(what):
        t0 = time.time()
        while get(W_MAGIC) != READY:
            if get(W_FAULT):
                sys.exit('fakearmbench: FAULT %d pc %08x addr %08x' % (get(W_FAULT), get(W_FAULT_PC), get(W_FAULT_ADDR)))
            if time.time() - t0 > 60:
                sys.exit('fakearmbench: %s: not ready (stage %d)' % (what, get(W_STAGE)))
            time.sleep(0.2)
        print('fakearmbench: %s: ready, ARM %d MHz, timer %d Hz' % (what, get(W_CPU_HZ) // 1000000, get(W_TICK_HZ)))

    wait_ready('start')
    for p in pars:
        d = open(p, 'rb').read()
        m[DATA:DATA + len(d)] = d
        put(W_DATA_OFF, 0x06800000)
        put(W_DATA_SIZE, len(d))
        put(W_FLAGS, 0)
        put(W_SEQ, get(W_SEQ) + 1)
        put(W_STATE, POSTED)
        t0 = time.time()
        while get(W_STATE) not in (DONE, ERROR):
            if get(W_FAULT):
                sys.exit('fakearmbench: FAULT %d pc %08x addr %08x' % (get(W_FAULT), get(W_FAULT_PC), get(W_FAULT_ADDR)))
            if time.time() - t0 > 900:
                sys.exit('fakearmbench: no result (state %d, heartbeat %d)' % (get(W_STATE), get(W_HEARTBEAT)))
            time.sleep(0.5)
        w = [get(i) for i in range(40)]
        ticks = w[W_TICKS_HI] << 32 | w[W_TICKS_LO]
        s = ticks / w[W_TICK_HZ] if w[W_TICK_HZ] else 0
        insns = w[33] << 32 | w[32]
        cyc = w[35] << 32 | w[34]
        print('%s: %s crc %04x errors %d code %d: %d insns %d cycles in %.3f s (qemu time) = %.2f MIPS'
              % (p, 'DONE' if w[W_STATE] == DONE else 'ERROR', w[W_CHECKSUM], w[W_ERRORS], w[W_ERRCODE] - (1 << 32 if w[W_ERRCODE] >> 31 else 0),
                 insns, cyc, s, insns / s / 1e6 if s else 0))
    # -reload with the same image
    d = open(image, 'rb').read()
    m[DATA:DATA + len(d)] = d
    put(W_DATA_OFF, 0x06800000)
    put(W_DATA_SIZE, len(d))
    put(W_FLAGS, struct.unpack_from('<L', d, 4)[0])
    put(W_STATE, RELOAD)
    t0 = time.time()
    while get(W_MAGIC) == READY and time.time() - t0 < 10:
        time.sleep(0.05)
    wait_ready('reload')


main()
