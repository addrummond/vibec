#include "abi.h"
#include <stdarg.h>

struct Triple triple(struct Triple t, int k) {
    t.b += k;
    return t;
}

struct Big large(struct Big x, struct Big y) {
    x.a += y.a;
    x.c += y.c;
    return x;
}

struct Point point(struct Point a, float b) {
    a.y += b;
    return a;
}

struct Tiny tiny(struct Tiny t) {
    t.z = t.x + t.y;
    return t;
}

long many(int a, int b, int c, int d, int e, int f, int g, int h, char i, short j, int k, long l) {
    return a + b + c + d + e + f + g + h + i + j + k + l;
}

double fp(double a, double b, double c, double d, double e, double f, double g, double h, double i,
          double j) {
    return a + b + c + d + e + f + g + h + i + j;
}

double mixed(int n, ...) {
    va_list ap;
    va_start(ap, n);
    double d = va_arg(ap, double);
    int i = va_arg(ap, int);
    long l = va_arg(ap, long);
    va_end(ap);
    return n + d + i + l;
}

long records(int n, ...) {
    va_list ap;
    va_start(ap, n);
    struct Big b = va_arg(ap, struct Big);
    struct Point p = va_arg(ap, struct Point);
    struct Triple t = va_arg(ap, struct Triple);
    va_end(ap);
    return n + b.c + (long)p.z + t.b;
}
