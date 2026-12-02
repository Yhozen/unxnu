# the same script on every kernel and ISA in the tab (MicroPython)
import sys, time, json, re, _thread
try:
    import hashlib, binascii
    h = binascii.hexlify(hashlib.sha256(b"hello from both kernels\n").digest()).decode()[:12]
except ImportError:
    h = "n/a"
t0 = time.ticks_ms()
fib = lambda n: n if n < 2 else fib(n - 1) + fib(n - 2)
lock = _thread.allocate_lock(); done = []
def worker(i):
    s = sum(x * x for x in range(2000 * (i + 1)))
    with lock: done.append((i, s % 9973))
for i in range(4): _thread.start_new_thread(worker, (i,))
while len(done) < 4: time.sleep_ms(5)
d = json.dumps({"fib16": fib(16), "threads": sorted(done), "big": 2 ** 100 % 1000000007})
m = re.search(r"(\d+)\.(\d+)", "xnu-12377.121.6").group(2)
print("MicroPython %s: %s re=%s sha256=%s %.2f s %s" % (".".join(map(str, sys.implementation.version[:3])), d, m, h, time.ticks_diff(time.ticks_ms(), t0) / 1000, " ".join(sys.argv[1:])))
