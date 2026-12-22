/* A terminal ray tracer. Run with an optional column count. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    double x, y, z;
} Vec;

typedef struct {
    Vec center;
    double radius, shade, mirror;
} Ball;

static Ball scene[] = {{{-1.25, -.1, 3.7}, .9, .95, .25},
                       {{.72, .2, 4.8}, 1.2, .45, .65},
                       {{1.85, -.44, 2.8}, .56, .9, .14},
                       {{-.1, -.66, 2.45}, .34, .7, .5}};
static Vec light = {-3, 6, 1};
static char ramp[] = " .,:;irsXA253hMHGS#9B&@";
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define EPS .0001

Vec vec(x, y, z)
double x, y, z;
{
    Vec v;
    v.x = x;
    v.y = y;
    v.z = z;
    return v;
}

Vec add(a, b)
Vec a, b;
{
    return vec(a.x + b.x, a.y + b.y, a.z + b.z);
}

Vec scale(v, k)
Vec v;
double k;
{
    return vec(v.x * k, v.y * k, v.z * k);
}

double dot(a, b)
Vec a, b;
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec unit(v)
Vec v;
{
    return scale(v, 1 / sqrt(dot(v, v)));
}

/* Return the closest sphere before the supplied distance, if any. */
Ball *hit(o, d, limit)
Vec o, d;
double *limit;
{
    Ball *b, *nearest = NULL;
    Vec delta;
    double t, h, disc;
    for (b = scene; b < scene + COUNT(scene); b++) {
        delta = add(b->center, scale(o, -1));
        h = dot(delta, d);
        disc = h * h - dot(delta, delta) + b->radius * b->radius;
        if (disc < 0)
            continue;
        t = h - sqrt(disc);
        if (t > EPS && t < *limit) {
            *limit = t;
            nearest = b;
        }
    }
    return nearest;
}

double trace(o, d, depth)
Vec o, d;
int depth;
{
    double t = d.y < 0 ? (-1 - o.y) / d.y : 1e6;
    Ball *b = hit(o, d, &t);
    Vec p, n, l, r;
    double albedo, mirror, dist, diffuse, specular, value;
    if (t > 80)
        return .12 + .45 * d.y;
    p = add(o, scale(d, t));
    if (b) {
        n = unit(add(p, scale(b->center, -1)));
        albedo = b->shade;
        mirror = b->mirror;
    } else {
        n = vec(0, 1, 0);
        albedo = ((int)floor(p.x) + (int)floor(p.z)) & 1 ? .25 : .85;
        mirror = .12;
    }
    p = add(p, scale(n, EPS));
    l = add(light, scale(p, -1));
    dist = sqrt(dot(l, l));
    l = unit(l);
    r = add(d, scale(n, -2 * dot(n, d)));
    diffuse = dot(n, l);
    specular = dot(r, l);
    value = .11 * albedo;
    if (diffuse > 0 && !hit(p, l, &dist)) {
        value += albedo * diffuse;
        if (specular > 0)
            value += pow(specular, 48);
    }
    if (depth > 0)
        value = (1 - mirror) * value + mirror * trace(p, r, depth - 1);
    return value;
}

main(argc, argv) int argc;
char **argv;
{
    int x, y, i, j, w = argc > 1 ? atoi(argv[1]) : 96;
    Vec eye = vec(0, .55, -3), dir;
    double v;
    if (w < 16 || w > 512)
        return 1;
    for (y = 0; y < w / 3; y++) {
        for (x = 0; x < w; x++) {
            v = 0;
            for (i = 0; i < 2; i++)
                for (j = 0; j < 2; j++) {
                    dir = vec((x + .5 * i) / w - .5, .24 - 2 * (y + .5 * j) / w, 1);
                    v += .25 * trace(eye, unit(dir), 3);
                }
            putchar(ramp[(int)((v > 1 ? 1 : v < 0 ? 0 : v) * (strlen(ramp) - 1))]);
        }
        putchar('\n');
    }
    return 0;
}
