#!/usr/bin/env python3
"""fakenext.py -- the 68k's side of c1next and core 0's part, against the REAL
core 1 image (build/core1/next.elf) running in qemu-system-arm -M
xilinx-zynq-a9, whose DDR is a shared file (run.sh): the same files, config
text and commands as c1next, at the same board offsets, big-endian as the 060
writes them; and what core 0's firmware does for core 1: the loader block's
features, the overlay flips, and the block files (c1bk.h) for "SD:/" and
"AMIX:/" names, both served here from the PC's files.

  fakenext.py DDR_FILE -rom ROM -cfg previous.cfg [-sd NAME=FILE]... [-secs S]
              [-ppm DIR [-every SECS]] [-keys SECS:USAGE,...]

-sd SD:/next/os42.dd=/path/2gb.dd maps a name previous.cfg uses to a PC file
(writes go to it: give a copy).  Prints core 1's log as it comes, and every
2 s the state, speed, disk counts and core 1's timer sample (pc lr sp, then
code addresses on its stack) for arm-none-eabi-addr2line -e next.elf.  With
-ppm, the overlay as DIR/frame-NNNN.ppm every 10 s (-every) and at the end.
"""
import mmap
import os
import struct
import sys
import time

RTG = 0x18000000                # board offset 0 as core 1 sees it
NX = RTG + 0x07AFD000           # C1NX_OFF
CTL = RTG + 0x07AFF000          # HB_CTL_OFF
C1LD = RTG + 0x07AFE000         # C1LD_OFF
BK = RTG + 0x07AFC000           # C1BK_OFF
BKBUF, BKBUF_SIZE = RTG + 0x07400000, 0x200000
WIN, WIN_SIZE = RTG + 0x07100000, 0x300000
OVL = (RTG + 0x06000000, RTG + 0x06800000)
NAMES, NAME_LEN, IN_OFF, IN_N, TEXT, LOG, LOG_LEN = 0x200, 120, 0x600, 256, 0xA00, 0xD00, 0x300
MAGIC = 0x43314E58
(W_MAGIC, W_VERSION, W_STATE, W_CMD, W_ARG, W_RESULT, W_FRAMES, W_SPEED, W_EMU_MHZ, W_SKIPPED,
 W_UNDERRUNS, W_CPU_HZ, W_DREADS, W_DWRITES, W_DHITS, W_PC, W_CHF, W_CHO, W_CHL, W_DIRTY,
 W_FLF, W_FLO, W_FLL, W_OVL_PITCH, W_OVL_ROW0, W_OVL_MAXW, W_OVL_MAXH, W_OVL_FPS, W_VOLUME,
 W_IN_HEAD, W_IN_TAIL, W_LOG_HEAD, W_ERR, W_OWNER, W_NEXT_STATE, W_FRAME_US) = range(36)
W_SAMPLE, W_SAMPLE_END, W_FILES = 40, 60, 64
CMD_CHUNK, CMD_START, CMD_STOP = 1, 2, 3
STATES = ['IDLE', 'LOADING', 'RUNNING', 'STOPPED', 'FAILED']
HB_W_FAULT, HB_W_FAULT_ADDR, HB_W_FAULT_PC, HB_W_STAGE = 20, 21, 22, 24
# C1LD words (core 0's loader block)
LD_MAGIC, LD_FEAT, LD_FLIP, LD_FRONT = 0, 8, 9, 10
FEAT = 1 | 2 | 8                # OVL_FETCH, OVL_FLIP, BLK
# c1bk.h
(BK_W_MAGIC, BK_W_REQ, BK_W_ACK, BK_W_TARGET, BK_W_OP, BK_W_ARG, BK_W_HANDLE, BK_W_OFF_HI, BK_W_OFF_LO,
 BK_W_LEN, BK_W_STATUS, BK_W_RES_HANDLE, BK_W_RES_SIZE_HI, BK_W_RES_SIZE_LO, BK_W_RES_LEN,
 BK_W_SERVED) = range(16)
OP_OPEN, OP_CLOSE, OP_READ, OP_WRITE, OP_SYNC, OP_SIZE = 1, 2, 3, 4, 5, 6
EV_KEY = 1
W, H, PITCH = 1120, 832, 1280 * 4


def main():
    a = sys.argv[1:]
    ddr = a.pop(0)
    rom, cfg, sd, secs, ppm, keys, every = None, None, {}, 600, None, [], 10.0
    while a:
        o = a.pop(0)
        if o == '-rom': rom = a.pop(0)
        elif o == '-cfg': cfg = a.pop(0)
        elif o == '-sd':
            n, p = a.pop(0).split('=', 1)
            sd[n] = p
        elif o == '-secs': secs = float(a.pop(0))
        elif o == '-ppm': ppm = a.pop(0)
        elif o == '-every': every = float(a.pop(0))
        elif o == '-keys':
            for k in a.pop(0).split(','):
                t, u = k.split(':')
                keys.append((float(t), int(u, 0)))
        else: sys.exit('fakenext: ' + o + '?')
    f = open(ddr, 'r+b')
    m = mmap.mmap(f.fileno(), 0)

    def get(w, base=NX): return struct.unpack_from('>L', m, base + 4 * w)[0]
    def put(w, v, base=NX): struct.pack_into('>L', m, base + 4 * w, v & 0xFFFFFFFF)

    # core 0: the loader block, before core 1 looks
    put(LD_FEAT, FEAT, C1LD); put(LD_FLIP, 0, C1LD); put(LD_FRONT, 1, C1LD); put(LD_MAGIC, 0x43314C44, C1LD)
    t0 = time.time()
    while get(W_MAGIC) != MAGIC or get(W_STATE) != 0:
        if time.time() - t0 > 60: sys.exit('fakenext: core 1 not up (stage %d)' % get(HB_W_STAGE, CTL))
        time.sleep(0.2)
    print('fakenext: core 1 up, ARM %d MHz' % (get(W_CPU_HZ) // 1000000))
    log_seen = get(W_LOG_HEAD)

    def show_log():
        nonlocal log_seen
        h = get(W_LOG_HEAD)
        if h - log_seen > LOG_LEN: log_seen = h - LOG_LEN
        s = bytes(m[NX + LOG + (i % LOG_LEN)] for i in range(log_seen, h))
        log_seen = h
        if s: sys.stdout.write(s.decode('latin-1')); sys.stdout.flush()

    # c1next: the ROM and previous.cfg into core 1's memory
    rom_name = '/roms/' + os.path.basename(rom)
    files = [(rom_name, open(rom, 'rb').read(), 0), ('/previous.cfg', open(cfg, 'rb').read(), 0)]
    for i, (name, data, flags) in enumerate(files):
        nb = name.encode()[:NAME_LEN - 1].ljust(NAME_LEN, b'\0')
        m[NX + NAMES + i * NAME_LEN:NX + NAMES + (i + 1) * NAME_LEN] = nb
        put(W_FILES + i * 3, len(data))
        put(W_FILES + i * 3 + 1, flags)
        off = 0
        while off < len(data) or off == 0:
            n = min(len(data) - off, WIN_SIZE)
            m[WIN:WIN + n] = data[off:off + n]
            put(W_CHF, i); put(W_CHO, off); put(W_CHL, n)
            put(W_ARG, 0); put(W_CMD, CMD_CHUNK)
            t1 = time.time()
            while get(W_CMD):
                if time.time() - t1 > 30: sys.exit('fakenext: chunk not taken')
                time.sleep(0.01)
            if get(W_RESULT): sys.exit('fakenext: chunk refused, err %d' % get(W_ERR))
            off += n
            if n == 0: break
        print('fakenext: %s %d bytes' % (name, len(data)))
    tb = b'opt=fps=10\n\0'
    m[NX + TEXT:NX + TEXT + len(tb)] = tb
    put(W_VOLUME, 256); put(W_IN_HEAD, 0); put(W_IN_TAIL, 0)
    put(W_OVL_PITCH, PITCH); put(W_OVL_ROW0, 0); put(W_OVL_MAXW, 1280); put(W_OVL_MAXH, 1024); put(W_OVL_FPS, 5)
    put(W_CMD, CMD_START)

    handles = {}
    served = 0

    def serve():
        nonlocal served
        req = get(BK_W_REQ, BK)
        if get(BK_W_MAGIC, BK) != 0x4331424B or req == get(BK_W_ACK, BK):
            return False
        op, target = get(BK_W_OP, BK), get(BK_W_TARGET, BK)
        name = bytes(m[BK + 0x100:BK + 0x200]).split(b'\0')[0].decode('latin-1')
        full = ('SD:' if target == 1 else 'AMIX:') + name
        st, res = 0, {}
        if op in (OP_OPEN, OP_SIZE):
            p = sd.get(full)
            if not p or not os.path.exists(p):
                st = -2
            else:
                size = os.path.getsize(p)
                res = {BK_W_RES_SIZE_HI: size >> 32, BK_W_RES_SIZE_LO: size}
                if op == OP_OPEN:
                    h = len(handles) + 1
                    handles[h] = open(p, 'r+b' if get(BK_W_ARG, BK) else 'rb')
                    res[BK_W_RES_HANDLE] = h
                print('fakenext: c1bk %s %s -> %s' % ('open' if op == OP_OPEN else 'size', full, size))
        elif op in (OP_READ, OP_WRITE, OP_CLOSE, OP_SYNC):
            h = handles.get(get(BK_W_HANDLE, BK))
            if not h:
                st = -9
            elif op == OP_CLOSE:
                h.close(); del handles[get(BK_W_HANDLE, BK)]
            elif op == OP_SYNC:
                h.flush()
            else:
                off = get(BK_W_OFF_HI, BK) << 32 | get(BK_W_OFF_LO, BK)
                n = get(BK_W_LEN, BK)
                h.seek(off)
                if op == OP_READ:
                    d = h.read(n)
                    m[BKBUF:BKBUF + len(d)] = d
                    res[BK_W_RES_LEN] = len(d)
                else:
                    h.write(bytes(m[BKBUF:BKBUF + n]))
                    res[BK_W_RES_LEN] = n
        else:
            st = -22
        for w, v in res.items():
            put(w, v, BK)
        put(BK_W_STATUS, st, BK)
        served += 1
        put(BK_W_SERVED, served, BK)
        put(BK_W_ACK, req, BK)
        return True

    def frame(path):
        front = get(LD_FRONT, C1LD)
        base = OVL[front - 1 if front in (1, 2) else 0]
        out = bytearray()
        for y in range(H):
            row = m[base + y * PITCH:base + y * PITCH + W * 4]
            # 0x00RRGGBB little-endian words: B G R 0
            px = bytearray(W * 3)
            px[0::3] = row[2::4]
            px[1::3] = row[1::4]
            px[2::3] = row[0::4]
            out += px
        with open(path, 'wb') as o:
            o.write(b'P6 %d %d 255\n' % (W, H) + bytes(out))

    if ppm: os.makedirs(ppm, exist_ok=True)
    t0 = time.time(); last = 0; last_ppm = 0; nppm = 0
    head = 0
    while time.time() - t0 < secs:
        busy = serve()
        # core 0: the flip at "vblank"
        fl = get(LD_FLIP, C1LD)
        if fl:
            put(LD_FRONT, fl, C1LD); put(LD_FLIP, 0, C1LD)
        now = time.time() - t0
        while keys and keys[0][0] <= now:
            _, u = keys.pop(0)
            for down in (1, 0):
                struct.pack_into('>L', m, NX + IN_OFF + 4 * (head % IN_N), EV_KEY << 24 | down << 16 | u)
                head += 1
            put(W_IN_HEAD, head)
            print('fakenext: key 0x%02x' % u)
        if not busy:
            time.sleep(0.002)
        if time.time() - last < 2 and get(W_STATE) < 3:
            continue
        show_log()
        st = get(W_STATE)
        last = time.time()
        s = [get(w) for w in range(W_SAMPLE, W_SAMPLE_END)]
        print('fakenext: %5.1f s %s next %d speed %d%% frames %d disk r%d w%d hit%d | sample %d pc %08x lr %08x sp %08x stack %s'
              % (now, STATES[st] if st < 5 else st, get(W_NEXT_STATE), get(W_SPEED), get(W_FRAMES),
                 get(W_DREADS), get(W_DWRITES), get(W_DHITS), s[0], s[1], s[2], s[3],
                 ' '.join('%08x' % v for v in s[4:] if v)))
        sys.stdout.flush()
        if ppm and now - last_ppm > every:
            last_ppm = now
            frame(os.path.join(ppm, 'frame-%04d.ppm' % nppm)); nppm += 1
        if get(HB_W_FAULT, CTL):
            print('fakenext: core 1 FAULT %d at pc %08x addr %08x' % (get(HB_W_FAULT, CTL),
                  get(HB_W_FAULT_PC, CTL), get(HB_W_FAULT_ADDR, CTL)))
            return 2
        if st >= 3:
            return 0 if st == 3 else 1
    show_log()
    if ppm: frame(os.path.join(ppm, 'frame-last.ppm'))
    put(W_CMD, CMD_STOP)
    time.sleep(2)
    show_log()
    print('fakenext: stopped after %d s, state %s' % (secs, STATES[get(W_STATE)] if get(W_STATE) < 5 else '?'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
