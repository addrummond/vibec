struct Triple {
    int a, b, c;
};

struct Big {
    long a, b, c;
};

struct Point {
    double x, y, z;
};

struct Tiny {
    char x, y, z;
};
struct Triple triple(struct Triple, int);
struct Big large(struct Big, struct Big);
struct Point point(struct Point, float);
struct Tiny tiny(struct Tiny);
long many(int, int, int, int, int, int, int, int, char, short, int, long);
double fp(double, double, double, double, double, double, double, double, double, double);
double mixed(int, ...);
int check(void);
long records(int, ...);
