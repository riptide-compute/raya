// Measurement tool (not a contestant): launch a program `count` times with posix_spawn, stdout to /dev/null,
// and print the mean wall time per launch (spawn to exit) in nanoseconds.
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include "bench.h"
extern char **environ;
int main(int argc, char **argv) {
  int count = atoi(argv[1]);
  posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
  uint64_t t0 = now_ns();
  for (int i = 0; i < count; i++) {
    pid_t pid; int st;
    if (posix_spawn(&pid, argv[2], &fa, NULL, argv + 2, environ) != 0) { perror("spawn"); return 1; }
    waitpid(pid, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) { fprintf(stderr, "child failed\n"); return 1; }
  }
  uint64_t t1 = now_ns();
  printf("CHECK ok\nNS %llu\n", (unsigned long long)((t1 - t0) / count));
}
