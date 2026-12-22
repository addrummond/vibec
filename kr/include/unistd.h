#pragma once
#include <stddef.h>
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
int fork(void), execv(const char *, char *const *), execvp(const char *, char *const *),
    unlink(const char *), rmdir(const char *), close(int), getpid(void), chdir(const char *),
    isatty(int), dup(int), dup2(int, int), pipe(int *);
long read(int, void *, size_t), write(int, const void *, size_t), lseek(int, long, int);
unsigned sleep(unsigned);
void _exit(int);
