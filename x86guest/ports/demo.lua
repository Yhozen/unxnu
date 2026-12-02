-- the same script on every kernel and ISA in the tab
local function fib(n) if n < 2 then return n end return fib(n-1) + fib(n-2) end
local t = os.clock()
local primes, n = 0, 2
while primes < 3000 do local p = true; for d = 2, math.floor(math.sqrt(n)) do if n % d == 0 then p = false break end end; if p then primes = primes + 1 end; n = n + 1 end
print(string.format("%s: fib(24)=%d, 3000th prime=%d, %.2f s", _VERSION, fib(24), n - 1, os.clock() - t))
