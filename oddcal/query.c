/* Dependency-free keyword/phrase matching shared by calendar and zone search. */
#include "cal.h"
#include <wchar.h>
#include <wctype.h>

int query_next(const char **query, const char **term, size_t *len, int *phrase)
{
    const char *p = *query, *s;
    while (*p && isspace((unsigned char) *p))
        p++;
    if (!*p) {
        *query = p;
        return 0;
    }
    *phrase = *p == '"';
    if (*phrase)
        p++;
    s = p;
    if (*phrase) {
        while (*p && *p != '"')
            p++;
    } else
        while (*p && !isspace((unsigned char) *p) && *p != '"')
            p++;
    *term = s;
    *len = (size_t)(p - s);
    if (*phrase && *p == '"')
        p++;
    *query = p;
    return 1;
}

/* Fast ASCII path, with libc's locale-aware wide-character case conversion
 * for UTF-8. Invalid or unavailable multibyte locales fall back to bytes. */
static int foldchar(const char *s, size_t n, wint_t *out)
{
    wchar_t wc;
    int k;
    unsigned char c = (unsigned char) *s;
    if (c < 128 || MB_CUR_MAX == 1) {
        *out = (wint_t) tolower(c);
        return 1;
    }
    k = mbtowc(&wc, s, n < MB_CUR_MAX ? n : MB_CUR_MAX);
    if (k < 1) {
        mbtowc(NULL, NULL, 0);
        *out = (wint_t) c;
        return 1;
    }
    *out = towlower((wint_t) wc);
    return k;
}

int query_contains(const char *s, const char *term, size_t n)
{
    const char *p, *a, *b;
    size_t left, avail, remaining;
    int i, j;
    wint_t x, y;
    if (!n)
        return 1;
    if (!s)
        return 0;
    for (p = s, remaining = strlen(s); remaining;) {
        a = p;
        b = term;
        left = n;
        avail = remaining;
        while (left && avail) {
            i = foldchar(a, avail, &x);
            j = foldchar(b, left, &y);
            if (x != y)
                break;
            a += i;
            avail -= i;
            b += j;
            left -= j;
        }
        if (!left)
            return 1;
        i = foldchar(p, remaining, &x);
        p += i;
        remaining -= i;
    }
    return 0;
}

int query_all(const char *q, const char *a, const char *b, const char *c)
{
    const char *term;
    size_t len;
    int phrase;
    if (!q)
        return 1;
    while (query_next(&q, &term, &len, &phrase))
        if (len && !query_contains(a, term, len) && !query_contains(b, term, len) && !query_contains(c, term,
            len))
            return 0;
    return 1;
}
