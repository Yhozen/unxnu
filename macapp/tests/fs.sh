#!/bin/sh
# SPDX-License-Identifier: MIT
# kwramfs: grow files to N MB, by appends (like gzip > f) and in one write
for n in 1 2 4 8 16 32 64; do
  rm -f /tmp/z; i=0; while [ $i -lt $((n * 16)) ]; do head -c 65536 /dev/zero >> /tmp/z || break; i=$((i + 1)); done
  echo "append to ${n} MB: $(wc -c < /tmp/z) bytes"
done
rm -f /tmp/z
for n in 1 4 16 32; do head -c $((n * 1048576)) /dev/zero > /tmp/y; echo "one write ${n} MB: $(wc -c < /tmp/y)"; rm -f /tmp/y; done
sysctl vm.page_free_count
echo "fs test $((40 + 2))"
