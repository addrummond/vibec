#pragma once
#include <stddef.h>
#include <stdarg.h>
typedef struct __sFILE FILE;
typedef long fpos_t;
extern FILE *__stdinp, *__stdoutp, *__stderrp;
#define stdin __stdinp
#define stdout __stdoutp
#define stderr __stderrp
#define EOF (-1)
#define BUFSIZ 1024
#define FILENAME_MAX 1024
#define L_tmpnam 1024
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2
int printf(const char *, ...), fprintf(FILE *, const char *, ...),
    sprintf(char *, const char *, ...), snprintf(char *, size_t, const char *, ...);
int vprintf(const char *, va_list), vfprintf(FILE *, const char *, va_list),
    vsprintf(char *, const char *, va_list), vsnprintf(char *, size_t, const char *, va_list);
int scanf(const char *, ...), fscanf(FILE *, const char *, ...),
    sscanf(const char *, const char *, ...);
FILE *fopen(const char *, const char *), *freopen(const char *, const char *, FILE *),
    *tmpfile(void), *fdopen(int, const char *), *popen(const char *, const char *);
int fclose(FILE *), fflush(FILE *), feof(FILE *), ferror(FILE *), fileno(FILE *), pclose(FILE *);
int getc(FILE *), fgetc(FILE *), getchar(void), ungetc(int, FILE *), putc(int, FILE *),
    fputc(int, FILE *), putchar(int), puts(const char *), fputs(const char *, FILE *);
char *fgets(char *, int, FILE *), *gets(char *), *tmpnam(char *);
long getline(char **, size_t *, FILE *);
size_t fread(void *, size_t, size_t, FILE *), fwrite(const void *, size_t, size_t, FILE *);
void perror(const char *), rewind(FILE *), clearerr(FILE *), setbuf(FILE *, char *);
int fseek(FILE *, long, int), remove(const char *), rename(const char *, const char *),
    setvbuf(FILE *, char *, int, size_t), fgetpos(FILE *, fpos_t *),
    fsetpos(FILE *, const fpos_t *);
long ftell(FILE *);
