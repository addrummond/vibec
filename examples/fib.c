#include <stdio.h>

int fib(int n) {
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

int main(void) {
    for (int i = 0; i <= 12; i++)
        printf("fib(%2d) = %3d\n", i, fib(i));
    return 0;
}
