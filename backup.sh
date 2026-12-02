#!/bin/sh
# Copies git bundles of this repo and xu/xnu-src into the bot's persistent store (the box can be restored from an
# older snapshot; this keeps the commits).
S=/cursor/stores/store-f5d6e83e-a0a3-49f9-8bff-9e5126a329b3/xnu-unkernel; mkdir -p $S
cd "$(dirname "$0")" && git bundle create -q $S/xnu-unkernel.bundle --all && (cd xu/xnu-src && git bundle create -q $S/xnu-src.bundle --all)
git -C . log -1 --format='%h %s' > $S/HEAD.txt; date >> $S/HEAD.txt; ls -la $S | tail -3
