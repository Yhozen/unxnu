import { createKernel } from './package/dist/node.mjs';
const t0 = performance.now();
const vm = await createKernel({});
let out = '';
vm.onOutput((b) => { const s = new TextDecoder().decode(b); out += s; process.stdout.write(s); });
setTimeout(() => vm.write('uname -a; cat /proc/cpuinfo | head -5; poweroff\n'), 4000);
const r = await vm.exited; console.log('\nexit', r, ((performance.now() - t0) / 1000).toFixed(2), 's');
