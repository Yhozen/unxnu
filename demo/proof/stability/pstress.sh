#!/bin/bash
# parallel stress: N runs, P at a time
cd /workspace/xnu-unkernel/demo/tools
one() { i=$1; rm -rf /tmp/qr$i; mkdir /tmp/qr$i
  timeout -k 5 60 node fb-node.mjs --run "TZ='<-03>3' DESKTOP_QUIET=1 desktop --open about,activity,finder,calculator,life,doom" --tag p --out /tmp/qr$i --events /tmp/ev-crash.json --max 9 > /tmp/qr$i.log 2>&1
  echo "run $i: $(rg -o 'done, [0-9]+' /tmp/qr$i.log) $(rg --no-filename 'crashed|panic|CORPSE|stuck|try 20' /tmp/qr$i.log | cut -c1-400)"; }
export -f one
seq 1 ${1:-40} | xargs -P ${2:-4} -I{} bash -c 'one {}'
