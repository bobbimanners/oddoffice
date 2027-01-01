/* Gregorian calendar arithmetic, independent of time_t (including on 32-bit hosts). */
#include "sheet.h"
#include <ctype.h>
#include <math.h>
#include <time.h>
static long days(int y, int m, int d)
{
    long yy = y - 1;
    static const int before[] = {0, 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    return yy*365 + yy / 4 - yy / 100 + yy / 400 + before[m] + (m > 2 && y % 4 == 0 && (y % 100 != 0 ||
            y % 400 == 0)) + d - 1;
}

static int valid(int y, int m, int d)
{
    static const int lengths[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return y >= 1 && y <= 9999 && m >= 1 && m <= 12 && d >= 1 && d <= lengths[m] + (m == 2 && y % 4 == 0 && (y % 100 != 0 ||
            y % 400 == 0));
}

static int digits(const char **p, int n, int *v)
{
    int i;
    *v = 0;
    for (i = 0; i < n; i++) {
        if (!isdigit((unsigned char)**p))
            return 0;
        *v = *v*10 + *(*p)++ - '0';
    }
    return 1;
}

static int parse_date(const char *p, double *out)
{
    int y, m, d, h = 0, mi = 0, s = 0;
    double f = 0, scale = 0.1;
    if (!p || !digits(&p, 4, &y) || *p++ != '-' || !digits(&p, 2, &m) || *p++ != '-' || !digits(&p, 2, &d) || !valid(y, m,
            d))
        return 0;
    if (*p == 'T') {
        p++;
        if (!digits(&p, 2, &h) || *p++ != ':' || !digits(&p, 2, &mi) || *p++ != ':' || !digits(&p, 2, &s) || h > 23 ||
            mi > 59 || s > 59)
            return 0;
        if (*p == '.') {
            p++;
            if (!isdigit((unsigned char)*p))
                return 0;
            while (isdigit((unsigned char)*p)) {
                f += (*p++ - '0')*scale;
                scale *= 0.1;
            }
        }
    }
    if (*p)
        return 0;
    /* timezone-bearing timestamps intentionally unsupported */
    *out = days(y, m, d) + (h*3600 + mi*60 + s + f) / 86400;
    return 1;
}

static int scan_date_epoch(Book *b, double *epoch)
{
    size_t i;
    const char *s;
    *epoch = days(1899, 12, 30);
    for (i = 0; i < b->tree.count; i++)
        if (b->tree.n[i].kind == XN_ELEMENT && !strcmp(b->tree.n[i].name, T("null-date"))) {
            s = xml_attr(&b->tree.n[i], T("date-value"));
            return parse_date(s, epoch);
        }
    return 1;
}

/* The null-date is workbook-wide. Keep only its numeric projection (and
 * failure status), never a pointer into XML. Reparse/undo/open invalidate
 * via the same generation used by the style caches. */
int date_epoch(Book *b, double *epoch)
{
    static int enabled = -1, valid, ok;
    static Book *book;
    static XmlNode *nodes;
    static unsigned long generation;
    static double value;
    if (enabled < 0) {
        const char *v = getenv("ODDSHEET_NOCACHE");
        enabled = !(v && *v && strcmp(v, "0"));
    }
    if (!enabled) return scan_date_epoch(b, epoch);
    if (!valid || book != b || nodes != b->tree.n || generation != xml_tree_generation) {
        ok = scan_date_epoch(b, &value);
        book = b;
        nodes = b->tree.n;
        generation = xml_tree_generation;
        valid = 1;
    }
    *epoch = value;
    return ok;
}

int date_value(Book *b, const char *s, double *v)
{
    double epoch;
    if (!date_epoch(b, &epoch) || !parse_date(s, v))
        return 0;
    *v -= epoch;
    return 1;
}

int date_make(Book *b, int y, int m, int d, double *v)
{
    double epoch;
    long mm;
    if (!date_epoch(b, &epoch))
        return 0;
    if (y >= 0 && y < 1900)
        y += 1900;
    mm = (long) y*12 + m - 1;
    if (mm < 12 || mm >= 120000)
        return 0;
    y = (int)(mm / 12);
    m = (int)(mm % 12) + 1;
    *v = days(y, m, 1) + d - 1 - epoch;
    return *v + epoch >= 0 && *v + epoch < days(9999, 12, 31) + 1;
}

int date_parts(Book *b, double v, int *y, int *m, int *d, int *h, int *mi, int *s)
{
    double epoch, x;
    long day;
    int lo = 1, hi = 10000, mid, sec;
    if (!date_epoch(b, &epoch))
        return 0;
    x = v + epoch;
    if (!(x >= 0 && x < days(9999, 12, 31) + 1))
        return 0;
    day = (long) floor(x);
    sec = (int) floor((x - day)*86400 + 0.00005);
    if (sec >= 86400) {
        day++;
        sec = 0;
    }
    if (day > days(9999, 12, 31))
        return 0;
    while (hi - lo > 1) {
        mid = (hi + lo) / 2;
        if (days(mid, 1, 1) <= day)
            lo = mid;
        else
            hi = mid;
    }
    *y = lo;
    *m = 12;
    while (days(lo, *m, 1) > day)
        --*m;
    *d = (int)(day - days(lo, *m, 1)) + 1;
    *h = sec / 3600;
    *mi = sec / 60 % 60;
    *s = sec % 60;
    return 1;
}

int date_today(Book *b, double *v)
{
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    double epoch;
    if (!t || !date_epoch(b, &epoch))
        return 0;
    *v = days(t->tm_year + 1900, t->tm_mon + 1, t->tm_mday) - epoch;
    return 1;
}

int time_value(const char *p, double *v)
{
    double total = 0, n;
    char *end;
    int neg = 0, seen = 0, last = 0, k;
    if (!p)
        return 0;
    if (*p == '-') {
        neg = 1;
        p++;
    }
    if (*p++ != 'P')
        return 0;
    if (*p++ != 'T')
        return 0;
    while (*p) {
        if (!isdigit((unsigned char)*p))
            return 0;
        n = strtod(p, &end);
        if (end == p)
            return 0;
        p = end;
        k = *p == 'H' ? 1 : *p == 'M' ? 2 : *p == 'S' ? 3 : 0;
        if (!k || k <= last || !(n >= 0 && n < 1e10))
            return 0;
        if (k != 3 && floor(n) != n)
            return 0;
        last = k;
        total += n*(k == 1 ? 3600 : k == 2 ? 60 : 1);
        seen = 1;
        p++;
    }
    *v = (neg ? -total : total) / 86400;
    return seen;
}
