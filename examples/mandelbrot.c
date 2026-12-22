#include <stdio.h>

// Fixed-point coordinates use 1024 units per whole number.
char shade(int cx, int cy) {
    int x = 0, y = 0;
    char *palette = " .:-=+*#%@";
    for (int i = 0; i < 40; ++i) {
        int xx = x * x, yy = y * y;
        if (xx + yy > 4 * 1024 * 1024)
            return palette[i < 9 ? i : 9];
        y = 2 * x * y / 1024 + cy;
        x = (xx - yy) / 1024 + cx;
    }
    return ' ';
}

int main(void) {
    for (int row = -15; row <= 15; ++row) {
        for (int col = -55; col <= 24; ++col)
            putchar(shade(col * 40, row * 80));
        putchar('\n');
    }
    return 0;
}
