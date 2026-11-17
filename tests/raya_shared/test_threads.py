import ctypes, sys, threading
lib = ctypes.CDLL(sys.argv[1])
lib.fib.restype = ctypes.c_int64; lib.fib.argtypes = [ctypes.c_int64]
lib.calls.restype = ctypes.c_int64
errs = []
def work():
    try:
        for _ in range(200):
            assert lib.fib(15) == 610
            lib.calls()
    except Exception as e: errs.append(e)
ts = [threading.Thread(target=work) for _ in range(8)]
[t.start() for t in ts]; [t.join() for t in ts]
total = lib.calls() - 1
print("threads OK" if not errs and total == 1600 else f"FAIL errs={errs} calls={total}")
