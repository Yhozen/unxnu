#!/bin/sh
# SPDX-License-Identifier: MIT
# pipes: the same bytes through gzip | base64 | base64 -d | gunzip, N times; prints the checksums
F=${1:-/usr/bin/lua-lifted}; n=${2:-5}
echo "file  $(md5sum < $F)"
i=0; while [ $i -lt $n ]; do echo "gz    $(gzip -9c $F | md5sum)"; i=$((i + 1)); done
i=0; while [ $i -lt $n ]; do echo "trip  $(gzip -9c $F | base64 | base64 -d | gunzip | md5sum)"; i=$((i + 1)); done
gzip -9c $F > /tmp/p.gz && echo "gzfile $(md5sum < /tmp/p.gz) $(wc -c < /tmp/p.gz)"; rm -f /tmp/p.gz
echo "pipe test $((40 + 2))"
