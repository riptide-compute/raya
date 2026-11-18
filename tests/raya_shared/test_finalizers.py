"""Finalizers, microtasks and timers run in a Raya shared library (raya_shared.cc handles the isolate's
messages as the outermost call leaves).  python3 test_finalizers.py <libfinalizers.dylib>"""
import ctypes, sys, time
lib = ctypes.CDLL(sys.argv[1])
for f in ("churn", "finalizedCount", "schedule", "microtaskCount", "timerCount"):
    getattr(lib, f).restype = ctypes.c_int64
lib.churn.argtypes = [ctypes.c_int64]
made = 0
deadline = time.time() + 30
while lib.finalizedCount() == 0 and time.time() < deadline:
    made += lib.churn(2000)
assert lib.finalizedCount() > 0, f"no Finalizer callback ran after {made} dropped objects"
lib.schedule()
for _ in range(5):
    lib.finalizedCount()  # each call's exit handles waiting messages
assert lib.microtaskCount() == 1, f"microtask ran {lib.microtaskCount()} times"
deadline = time.time() + 5
while lib.timerCount() == 0 and time.time() < deadline:
    time.sleep(0.01); lib.finalizedCount()
assert lib.timerCount() == 1, f"timer ran {lib.timerCount()} times"
print(f"finalizers OK: {lib.finalizedCount()} of {made} dropped objects finalized; microtask and timer ran")
