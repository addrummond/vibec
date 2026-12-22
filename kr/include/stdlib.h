#pragma once
#include <stddef.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 2147483647
void *malloc(size_t), *calloc(size_t, size_t), *realloc(void *, size_t);
void free(void *), exit(int), abort(void), srand(unsigned);
int atexit(void (*)(void)), system(const char *), rand(void), abs(int), atoi(const char *);
long atol(const char *), labs(long), strtol(const char *, char **, int), random(void);
unsigned long strtoul(const char *, char **, int);
double strtod(const char *, char **), atof(const char *);
char *getenv(const char *), *mkdtemp(char *);
void qsort(void *, size_t, size_t, int (*)(const void *, const void *));
void *bsearch(const void *, const void *, size_t, size_t, int (*)(const void *, const void *));

typedef struct {
    int quot, rem;
} div_t;

typedef struct {
    long quot, rem;
} ldiv_t;

div_t div(int, int);
ldiv_t ldiv(long, long);
