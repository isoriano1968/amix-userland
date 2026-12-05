#!/bin/bash
# z3up.sh: put os42.hdf (the OPENSTEP 4.2 NeXT disk) on the Z3660 SD card as SCSI
# unit $UNIT of the A3000's active preset. Waits for the firmware web server (boot
# menu C, P), backs up the live config, uploads the hdf and reads it back, then
# writes the config (hdfK in z3660cfg.txt, scsiUNIT K in the preset) and reads it back.
set -u
W=$HOME/c1next-work
B=$HOME/Sources/usr-amix/backups/firmware/z3660-cfg
UNIT=${UNIT:-4}
HDF=$W/os42.hdf
NAME=os42.hdf
TS=$(date +%Y%m%d-%H%M)
exec >>$W/z3up.log 2>&1
say(){ echo "$(date '+%F %T') $*"; }
WANT=$(cut -d' ' -f1 $HDF.sha256)
SIZE=$(stat -c %s $HDF)
probe(){ curl -s -m 3 "http://$1/download?path=1:/z3660cfg.txt" 2>/dev/null | grep -q "^bootmode"; }
say "start, unit $UNIT, $HDF $SIZE bytes sha256 $WANT; waiting for the Z3660 web server"
IP=""
for t in $(seq 1 720); do                       # 720 x ~10 s: 2 hours
  for ip in 192.168.0.161 192.168.0.201; do probe $ip && IP=$ip && break; done
  [ -n "$IP" ] && break
  if [ $((t % 3)) = 1 ]; then
    IP=$(seq 2 254 | grep -v -x -e 133 -e 171 | xargs -P 64 -I{} sh -c 'curl -s -m 3 "http://192.168.0.{}/download?path=1:/z3660cfg.txt" 2>/dev/null | grep -q "^bootmode" && echo 192.168.0.{}' | head -1)
    [ -n "$IP" ] && break
  fi
  sleep 10
done
[ -z "$IP" ] && { say "FAIL: no Z3660 web server within 2 hours"; exit 1; }
U=http://$IP
say "web server at $IP"; echo $IP > $W/z3up.ip
D=$W/cfg-$TS; mkdir -p $D; cd $D
get(){ curl -sS -m 120 -o "$2" -w "%{http_code}" "$U/download?path=$1"; }
c=$(get 1:/z3660cfg.txt z3660cfg.txt); grep -q "^bootmode" z3660cfg.txt || { say "FAIL: z3660cfg.txt download ($c)"; exit 1; }
c=$(get 1:/presets/preset.txt preset.txt); say "preset.txt ($c): $(tr -d '\r' < preset.txt | grep -v '^#' | head -3 | tr '\n' ' ')"
P=$(tr -d '\r' < preset.txt | awk '$1=="preset"{print $2; exit}')
for n in 0 1 2 3 4 5 6 7; do c=$(get 1:/presets/preset$n.txt preset$n.txt); [ "$c" = 200 ] || rm -f preset$n.txt; done
# backups, read-only, beside the earlier ones
for f in z3660cfg preset preset0 preset1 preset2 preset3 preset4 preset5 preset6 preset7; do
  [ -f $f.txt ] && cp $f.txt $B/$f-$TS-before-os42.txt && chmod 444 $B/$f-$TS-before-os42.txt
done
say "backed up the live config to $B/*-$TS-before-os42.txt (active preset: ${P:-none})"
# new config
PF=""; [ -n "$P" ] && [ -f preset$P.txt ] && PF=preset$P.txt
python3 - "$UNIT" "$PF" <<'PY' || { say "FAIL: config edit"; exit 1; }
import re, sys
unit, pf = int(sys.argv[1]), sys.argv[2]
def load(f):
    t = open(f, 'rb').read().decode('latin-1'); nl = '\r\n' if '\r\n' in t else '\n'
    return t.split(nl), nl
lines, nl = load('z3660cfg.txt')
hdf = {int(m.group(1)): m.group(2).strip() for l in lines for m in [re.match(r'\s*hdf(\d+)\s+(\S+)', l)] if m}
K = next((k for k, v in hdf.items() if v == 'hdf/os42.hdf'), None)
if K is None:
    K = max(hdf) + 1 if hdf and max(hdf) < 19 else min(set(range(20)) - set(hdf))
    last = max(i for i, l in enumerate(lines) if re.match(r'\s*hdf\d+\s', l)) if hdf else len(lines) - 1
    lines.insert(last + 1, 'hdf%d hdf/os42.hdf' % K)
open('z3660cfg.new', 'wb').write(nl.join(lines).encode('latin-1'))
tgt = pf or 'z3660cfg.new'
pl, pnl = load(tgt)
key = 'scsi%d' % unit
idx = [i for i, l in enumerate(pl) if re.match(r'\s*%s\s' % key, l)]
if idx:
    cur = pl[idx[-1]].split()[1]
    if cur not in ('-1', str(K)):
        sys.exit('unit %d is in use (%s %s) in %s' % (unit, key, cur, tgt))
    pl[idx[-1]] = '%s %d' % (key, K)
else:
    pl.append('%s %d' % (key, K))
open(pf.replace('.txt', '.new') if pf else 'z3660cfg.new', 'wb').write(pnl.join(pl).encode('latin-1'))
print('hdf%d hdf/os42.hdf in z3660cfg.txt, %s %d in %s' % (K, key, K, tgt))
PY
diff z3660cfg.txt z3660cfg.new; [ -n "$PF" ] && diff $PF ${PF%.txt}.new
# the hdf: upload, read back (an UPLOAD OK upload can be silently corrupt)
ok=""
for try in 1 2 3; do
  say "upload $NAME try $try"
  r=$(curl -sS -H "Expect:" -m 10800 -T $HDF "$U/upload/$NAME?path=1:/hdf" 2>&1); say "upload: $r"
  probe $IP || { say "FAIL: the web server stopped answering after the upload (board hung?)"; exit 1; }
  say "reading back 1:/hdf/$NAME"
  got=$(curl -sS -m 10800 "$U/download?path=1:/hdf/$NAME" | tee >(wc -c > $D/rb.size) | sha256sum | cut -d' ' -f1); sleep 1
  say "read back $(cat $D/rb.size) bytes sha256 $got"
  [ "$got" = "$WANT" ] && { ok=1; break; }
done
[ -n "$ok" ] || { say "FAIL: the hdf on the card does not match after 3 uploads"; exit 1; }
say "hdf OK on the card"
put(){ r=$(curl -sS -H "Expect:" -m 120 -T "$1" "$U/upload/$2?path=$3"); say "upload $3/$2: $r"; }
cp z3660cfg.new up-z3660cfg.txt; put up-z3660cfg.txt z3660cfg.txt 1:/
get 1:/z3660cfg.txt rb-z3660cfg.txt >/dev/null; cmp z3660cfg.new rb-z3660cfg.txt || { say "FAIL: z3660cfg.txt read-back differs"; exit 1; }
cp z3660cfg.new $B/z3660cfg-$TS-os42-scsi$UNIT.txt
if [ -n "$PF" ]; then
  put ${PF%.txt}.new $PF 1:/presets
  get 1:/presets/$PF rb-$PF >/dev/null; cmp ${PF%.txt}.new rb-$PF || { say "FAIL: $PF read-back differs"; exit 1; }
  cp ${PF%.txt}.new $B/${PF%.txt}-$TS-os42-scsi$UNIT.txt
fi
say "DONE: hdf and config on the card and read back; reboot into AMIX"
