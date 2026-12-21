// newlib has no timegm(); force-included into implot.cpp on Switch (see MarathonRecomp/CMakeLists.txt).
#pragma once

#include <time.h>

// UTC broken-down time -> seconds since epoch (days-from-civil, proleptic Gregorian).
static inline time_t timegm(struct tm* t)
{
    long long y = t->tm_year + 1900LL + t->tm_mon / 12;
    int m = t->tm_mon % 12;
    if (m < 0) { m += 12; y--; }
    y -= m < 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    long long doy = (153 * (m + (m > 1 ? -2 : 10)) + 2) / 5 + t->tm_mday - 1;
    long long days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return (time_t)(((days * 24 + t->tm_hour) * 60 + t->tm_min) * 60 + t->tm_sec);
}
