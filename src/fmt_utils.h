#ifndef FMT_UTILS_H
#define FMT_UTILS_H
// Float-to-string helper — avoids needing %f support in newlib-nano printf/vsnprintf.
// Use: char buf[12]; fmt_f(buf, sizeof(buf), myFloat, 1);
//      char buf[12]; fmt_f(buf, sizeof(buf), myFloat, 2);

#include <cstdio>
#include <cmath>

static inline char* fmt_f(char* buf, int bufsz, float v, int dec = 1)
{
    if (!std::isfinite(v)) {
        snprintf(buf, bufsz, "---");
        return buf;
    }
    bool neg = (v < 0.0f);
    if (neg) v = -v;

    int whole = (int)(v + 0.5f);                        // rounded for dec=0
    if (dec == 0) {
        snprintf(buf, bufsz, "%s%d", neg ? "-" : "", whole);
        return buf;
    }
    whole = (int)v;
    int frac;
    int scale = (dec == 2) ? 100 : 10;
    frac = (int)((v - (float)whole) * scale + 0.5f);   // round
    if (frac >= scale) { frac = 0; whole++; }           // carry

    if (dec == 2)
        snprintf(buf, bufsz, "%s%d.%02d", neg ? "-" : "", whole, frac);
    else
        snprintf(buf, bufsz, "%s%d.%d",   neg ? "-" : "", whole, frac);

    return buf;
}

#endif // FMT_UTILS_H
