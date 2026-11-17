#include <stdint.h>
#include <stdio.h>
int64_t add(int64_t, int64_t); int64_t fib(int64_t);
int main(void) { printf("C OK: add=%lld fib(20)=%lld\n", (long long)add(40, 2), (long long)fib(20)); return !(add(40,2)==42 && fib(20)==6765); }
