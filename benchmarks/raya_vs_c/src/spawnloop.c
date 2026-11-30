// Measurement tool (not a contestant): launch a program `count` times with posix_spawn (CreateProcess on Windows),
// stdout to the null device, and print the mean wall time per launch (spawn to exit) in nanoseconds.
#include <stdio.h>
#include <stdlib.h>
#include "bench.h"
#if defined(_WIN32)
int main(int argc, char **argv) {
  int count = atoi(argv[1]);
  SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
  HANDLE nul = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
  char cmd[32768]; size_t len = 0;
  for (int i = 2; i < argc; i++) len += (size_t)snprintf(cmd + len, sizeof cmd - len, "%s\"%s\"", i > 2 ? " " : "", argv[i]);
  uint64_t t0 = now_ns();
  for (int i = 0; i < count; i++) {
    STARTUPINFOA si = {sizeof si}; PROCESS_INFORMATION pi; DWORD st;
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = nul; si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    if (!CreateProcessA(argv[2], cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
      fprintf(stderr, "spawn: error %lu\n", GetLastError()); return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &st);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    if (st != 0) { fprintf(stderr, "child failed\n"); return 1; }
  }
  uint64_t t1 = now_ns();
  printf("CHECK ok\nNS %llu\n", (unsigned long long)((t1 - t0) / count));
}
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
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
#endif
