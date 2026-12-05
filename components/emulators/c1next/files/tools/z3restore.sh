#!/bin/bash
# z3restore.sh: put the before-os42 z3660cfg.txt and preset3.txt back on the Z3660 card.
# Waits for the firmware web server (boot menu C, P), uploads both, reads them back.
set -u
W=$HOME/c1next-work; B=$HOME/Sources/usr-amix/backups/firmware/z3660-cfg; TS=20261205-0903
exec >>$W/z3restore.log 2>&1
say(){ echo "$(date '+%F %T') $*"; }
probe(){ curl -s -m 3 "http://$1/download?path=1:/z3660cfg.txt" 2>/dev/null | grep -q "^bootmode"; }
say "waiting for the web server"
IP=""
for t in $(seq 1 720); do
  for ip in 192.168.0.202 192.168.0.161 192.168.0.201; do probe $ip && IP=$ip && break; done
  [ -n "$IP" ] && break
  if [ $((t % 3)) = 1 ]; then
    IP=$(seq 2 254 | grep -v -x -e 133 -e 171 | xargs -P 64 -I{} sh -c 'curl -s -m 3 "http://192.168.0.{}/download?path=1:/z3660cfg.txt" 2>/dev/null | grep -q "^bootmode" && echo 192.168.0.{}' | head -1)
    [ -n "$IP" ] && break
  fi
  sleep 10
done
[ -z "$IP" ] && { say "FAIL: no web server"; exit 1; }
U=http://$IP; say "web server at $IP"; cd $W
for pair in "z3660cfg-$TS-before-os42.txt z3660cfg.txt 1:/ 1:/z3660cfg.txt" "preset3-$TS-before-os42.txt preset3.txt 1:/presets 1:/presets/preset3.txt"; do
  set -- $pair
  r=$(curl -sS -H "Expect:" -m 120 -T "$B/$1" "$U/upload/$2?path=$3"); say "upload $4: $r"
  curl -sS -m 120 -o rb-restore-$2 "$U/download?path=$4"
  cmp "$B/$1" rb-restore-$2 && say "$4 identical to $1" || { say "FAIL: $4 differs after restore"; exit 1; }
done
say "DONE: config restored; power cycle"
