#pragma once
#include <stddef.h>
typedef long time_t;
typedef unsigned long clock_t;
#define CLOCKS_PER_SEC 1000000L

struct tm {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
    long tm_gmtoff;
    char *tm_zone;
};

time_t time(time_t *), mktime(struct tm *);
clock_t clock(void);
double difftime(time_t, time_t);
struct tm *localtime(const time_t *), *gmtime(const time_t *);
char *asctime(const struct tm *), *ctime(const time_t *);
size_t strftime(char *, size_t, const char *, const struct tm *);
