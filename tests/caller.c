#include <stdio.h>
long combine(int, char, long, int, int, int, int, int);
int main(void) {
    long n = combine(-1, -2, (long)1 << 36, 4, 5, 6, 7, 8);
    printf("%ld\n", n);
    return 0;
}
