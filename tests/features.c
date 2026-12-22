#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int calls = 0;
int values[10];
long offset = -42;

int tick(void) {
    return ++calls;
}

int sum(int *a, int n) {
    int result = 0;
    while (n-- > 0)
        result += *a++;
    return result;
}

int main(void) {
    int a = 7, b = -3;
    printf("%d %d %d %d %d\n", a / b, a % b, b % a, a + b * 4, ~a);
    printf("%d %d %d %d\n", a & b, a | b, a ^ b, b >> 1);
    printf("%d %d %d %d %d %d\n", a < b, a <= b, a > b, a >= b, a == b, a != b);
    int c = 0;
    c = a = b = 8;
    c <<= 4;
    c >>= 1;
    c &= 127;
    c ^= 5;
    c |= 2;
    c *= 2;
    c /= 3;
    c %= 7;
    printf("%d %d %d\n", a, b, c);
    if (0 && tick()) return 1;
    if (!(1 || tick())) return 2;
    int n = calls ? tick() : 4;
    printf("%d %d\n", n, calls);

    int i = 0;
    do {
        values[i] = i * i;
    } while (++i < 10);
    int *p = values;
    p[2] += sum(values, 2);
    *p++ = 9;
    printf("%d %ld %d\n", sum(values, 10), p - values, *(2 + p));
    int local[5];
    for (int j = 0; ; j++) {
        if (j == 5) break;
        local[j] = j;
    }
    {
        int n = sum(local, 5);
        printf("%d ", n);
    }
    printf("%d %d %d\n", n, (int)sizeof(local), (int)sizeof(char *));
    long *heap = malloc(2 * sizeof(long));
    heap[0] = ((long)1 << 45) + offset;
    heap[1] = -heap[0];
    printf("%ld %ld\n", heap[0], heap[1]);
    free(heap);
    char *s = "hello\tworld";
    printf("%s %ld %c\n", s, (long)strlen(s), s[1]);
    char small = -5;
    int *q = &a;
    (*q)++;
    printf("%d %d %d\n", (int)small, a, (int)(char)255);
    return 37;
}
