#include "abi.h"
#include <stdio.h>

int main(void) {
    struct Triple a = {1, 2, 3};
    struct Big b = {11, 22, 33};
    struct Point p = {2, 3, 4};
    struct Tiny t = {7, 9, 0};
    if (triple(a, 40).b != 42 || a.b != 2)
        return 1;
    if (large(b, b).c != 66 || b.c != 33)
        return 2;
    if (point(p, 0.5).y != 3.5 || p.y != 3)
        return 3;
    if (tiny(t).z != 16)
        return 4;
    if (many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12) != 78)
        return 5;
    if (fp(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) != 55)
        return 6;
    if (mixed(5, 1.5, 3, 10L) != 19.5)
        return 7;
    if (records(1, b, p, a) != 40)
        return 8;
    puts("abi ok");
    return 0;
}
