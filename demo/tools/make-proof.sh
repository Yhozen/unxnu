#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Re-record everything under demo/proof (needs demo/serve.mjs on 127.0.0.1:8642).
set -eu
cd "$(dirname "$0")"
node --experimental-wasm-jspi ../headless.mjs -k ../kernel/xnu-x86.wasm -i ../kernel/rootfs-x86.cpio --raw \
  -c 'uname -srm' -c 'arch; arch -x86_64 arch; arch -x86_64 arch -arm64 arch' -c sigtest -c date > ../proof/headless-boot.log 2>&1
node record.mjs --tour --video --tag tour > ../proof/tour-record.log 2>&1
node record.mjs --video --tag reel --pause 1.2 \
  --cmd 'uname -srm' --cmd 'x86hello' --cmd ':clear' \
  --cmd 'uhello; arch -x86_64 uhello' --cmd 'arch; arch -x86_64 arch; arch -x86_64 arch -arm64 arch' --cmd ':clear' \
  --cmd 'arch -x86_64 zsh' --cmd 'arch; uname -m; echo zsh $ZSH_VERSION; uhello' --cmd 'bash -c "echo bash \$BASH_VERSION as \$(arch)"' --cmd 'exit' --cmd ':clear' \
  --cmd 'threads; arch -x86_64 threads' --cmd 'tlv | tail -1; arch -x86_64 tlv | tail -1' --cmd ':clear' \
  --cmd 'sqlite3 < /usr/share/demo/demo.sql; arch -x86_64 sqlite3 < /usr/share/demo/demo.sql' --cmd 'lua /usr/share/demo/demo.lua; arch -x86_64 lua /usr/share/demo/demo.lua' --cmd 'qjs /usr/share/demo/demo.js; arch -x86_64 qjs /usr/share/demo/demo.js' --cmd 'micropython /usr/share/demo/demo.py; arch -x86_64 micropython /usr/share/demo/demo.py' --cmd ':clear' \
  --cmd 'hi-lifted' --cmd 'sqlite3-lifted < /usr/share/demo/demo.sql; qjs-lifted /usr/share/demo/demo.js' --cmd ':clear' --cmd 'mixpipe' --cmd 'sigtest' --cmd ':clear' --cmd 'race' --cmd ':clear' --cmd 'neofetch' > ../proof/reel-record.log 2>&1
node record.mjs --video --tag lifted --pause 1.5 --cmd 'lifted' > ../proof/lifted-record.log 2>&1
node record-duo.mjs --video > ../proof/duo-record.log 2>&1
node record-duo.mjs --video --tag teleport --cmd ':teleport' > ../proof/teleport-record.log 2>&1
node probe-tty.mjs > ../proof/tty-probe.txt 2>&1
ls -la ../proof
