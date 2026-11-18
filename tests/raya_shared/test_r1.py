"""R1: Python calls Raya through a shared library built by raya compile shared."""
import ctypes, sys, time
lib = ctypes.CDLL(sys.argv[1])
lib.add.restype = ctypes.c_int64; lib.add.argtypes = [ctypes.c_int64, ctypes.c_int64]
lib.fib.restype = ctypes.c_int64; lib.fib.argtypes = [ctypes.c_int64]
D = ctypes.POINTER(ctypes.c_double)
lib.dot.restype = ctypes.c_double; lib.dot.argtypes = [D, D, ctypes.c_int64]
lib.scale.restype = None; lib.scale.argtypes = [D, ctypes.c_int64, ctypes.c_double]
lib.calls.restype = ctypes.c_int64

t = time.perf_counter(); assert lib.add(2, 3) == 5; first = time.perf_counter() - t
assert lib.add(-7, 10**12) == 10**12 - 7
assert lib.fib(25) == 75025
n = 1000
a = (ctypes.c_double * n)(*[i * 0.5 for i in range(n)]); b = (ctypes.c_double * n)(*[2.0] * n)
assert abs(lib.dot(a, b, n) - sum(i * 0.5 * 2.0 for i in range(n))) < 1e-9
lib.scale(a, n, 4.0); assert a[10] == 20.0
assert [lib.calls() for _ in range(3)] == [1, 2, 3]
N = 200_000; t = time.perf_counter()
for _ in range(N): lib.add(1, 2)
per = (time.perf_counter() - t) / N
print(f"R1 OK: add/fib/dot/scale/globals pass; first call (VM start) {first*1000:.1f} ms; {per*1e6:.2f} us per call incl. ctypes")
