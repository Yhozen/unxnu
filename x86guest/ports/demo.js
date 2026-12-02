// the same script on every kernel and ISA in the tab (QuickJS)
const t0 = Date.now();
const fib = (n) => (n < 2 ? n : fib(n - 1) + fib(n - 2));
const primes = []; for (let n = 2; primes.length < 500; n++) if (primes.every((p) => p * p > n || n % p)) primes.push(n);
const words = 'the quick brown fox jumps over the lazy dog the end'.split(' ');
const freq = Object.entries(words.reduce((m, w) => ((m[w] = (m[w] || 0) + 1), m), {})).sort((a, b) => b[1] - a[1] || (a[0] < b[0] ? -1 : 1));
const big = 2n ** 127n - 1n;
const os = typeof scriptArgs !== 'undefined' ? scriptArgs.slice(1).join(' ') : '';
console.log(`QuickJS: fib(18)=${fib(18)}, 500th prime=${primes.at(-1)}, top word=${freq[0][0]}x${freq[0][1]}, M127=${big % 1000000007n}, re=${/(\d+)\.(\d+)/.exec("xnu-12377.121.6")?.[2]}, ${(Date.now() - t0) / 1000} s ${os}`);
