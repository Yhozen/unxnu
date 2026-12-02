#!/bin/sh
# Copies git bundles of this repo and xu/xnu-src into the bot's persistent store (the box can be restored from an
# older snapshot; this keeps the commits). The store refuses files of about 100 MB, so bundles go in 90 MB parts:
# restore with   cat xnu-unkernel.bundle.part-* > x.bundle && git clone x.bundle
set -e
S=/cursor/stores/store-f5d6e83e-a0a3-49f9-8bff-9e5126a329b3/xnu-unkernel; mkdir -p $S
cd "$(dirname "$0")"
T=$(mktemp -d /tmp/xnu-backup-XXXX)
git bundle create -q $T/xnu-unkernel.bundle --all
(cd xu/xnu-src && git bundle create -q $T/xnu-src.bundle --all)
for b in xnu-unkernel xnu-src; do
  (cd $T && split -b 90M -d $b.bundle $b.bundle.part-)
  rm -f $S/$b.bundle.part-*
  cp $T/$b.bundle.part-* $S/
  [ "$(cat $S/$b.bundle.part-* | sha256sum)" = "$(sha256sum < $T/$b.bundle)" ] && rm -f $S/$b.bundle
done
rm -rf $T
git -C . log -1 --format='%h %s' > $S/HEAD.txt; git -C xu/xnu-src log -1 --format='xnu-src %h %s' >> $S/HEAD.txt; date >> $S/HEAD.txt
ls -la $S | tail -n +2
