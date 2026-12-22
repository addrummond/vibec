#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    int limit = argc > 1 ? atoi(argv[1]) : 100;
    if (limit < 2 || limit > 10000) {
        puts("Choose a limit between 2 and 10000.");
        return 1;
    }

    char composite[10001];
    for (int i = 2; i <= limit; ++i)
        composite[i] = 0;

    int count = 0;
    for (int p = 2; p <= limit; ++p) {
        if (composite[p])
            continue;
        printf("%d ", p);
        ++count;
        for (int i = p * p; i <= limit; i += p)
            composite[i] = 1;
    }
    printf("\n%d primes up to %d\n", count, limit);
    return 0;
}
