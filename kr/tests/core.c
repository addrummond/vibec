#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            printf("failure at %d: %s\n", __LINE__, #x);                                           \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
#define SQUARE(x) ((x) * (x))

enum colour { red, green = 5, blue };

typedef struct list {
    int n;
    struct list *next;
} List;

struct bits {
    unsigned a : 3;
    signed b : 5;
    int : 0;
    unsigned d : 7;
};

union word {
    unsigned w;
    unsigned char c[4];
};

int a[2][3] = {1, 2, 3, 4, 5, 6};
int *p = &a[1][1];
typedef int Numbers[];
Numbers xs = {1, 2}, ys = {3, 4, 5};
char *names[] = {"abc", "xyz" + 1, 0};
char text[] = "one\0"
              "three";
struct bits bits = {7, -7, 43};
static double d = 1.25 * 2 + 3.0;
static List second = {9, 0}, first = {4, &second};

static int tick() {
    static int n = 3;
    return ++n;
}
int plus(a, b)
register int a;
int b;
{
    return a + b;
}

int minus(a, b) {
    return a - b;
}

int (*ops[])(int, int) = {plus, minus};
int (*selectop(i))(int, int) int i;
{
    return ops[i];
}
double old(x, y, z)
float x;
char y;
short z;
{
    return x + y + z;
}

long sum(int count, ...) {
    va_list ap;
    long s = 0;
    va_start(ap, count);
    while (count--)
        s += va_arg(ap, int);
    va_end(ap);
    return s;
}

int fib(n) {
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

main() {
    int i, j, k, s;
    int(*row)[3] = a;
    int (*fn)(int, int) = selectop(1);
    int arr[3][2] = {{1}, {2, 3}, {4}};
    char buf[10] = "he";
    char *q = buf;
    List tmp = first;
    List copies[] = {tmp, second};
    CHECK(copies[1].n == 9 && sizeof(xs) == 8 && sizeof(ys) == 12);
    union word u;
    unsigned long v = 0xffffffffffffffffUL;
    CHECK(fib(12) == 144);
    CHECK(sizeof(long) == 8 && sizeof(char *) == 8 && sizeof(a) == 24 && sizeof(*row) == 12);
    CHECK(p[-1] == 4 && *p == 5 && p - &a[0][0] == 4);
    CHECK(row[1][2] == 6 && 2 [row[0]] == 3);
    CHECK(!strcmp(names[1], "yz") && !names[2] && sizeof(text) == 10);
    CHECK(arr[0][1] == 0 && arr[1][1] == 3 && arr[2][1] == 0);
    CHECK(*q++ == 'h' && *q == 'e' && buf[9] == 0);
    CHECK(tick() == 4 && tick() == 5);
    CHECK(old(1.5, 255, 65535) == -0.5 && d == 5.5);
    CHECK(sum(5, 1, 2, 3, 4, 5) == 15);
    CHECK(fn(10, 7) == 3 && (*ops[0])(2, 3) == 5);
    CHECK(tmp.next->n == 9 && tmp.n == 4);
    CHECK(bits.b == -7 && bits.a == 7 && bits.d == 43);
    bits.a++;
    bits.b *= 2;
    CHECK(!bits.a && bits.b == -14 && bits.d == 43);
    u.w = 0x12345678;
    CHECK(u.c[0] == 0x78 && u.c[3] == 0x12);
    CHECK((v >> 63) == 1 && (unsigned)-1 > 1 && (char)255 == -1);
    CHECK((-17 % 5) == -2 && -9 / 2 == -4 && (~0U >> 30) == 3);
    CHECK((3 | 4 ^ 1 & 7) == 7 && (8 >> 1 + 1) == 2);
    CHECK(blue == 6 && SQUARE(blue + 1) == 49);
    i = 0;
    j = 0;
    CHECK(!i || ++j);
    CHECK(!(i && ++j) && j == 0);
    k = (i++, j++, i + j);
    CHECK(k == 2);
    arr[i++][0] += 3;
    CHECK(arr[1][0] == 5 && i == 2);
    s = 0;
    for (i = 0; i < 10; ++i) {
        switch (i) {
        case 0:
            continue;
        case 1:
        case 2:
            s += 10;
            break;
        case 3:
            s++;
        default:
            s += 2;
        }
        if (i == 6)
            break;
    }
    CHECK(s == 29);
    do {
        --s;
    } while (s > 20);
    goto skip;
    s = -1;
skip:
    CHECK(s == 20);
    {
        int s = 42;
        CHECK(s == 42);
    }
    CHECK(s == 20);
    printf("core ok\n");
    return 0;
}
