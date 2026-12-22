#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static jmp_buf saved;

static void escape(void) {
    longjmp(saved, 42);
}

int compare(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

int main(void) {
    int a[] = {2, 4, 3, 1};
    char buf[80];
    double x;
    FILE *f = tmpfile();
    assert(f && isdigit('8') && tolower('X') == 'x');
    fprintf(f, "%g", sqrt(625.0));
    rewind(f);
    assert(fscanf(f, "%lf", &x) == 1 && x == 25.0);
    fclose(f);
    qsort(a, 4, sizeof(int), compare);
    sprintf(buf, "%d%d%d%d", a[0], a[1], a[2], a[3]);
    assert(!strcmp(buf, "1234"));
    assert(*localeconv()->decimal_point == '.');
    assert(time(NULL) > 0);
    errno = 0;
    assert(errno == 0);
    if (!setjmp(saved))
        escape();
    puts("library ok");
    return 0;
}
