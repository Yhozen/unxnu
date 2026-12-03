#!/bin/bash
# classify.sh PREFIX N
p=$1; n=$2; clean=0
for i in $(seq 1 $n); do f=/tmp/$p$i.log; r=""
  rg -q "stuck \(q_state 14" $f && r="$r iopl-stuck"
  rg -q "panic" $f && ! rg -q "stuck \(q_state 14" $f && r="$r panic:$(rg -o 'panic\(caller 0\): .{0,50}' $f|head -1)"
  rg -q "pausing \(why" $f && ! rg -q "resum" $f && r="$r freeze?"
  rg -q "vm_fault: 100000 retries" $f && r="$r retry-storm"
  rg -q "SIGILL|illegal" $f && r="$r sigill"
  rg -q "SIGSEGV|quit unexpectedly" $f && r="$r segv"
  rg -q "no space after" $f && r="$r holes-released"
  h=$(rg -c "keeping .* as a hole|hole" $f 2>/dev/null); [ -n "$h" ] && r="$r holes:$h"
  rg -q "done, [0-9]" $f || rg -q "^run" $f || true
  grep -q "no kwfb\|timed out waiting" $f && r="$r no-desktop"
  [ -z "$(echo $r | sed 's/holes[^ ]*//g' | tr -d ' ')" ] && clean=$((clean+1))
  [ -n "$r" ] && echo "run $i:$r"
done; echo "clean $clean/$n"
