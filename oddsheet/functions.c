/* Scalar and bounded range functions for OpenFormula. */
#include "calc.h"
#include <regex.h>
#define IS(s) (!strcasecmp(name,s))
static const char *names[] = {
    "TRUE",
    "FALSE",
    "TODAY",
    "DATE",
    "YEAR",
    "MONTH",
    "DAY",
    "HOUR",
    "MINUTE",
    "SECOND",
    "TIME",
    "DAYS",
    "WEEKDAY",
    "ISBLANK",
    "ISNUMBER",
    "ISTEXT",
    "ISLOGICAL",
    "NOT",
    "AND",
    "OR",
    "IF",
    "IFERROR",
    "IFNA",
    "ABS",
    "ROUND",
    "ROUNDUP",
    "ROUNDDOWN",
    "TRUNC",
    "INT",
    "SIGN",
    "SQRT",
    "EXP",
    "LN",
    "LOG10",
    "LOG",
    "POWER",
    "MOD",
    "PI",
    "SIN",
    "COS",
    "TAN",
    "ASIN",
    "ACOS",
    "ATAN",
    "SINH",
    "COSH",
    "TANH",
    "RADIANS",
    "DEGREES",
    "FACT",
    "COMBIN",
    "PERMUT",
    "QUOTIENT",
    "SUM",
    "AVERAGE",
    "MIN",
    "MAX",
    "COUNT",
    "COUNTA",
    "COUNTBLANK",
    "PRODUCT",
    "SUMSQ",
    "MEDIAN",
    "STDEV",
    "STDEVP",
    "VAR",
    "VARP",
    "LARGE",
    "SMALL",
    "PERCENTILE",
    "LEN",
    "LEFT",
    "RIGHT",
    "MID",
    "LOWER",
    "UPPER",
    "TRIM",
    "CONCATENATE",
    "CONCAT",
    "REPT",
    "SUBSTITUTE",
    "FIND",
    "SEARCH",
    "EXACT",
    "VALUE",
    "T",
    "N",
    "VLOOKUP",
    "HLOOKUP",
    "INDEX",
    "MATCH",
    "SUMIF",
    "COUNTIF",
    "AVERAGEIF",
    "SUMIFS",
    "COUNTIFS",
    "AVERAGEIFS",
    "PMT",
    "PV",
    "FV",
    "NPER",
    "NPV",
    "DSUM",
    "DCOUNT",
    "DCOUNTA",
    "DAVERAGE",
    "DMIN",
    "DMAX",
    "DPRODUCT",
    "DGET",
    "DVAR",
    "DVARP",
    "DSTDEV",
    "DSTDEVP",
    "EDATE",
    "EOMONTH",
    "DATEVALUE",
    "TIMEVALUE",
    "ATAN2",
    "GCD",
    "LCM",
    "EVEN",
    "ODD",
    "ISODD",
    "ISEVEN",
    "CHAR",
    "CODE",
    "REPLACE",
    "MINIFS",
    "MAXIFS",
    "SUMPRODUCT",
    NULL
};
int calc_known(const char *name)
{
    int i;
    for (i = 0; names[i]; i++)
        if (IS(names[i]))
            return 1;
    return calc_extra_known(name);
}

static Val fail(Parser *p, int e)
{
    bad(p, e);
    return val_num(0);
}

static Val checked(Parser *p, double x)
{
    return finite_number(x) ? val_num(x) : fail(p, E_NUM);
}

static int args(Parser *p, Val *a, int max)
{
    int n = 0;
    if (take(p, ')'))
        return 0;
    do {
        if (n == max) {
            bad(p, E_VALUE);
            return n;
        }
        a[n++] = expr(p);
    } while (!p->err && take(p, ';'));
    if (!take(p, ')'))
        bad(p, E_VALUE);
    return n;
}

static int nargs(Parser *p, double *a, int max)
{
    Val v[8];
    int n, i;
    n = args(p, v, max);
    for (i = 0; i < n; i++)
        a[i] = as_num(p, v[i]);
    return n;
}

static int need(Parser *p, int n, int lo, int hi)
{
    if (n < lo || n > hi)
        bad(p, E_VALUE);
    return !p->err;
}

static int integer(Parser *p, double x, int lo, int hi)
{
    if (!(x >= lo && x <= hi)) {
        bad(p, E_VALUE);
        return lo;
    }
    return (int) x;
}

static int range_arg(Parser *p, Range *r)
{
    Val v;
    if (!argument(p, r, &v)) {
        bad(p, E_VALUE);
        return 0;
    }
    return range_size(p, r) > 0 && !p->err;
}

static int sep(Parser *p)
{
    if (!take(p, ';'))
        bad(p, E_VALUE);
    return !p->err;
}

static int close_arg(Parser *p)
{
    if (!take(p, ')'))
        bad(p, E_VALUE);
    return !p->err;
}

static Val at(Parser *p, Range *r, int i)
{
    int w = r->c2 - r->c + 1;
    return calc_cell(p, r->sh, r->r + i / w, r->c + i % w);
}

static int same(Range *a, Range *b)
{
    return a->r2 - a->r == b->r2 - b->r && a->c2 - a->c == b->c2 - b->c;
}

static int cmpnum(const void *a, const void *b)
{
    double x = *(const double*) a, y = *(const double*) b;
    return x < y ? -1 : x > y;
}

static int aggregate_name(const char *name)
{
    return IS("SUM") || IS("AVERAGE") || IS("MIN") || IS("MAX") || IS("COUNT") || IS("COUNTA") || IS("COUNTBLANK") ||
        IS("PRODUCT") || IS("SUMSQ") || IS("MEDIAN") || IS("STDEV") || IS("STDEVP") || IS("VAR") || IS("VARP") ||
        IS("LARGE") || IS("SMALL") || IS("PERCENTILE") || IS("NPV");
}

static Val aggregate(Parser *p, const char *name)
{
    Range r;
    Val v;
    double *vec = NULL, sum = 0, product = 1, squares = 0, mean = 0, m2 = 0, lo = 0, hi = 0, x, delta, k = 0, rate = 0,
           discount = 1, result = 0;
    int n = 0, all = 0, blank = 0, cap = 0, i, j, num, range, ordered = IS("MEDIAN") || IS("LARGE") || IS("SMALL") ||
        IS("PERCENTILE"), ranked = IS("LARGE") || IS("SMALL") || IS("PERCENTILE"), npv = IS("NPV");
    if (npv) {
        rate = as_num(p, expr(p));
        if (rate <= -1)
            bad(p, E_NUM);
        sep(p);
    }
    if (!take(p, ')')) {
        do {
            range = argument(p, &r, &v);
            if (p->err)
                break;
            num = range ? range_size(p, &r) : 1;
            for (i = 0; i < num && !p->err; i++) {
                if (range)
                    v = at(p, &r, i);
                if (v.kind == V_BLANK || (v.kind == V_TEXT && !*v.s))
                    blank++;
                if (v.kind != V_BLANK)
                    all++;
                if (v.kind != V_NUM && v.kind != V_BOOL)
                    continue;
                x = v.n;
                if (n >= MAX_RANGE) {
                    bad(p, E_LIMIT);
                    break;
                }
                if (!n || x < lo)
                    lo = x;
                if (!n || x > hi)
                    hi = x;
                n++;
                sum += x;
                product *= x;
                squares += x*x;
                delta = x - mean;
                mean += delta / n;
                m2 += delta*(x - mean);
                if (npv) {
                    discount *= 1 + rate;
                    if (!discount)
                        bad(p, E_NUM);
                    else
                        result += x / discount;
                }
                if (ordered) {
                    if (n > cap) {
                        cap = cap ? cap*2 : 64;
                        vec = realloc(vec, cap*sizeof *vec);
                        if (!vec)
                            abort();
                    }
                    vec[n - 1] = x;
                }
            }
            if (ranked) {
                if (sep(p))
                    k = as_num(p, expr(p));
                break;
            }
        } while (!p->err && take(p, ';'));
        close_arg(p);
    }
    if (!p->err) {
        if (IS("SUM"))
            result = sum;
        else if (IS("COUNT"))
            result = n;
        else if (IS("COUNTA"))
            result = all;
        else if (IS("COUNTBLANK"))
            result = blank;
        else if (IS("MIN"))
            result = lo;
        else if (IS("MAX"))
            result = hi;
        else if (IS("PRODUCT"))
            result = n ? product : 0;
        else if (IS("SUMSQ"))
            result = squares;
        else if (IS("AVERAGE") || IS("VAR") || IS("VARP") || IS("STDEV") || IS("STDEVP")) {
            j = (IS("VAR") || IS("STDEV"));
            if (n <= j)
                bad(p, E_DIV);
            else if (IS("AVERAGE"))
                result = mean;
            else {
                result = m2 / (n - j);
                if (IS("STDEV") || IS("STDEVP"))
                    result = sqrt(result);
            }
        } else if (ordered) {
            if (!n)
                bad(p, E_NUM);
            else {
                qsort(vec, n, sizeof *vec, cmpnum);
                if (IS("MEDIAN"))
                    result = vec[(n - 1) / 2] / 2 + vec[n / 2] / 2;
                else if (IS("PERCENTILE")) {
                    if (k < 0 || k > 1)
                        bad(p, E_NUM);
                    else {
                        x = k*(n - 1);
                        i = (int) x;
                        result = vec[i] + (i + 1 < n ? (x - i)*(vec[i + 1] - vec[i]) : 0);
                    }
                } else {
                    i = integer(p, k, 1, n);
                    result = vec[IS("LARGE") ? n - i : i - 1];
                }
            }
        }
    }
    free(vec);
    return checked(p, result);
}

/* Text positions count UTF-8 code points, not bytes. */
static size_t offset(const char *s, int n)
{
    size_t i = 0;
    while (s[i] && n > 0) {
        i++;
        while (((unsigned char) s[i]&0xc0) == 0x80)
            i++;
        n--;
    }
    return i;
}

static int length(const char *s)
{
    int n = 0;
    size_t i;
    for (i = 0; s[i]; i++)
        if (((unsigned char) s[i]&0xc0) != 0x80)
            n++;
    return n;
}

static int text_name(const char *name)
{
    return IS("LEN") || IS("LEFT") || IS("RIGHT") || IS("MID") || IS("LOWER") || IS("UPPER") || IS("TRIM") ||
        IS("CONCATENATE") || IS("CONCAT") || IS("REPT") || IS("SUBSTITUTE") || IS("FIND") || IS("SEARCH") || IS("EXACT") ||
        IS("VALUE") || IS("T") || IS("N") || IS("REPLACE") || IS("CHAR") || IS("CODE") || IS("DATEVALUE") ||
        IS("TIMEVALUE");
}

static Val textfn(Parser *p, const char *name)
{
    Val a[8], v;
    Range r;
    Buf b = {0};
    const char *s, *t, *u, *q;
    char *end, ch;
    size_t start, z;
    int n, i, j, k, len, occ = 0, space = 0, range, num;
    double x;
    if (IS("CONCATENATE") || IS("CONCAT")) {
        if (!take(p, ')')) {
            do {
                range = argument(p, &r, &v);
                if (p->err)
                    break;
                num = range ? range_size(p, &r) : 1;
                for (i = 0; i < num && !p->err; i++) {
                    if (range)
                        v = at(p, &r, i);
                    str(&b, as_text(p, v));
                    if (b.n > MAX_TEXT)
                        bad(p, E_LIMIT);
                }
            } while (!p->err && take(p, ';'));
            close_arg(p);
        }
        return own_text(p, &b);
    }
    n = args(p, a, 4);
    if (!need(p, n, 1, 4))
        return val_blank();
    s = as_text(p, a[0]);
    len = length(s);
    if (IS("DATEVALUE") || IS("TIMEVALUE")) {
        if (!need(p, n, 1, 1))
            return val_blank();
        if (IS("DATEVALUE")) {
            if (!date_value(p->b, s, &x))
                return fail(p, E_VALUE);
            return val_num(floor(x));
        }
        /* ISO clock text, rather than locale-dependent parsing. */
        {
            int hh, mm, ss = 0, used = 0;
            if (sscanf(s, "%d:%d:%d%n", &hh, &mm, &ss, &used) != 3) {
                ss = 0;
                used = 0;
                if (sscanf(s, "%d:%d%n", &hh, &mm, &used) != 2)
                    return fail(p, E_VALUE);
            }
            if (!used || s[used] || hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 59)
                return fail(p, E_VALUE);
            return val_num((hh*3600 + mm*60 + ss) / 86400.0);
        }
    }
    if (IS("CHAR")) {
        if (!need(p, n, 1, 1))
            return val_blank();
        i = integer(p, as_num(p, a[0]), 9, 126);
        if (p->err || (i < 32 && i != 9 && i != 10 && i != 13))
            return fail(p, E_VALUE);
        ch = (char) i;
        add(&b, &ch, 1);
        return own_text(p, &b);
    }
    if (IS("CODE")) {
        if (!need(p, n, 1, 1) || !*s || ((unsigned char)*s < 32 && *s != 9 && *s != 10 && *s != 13) ||
            (unsigned char)*s > 126)
            return fail(p, E_VALUE);
        return val_num((unsigned char)*s);
    }
    if (IS("REPLACE")) {
        if (!need(p, n, 4, 4))
            return val_blank();
        i = integer(p, as_num(p, a[1]), 1, MAX_TEXT);
        j = integer(p, as_num(p, a[2]), 0, MAX_TEXT);
        start = offset(s, i - 1);
        z = offset(s + start, j);
        add(&b, s, start);
        str(&b, as_text(p, a[3]));
        str(&b, s + start + z);
        return own_text(p, &b);
    }
    if (IS("N")) {
        if (!need(p, n, 1, 1))
            return val_blank();
        return val_num(a[0].kind == V_TEXT ? 0 : a[0].n);
    }
    if (IS("T")) {
        if (!need(p, n, 1, 1))
            return val_blank();
        return a[0].kind == V_TEXT ? a[0] : val_text("");
    }
    if (IS("LEN")) {
        need(p, n, 1, 1);
        return val_num(len);
    }
    if (IS("VALUE")) {
        need(p, n, 1, 1);
        errno = 0;
        x = strtod(s, &end);
        if (end == s || errno)
            return fail(p, E_VALUE);
        while (isspace((unsigned char)*end))
            end++;
        if (*end)
            return fail(p, E_VALUE);
        return checked(p, x);
    }
    if (IS("EXACT")) {
        if (!need(p, n, 2, 2))
            return val_blank();
        return val_bool(!strcmp(s, as_text(p, a[1])));
    }
    if (IS("LEFT") || IS("RIGHT") || IS("MID")) {
        if (!need(p, n, IS("MID") ? 3 : 1, IS("MID") ? 3 : 2))
            return val_blank();
        i = 0;
        j = n > 1 ? integer(p, as_num(p, a[1]), 0, MAX_TEXT) : 1;
        if (IS("MID")) {
            i = j - 1;
            j = integer(p, as_num(p, a[2]), 0, MAX_TEXT);
            if (i < 0)
                return fail(p, E_VALUE);
        } else if (IS("RIGHT"))
            i = len > j ? len - j : 0;
        start = offset(s, i);
        z = offset(s + start, j);
        add(&b, s + start, z);
    } else if (IS("LOWER") || IS("UPPER") || IS("TRIM")) {
        if (!need(p, n, 1, 1))
            return val_blank();
        for (; *s; s++) {
            if (IS("TRIM") && *s == ' ') {
                if (b.n)
                    space = 1;
                continue;
            }
            if (space) {
                str(&b, " ");
                space = 0;
            }
            ch = (char)(IS("UPPER") ? toupper((unsigned char)*s) : IS("LOWER") ? tolower((unsigned char)*s) : (unsigned char)*s);
            add(&b, &ch, 1);
        }
    } else if (IS("REPT")) {
        if (!need(p, n, 2, 2))
            return val_blank();
        i = integer(p, as_num(p, a[1]), 0, MAX_TEXT);
        if ((double) strlen(s)*i > MAX_TEXT)
            return fail(p, E_LIMIT);
        while (i-- > 0)
            str(&b, s);
    } else if (IS("SUBSTITUTE")) {
        if (!need(p, n, 3, 4))
            return val_blank();
        t = as_text(p, a[1]);
        u = as_text(p, a[2]);
        k = n == 4 ? integer(p, as_num(p, a[3]), 1, MAX_TEXT) : 0;
        if (!*t)
            return val_text(s);
        z = strlen(t);
        while ((q = strstr(s, t)) != NULL && !p->err) {
            add(&b, s, q - s);
            occ++;
            if (!k || k == occ)
                str(&b, u);
            else
                add(&b, q, z);
            s = q + z;
            if (b.n > MAX_TEXT)
                bad(p, E_LIMIT);
        }
        str(&b, s);
    } else if (IS("FIND") || IS("SEARCH")) {
        if (!need(p, n, 2, 3))
            return val_blank();
        t = as_text(p, a[1]);
        i = n == 3 ? integer(p, as_num(p, a[2]), 1, MAX_TEXT) : 1;
        if (i > length(t) + 1)
            return fail(p, E_VALUE);
        if (IS("SEARCH") && strpbrk(s, "*?~"))
            return fail(p, E_UNSUPPORTED);
        q = t + offset(t, i - 1);
        z = strlen(s);
        for (; ; q++) {
            if (!(IS("FIND") ? strncmp(q, s, z) : strncasecmp(q, s, z))) {
                j = 0;
                for (u = t; u < q; u++)
                    if (((unsigned char)*u&0xc0) != 0x80)
                        j++;
                return val_num(j + 1);
            }
            if (!*q)
                break;
        }
        return fail(p, E_VALUE);
    }
    return own_text(p, &b);
}

/* Wildcards are opt-in through the workbook calculation settings.
 * Regular expressions use the portable POSIX ERE subset. */
static int pattern_mode(Parser *p)
{
    Book *b = p->b;
    size_t i;
    const char *w, *r, *whole;
    if (p->pattern_cached)
        return p->pattern_mode;
    p->pattern_cached = 1;
    p->pattern_mode = -1;
    p->regex_whole = 1;
    for (i = 0; i < b->tree.count; i++)
        if (b->tree.n[i].kind == XN_ELEMENT && !strcmp(b->tree.n[i].name, T("calculation-settings"))) {
            w = xml_attr(&b->tree.n[i], T("use-wildcards"));
            r = xml_attr(&b->tree.n[i], T("use-regular-expressions"));
            whole = xml_attr(&b->tree.n[i], T("search-criteria-must-apply-to-whole-cell"));
            if (whole && !strcmp(whole, "false"))
                p->regex_whole = 0;
            if (w && !strcmp(w, "true") && r && !strcmp(r, "false"))
                p->pattern_mode = 1;
            if (w && !strcmp(w, "false") && r && !strcmp(r, "false"))
                p->pattern_mode = 0;
            if ((!w || !strcmp(w, "false")) && r && !strcmp(r, "true"))
                p->pattern_mode = 2;
            break;
        }
    return p->pattern_mode;
}

static const char *nextchar(const char *s)
{
    if (*s) {
        s++;
        while (((unsigned char)*s&0xc0) == 0x80)
            s++;
    }
    return s;
}

static int wildmatch(Parser *p, const char *pat, const char *text)
{
    const char *star = NULL, *retry = NULL, *q, *t;
    size_t n;
    unsigned long steps = 0;
    while (*text) {
        if (++steps > 1000000UL) {
            bad(p, E_LIMIT);
            return 0;
        }
        if (*pat == '*') {
            star = ++pat;
            retry = text;
            continue;
        }
        if (*pat == '?') {
            pat++;
            text = nextchar(text);
            continue;
        }
        q = pat;
        if (*q == '~' && (q[1] == '*' || q[1] == '?' || q[1] == '~'))
            q++;
        t = nextchar(text);
        n = nextchar(q) - q;
        if (n && (size_t)(t - text) == n && !strncasecmp(q, text, n)) {
            pat = q + n;
            text = t;
            continue;
        }
        if (!star || !*retry)
            return 0;
        retry = nextchar(retry);
        text = retry;
        pat = star;
    }
    while (*pat == '*')
        pat++;
    return !*pat;
}

/* A small per-evaluation cache avoids compiling a regex once per
 * database record. Limit memory even for formulas with many criteria. */
#define REG_CACHE 4
typedef struct {
    char *pat;
    regex_t re;
} RegexEntry;
typedef struct {
    RegexEntry e[REG_CACHE];
    int next;
} RegexCache;
void calc_patterns_free(Parser *p)
{
    RegexCache *cache = p->regex_cache;
    int i;
    if (!cache)
        return;
    for (i = 0; i < REG_CACHE; i++)
        if (cache->e[i].pat) {
            regfree(&cache->e[i].re);
            free(cache->e[i].pat);
        }
    free(cache);
    p->regex_cache = NULL;
}

static int regex_equal(Parser *p, const char *pat, const char *text)
{
    RegexCache *cache = p->regex_cache;
    RegexEntry *entry = NULL;
    regmatch_t m;
    int e, i;
    const char *s;
    if (strlen(pat) > 256 || strlen(text) > MAX_TEXT) {
        bad(p, E_LIMIT);
        return 0;
    }
    if (!cache) {
        cache = xmalloc(sizeof *cache);
        memset(cache, 0, sizeof *cache);
        p->regex_cache = cache;
    }
    for (i = 0; i < REG_CACHE; i++)
        if (cache->e[i].pat && !strcmp(pat, cache->e[i].pat)) {
            entry = &cache->e[i];
            break;
        }
    if (!entry) {
        /* Avoid backreferences and non-POSIX extensions. */
        for (s = pat; *s; s++)
            if (*s == '\\' && s[1]) {
                s++;
                if (isdigit((unsigned char)*s) || isalpha((unsigned char)*s)) {
                    bad(p, E_UNSUPPORTED);
                    return 0;
                }
            }
        entry = &cache->e[cache->next];
        cache->next = (cache->next + 1) % REG_CACHE;
        if (entry->pat) {
            regfree(&entry->re);
            free(entry->pat);
            entry->pat = NULL;
        }
        if (regcomp(&entry->re, pat, REG_EXTENDED | REG_ICASE)) {
            bad(p, E_VALUE);
            return 0;
        }
        entry->pat = xs(pat);
    }
    e = regexec(&entry->re, text, 1, &m, 0);
    if (e && e != REG_NOMATCH) {
        bad(p, E_VALUE);
        return 0;
    }
    return !e && (!p->regex_whole || (m.rm_so == 0 && (size_t) m.rm_eo == strlen(text)));
}

static int pattern_equal(Parser *p, Val v, Val key)
{
    int mode;
    if (key.kind != V_TEXT)
        return !val_compare(v, key, 0);
    mode = pattern_mode(p);
    if (mode == 2) {
        if (v.kind == V_BLANK)
            v = val_text("");
        return v.kind == V_TEXT && regex_equal(p, key.s, v.s);
    }
    if (!strpbrk(key.s, "*?~[](){}|\\^$"))
        return !val_compare(v, key, 0);
    if (mode < 0) {
        bad(p, E_UNSUPPORTED);
        return 0;
    }
    if (!mode)
        return !val_compare(v, key, 0);
    if (v.kind == V_BLANK)
        v = val_text("");
    return v.kind == V_TEXT && wildmatch(p, key.s, v.s);
}

static Val lookup(Parser *p, const char *name)
{
    Range r;
    Val key, v;
    int n, i, j, idx, mode = 1, found = -1, cmp, w, h, vertical = IS("VLOOKUP");
    double x;
    if (IS("INDEX")) {
        if (!range_arg(p, &r) || !sep(p))
            return val_blank();
        i = integer(p, as_num(p, expr(p)), 1, r.r2 - r.r + 1);
        j = 1;
        if (take(p, ';'))
            j = integer(p, as_num(p, expr(p)), 1, r.c2 - r.c + 1);
        close_arg(p);
        return calc_cell(p, r.sh, r.r + i - 1, r.c + j - 1);
    }
    key = expr(p);
    if (!sep(p) || !range_arg(p, &r))
        return val_blank();
    w = r.c2 - r.c + 1;
    h = r.r2 - r.r + 1;
    if (IS("MATCH")) {
        if (w > 1 && h > 1)
            return fail(p, E_VALUE);
        n = w*h;
        if (take(p, ';')) {
            x = as_num(p, expr(p));
            mode = integer(p, x, -1, 1);
        }
        idx = 0;
    } else {
        if (!sep(p))
            return val_blank();
        idx = integer(p, as_num(p, expr(p)), 1, vertical ? w : h) - 1;
        if (take(p, ';'))
            mode = as_num(p, expr(p)) != 0;
        n = vertical ? h : w;
    }
    if (!close_arg(p))
        return val_blank();
    for (i = 0; i < n && !p->err; i++) {
        v = IS("MATCH") ? at(p, &r, i) : calc_cell(p, r.sh, r.r + (vertical ? i : 0), r.c + (vertical ? 0 : i));
        cmp = val_compare(v, key, 0);
        if (!mode) {
            if (pattern_equal(p, v, key)) {
                found = i;
                break;
            }
        } else if ((mode > 0 && cmp <= 0) || (mode < 0 && cmp >= 0))
            found = i;
        else
            break;
    }
    if (found < 0)
        return fail(p, E_NA);
    if (IS("MATCH"))
        return val_num(found + 1);
    return calc_cell(p, r.sh, r.r + (vertical ? found : idx), r.c + (vertical ? idx : found));
}

/* Literal or explicitly enabled wildcard equality and relational criteria. */
static int matches(Parser *p, Val v, Val crit)
{
    const char *s;
    char *end;
    int op = 0, c;
    double x;
    if (crit.kind == V_TEXT) {
        s = crit.s;
        if (!strncmp(s, "<=", 2)) {
            op = 1;
            s += 2;
        } else if (!strncmp(s, ">=", 2)) {
            op = 2;
            s += 2;
        } else if (!strncmp(s, "<>", 2)) {
            op = 3;
            s += 2;
        } else if (*s == '<') {
            op = 4;
            s++;
        } else if (*s == '>') {
            op = 5;
            s++;
        } else if (*s == '=')
            s++;
        x = strtod(s, &end);
        if (*s && !*end && finite_number(x))
            crit = val_num(x);
        else
            crit = val_text(s);
    }
    if (crit.kind == V_TEXT && !*crit.s && v.kind == V_BLANK)
        v = val_text("");
    if (crit.kind == V_NUM && v.kind == V_TEXT)
        return op == 3;
    if (crit.kind == V_TEXT && (op == 0 || op == 3)) {
        c = pattern_equal(p, v, crit);
        return op == 3 ? !c : c;
    }
    c = val_compare(v, crit, 0);
    return op == 1 ? c <= 0 : op == 2 ? c >= 0 : op == 3 ? c != 0 : op == 4 ? c < 0 : op == 5 ? c > 0 : c == 0;
}

static Val conditional(Parser *p, const char *name)
{
    Range data, r[16];
    Val crit[16], v;
    int multi = IS("SUMIFS") || IS("COUNTIFS") || IS("AVERAGEIFS") || IS("MINIFS") || IS("MAXIFS"),
        countonly = IS("COUNTIF") || IS("COUNTIFS"), average = IS("AVERAGEIF") || IS("AVERAGEIFS"), n = 0, i, j, k,
        matched = 0, numeric = 0;
    double sum = 0, lo = 0, hi = 0;
    if (multi && !countonly) {
        if (!range_arg(p, &data) || !sep(p))
            return val_blank();
    }
    do {
        if (n == 16)
            return fail(p, E_LIMIT);
        if (!range_arg(p, &r[n]) || !sep(p))
            return val_blank();
        crit[n++] = expr(p);
    } while (multi && !p->err && take(p, ';'));
    if (!multi) {
        data = r[0];
        if (!countonly && take(p, ';')) {
            if (!range_arg(p, &data))
                return val_blank();
        }
    } else if (countonly)
        data = r[0];
    if (!close_arg(p))
        return val_blank();
    for (j = 0; j < n; j++)
        if (!same(&data, &r[j]))
            return fail(p, E_UNSUPPORTED);
    k = range_size(p, &data);
    for (i = 0; i < k && !p->err; i++) {
        for (j = 0; j < n; j++)
            if (!matches(p, at(p, &r[j], i), crit[j]))
                break;
        if (j == n) {
            matched++;
            if (!countonly) {
                v = at(p, &data, i);
                if (v.kind == V_NUM || v.kind == V_BOOL) {
                    if (!numeric || v.n < lo)
                        lo = v.n;
                    if (!numeric || v.n > hi)
                        hi = v.n;
                    sum += v.n;
                    numeric++;
                }
            }
        }
    }
    if (average && !numeric)
        return fail(p, E_DIV);
    return checked(p, countonly ? matched : average ? sum / numeric : IS("MINIFS") ? lo : IS("MAXIFS") ? hi : sum);
}

static Val database(Parser *p, const char *name)
{
    Range data, criteria;
    Val field, v, header, cv;
    int col = -1, i, j, k, r, ok, match, n = 0, all = 0, nonblank = 0, cols[256], width;
    double sum = 0, prod = 1, lo = 0, hi = 0, mean = 0, m2 = 0, delta;
    Val last = val_blank();
    if (!range_arg(p, &data) || !sep(p))
        return val_blank();
    field = expr(p);
    if (!sep(p) || !range_arg(p, &criteria) || !close_arg(p))
        return val_blank();
    width = criteria.c2 - criteria.c + 1;
    if (width > 256 || criteria.r2 == criteria.r)
        return fail(p, E_UNSUPPORTED);
    if (field.kind == V_NUM)
        col = integer(p, field.n, 1, data.c2 - data.c + 1) + data.c - 1;
    else if (field.kind == V_TEXT)
        for (i = data.c; i <= data.c2; i++) {
            v = calc_cell(p, data.sh, data.r, i);
            if (v.kind == V_TEXT && !strcasecmp(v.s, field.s)) {
                col = i;
                break;
            }
        }
    if (col < 0)
        return fail(p, E_VALUE);
    for (j = 0; j < width; j++) {
        header = calc_cell(p, criteria.sh, criteria.r, criteria.c + j);
        cols[j] = -1;
        if (header.kind != V_TEXT)
            return fail(p, E_UNSUPPORTED);
        for (i = data.c; i <= data.c2; i++) {
            v = calc_cell(p, data.sh, data.r, i);
            if (v.kind == V_TEXT && !strcasecmp(v.s, header.s)) {
                cols[j] = i;
                break;
            }
        }
        if (cols[j] < 0)
            return fail(p, E_UNSUPPORTED);
    }
    for (r = data.r + 1; r <= data.r2 && !p->err; r++) {
        match = 0;
        for (k = criteria.r + 1; k <= criteria.r2 && !p->err; k++) {
            ok = 1;
            for (j = 0; j < width; j++) {
                cv = calc_cell(p, criteria.sh, k, criteria.c + j);
                if (cv.kind == V_BLANK)
                    continue;
                v = calc_cell(p, data.sh, r, cols[j]);
                if (!matches(p, v, cv)) {
                    ok = 0;
                    break;
                }
            }
            if (ok) {
                match = 1;
                break;
            }
        }
        if (!match)
            continue;
        v = calc_cell(p, data.sh, r, col);
        last = v;
        all++;
        if (v.kind != V_BLANK)
            nonblank++;
        if (v.kind != V_NUM && v.kind != V_BOOL)
            continue;
        if (!n || v.n < lo)
            lo = v.n;
        if (!n || v.n > hi)
            hi = v.n;
        n++;
        sum += v.n;
        prod *= v.n;
        delta = v.n - mean;
        mean += delta / n;
        m2 += delta*(v.n - mean);
    }
    if (IS("DGET"))
        return all == 1 ? last : fail(p, all ? E_NUM : E_VALUE);
    if (IS("DAVERAGE") && !n)
        return fail(p, E_DIV);
    if (IS("DVAR") || IS("DVARP") || IS("DSTDEV") || IS("DSTDEVP")) {
        i = IS("DVAR") || IS("DSTDEV");
        if (n <= i)
            return fail(p, E_DIV);
        delta = m2 / (n - i);
        return checked(p, (IS("DSTDEV") || IS("DSTDEVP")) ? sqrt(delta) : delta);
    }
    return checked(p, IS("DCOUNT") ? n : IS("DCOUNTA") ? nonblank : IS("DAVERAGE") ? sum / n : IS("DMIN") ? lo : IS("DMAX") ? hi : IS("DPRODUCT") ? (n ? prod : 0) : sum);
}

Val calc_function(Parser *p, const char *name)
{
    double a[8] = {0}, x, y, z, q, rate, period, payment, pv, fv, type, factor;
    int n, i, j, k, h, m, d, mi, sec, e;
    Val v;
    const char *start, *end;
    if (calc_extra_known(name))
        return calc_extra(p, name);
    if (!calc_known(name))
        return fail(p, E_UNSUPPORTED);
    if (IS("IF")) {
        x = as_num(p, expr(p));
        if (!sep(p))
            return val_blank();
        v = val_blank();
        if (x != 0)
            v = expr(p);
        else if (!skip_arg(p))
            bad(p, E_VALUE);
        if (take(p, ')'))
            return x != 0 ? v : val_bool(0);
        if (!sep(p))
            return v;
        if (x == 0)
            v = expr(p);
        else if (!skip_arg(p))
            bad(p, E_VALUE);
        close_arg(p);
        return v;
    }
    if (IS("IFERROR") || IS("IFNA")) {
        start = p->p;
        if (!skip_arg(p))
            return fail(p, E_VALUE);
        end = p->p;
        p->p = start;
        v = expr(p);
        e = p->err;
        p->p = end;
        if (e == E_UNSUPPORTED || e == E_LIMIT || e == E_CYCLE)
            return v;
        p->err = 0;
        if (!sep(p))
            return v;
        if (e && (!IS("IFNA") || e == E_NA))
            v = expr(p);
        else {
            if (!skip_arg(p))
                bad(p, E_VALUE);
            if (e)
                bad(p, e);
        }
        close_arg(p);
        return v;
    }
    if (IS("TRUE") || IS("FALSE") || IS("TODAY") || IS("PI")) {
        close_arg(p);
        if (IS("TODAY")) {
            if (!date_today(p->b, &x))
                return fail(p, E_VALUE);
            return val_num(x);
        }
        if (IS("PI"))
            return val_num(acos(-1.0));
        return val_bool(IS("TRUE"));
    }
    if (IS("ISBLANK") || IS("ISNUMBER") || IS("ISTEXT") || IS("ISLOGICAL")) {
        v = expr(p);
        close_arg(p);
        return val_bool(v.kind == (IS("ISBLANK") ? V_BLANK : IS("ISNUMBER") ? V_NUM : IS("ISTEXT") ? V_TEXT : V_BOOL));
    }
    if (IS("AND") || IS("OR")) {
        i = IS("AND");
        do {
            v = expr(p);
            x = as_num(p, v);
            i = IS("AND") ? (i && x != 0) : (i || x != 0);
        } while (!p->err && take(p, ';'));
        close_arg(p);
        return val_bool(i);
    }
    if (aggregate_name(name))
        return aggregate(p, name);
    if (text_name(name))
        return textfn(p, name);
    if (IS("VLOOKUP") || IS("HLOOKUP") || IS("MATCH") || IS("INDEX"))
        return lookup(p, name);
    if (IS("SUMIF") || IS("COUNTIF") || IS("AVERAGEIF") || IS("SUMIFS") || IS("COUNTIFS") || IS("AVERAGEIFS") ||
        IS("MINIFS") || IS("MAXIFS"))
        return conditional(p, name);
    if (IS("DSUM") || IS("DCOUNT") || IS("DCOUNTA") || IS("DAVERAGE") || IS("DMIN") || IS("DMAX") || IS("DPRODUCT") ||
        IS("DGET") || IS("DVAR") || IS("DVARP") || IS("DSTDEV") || IS("DSTDEVP"))
        return database(p, name);
    if (IS("SUMPRODUCT")) {
        Range rs[16];
        int nr = 0, len, l;
        double total = 0, prod;
        do {
            if (nr == 16 || !range_arg(p, &rs[nr]))
                return fail(p, E_VALUE);
            nr++;
        } while (take(p, ';'));
        if (!close_arg(p))
            return val_blank();
        for (i = 1; i < nr; i++)
            if (!same(&rs[0], &rs[i]))
                return fail(p, E_VALUE);
        len = range_size(p, &rs[0]);
        for (l = 0; l < len && !p->err; l++) {
            prod = 1;
            for (i = 0; i < nr; i++) {
                v = at(p, &rs[i], l);
                prod *= v.kind == V_NUM ? v.n : 0;
            }
            total += prod;
        }
        return checked(p, total);
    }
    n = nargs(p, a, 8);
    if (p->err)
        return val_blank();
    x = a[0];
    y = a[1];
    z = a[2];
    if (IS("EDATE") || IS("EOMONTH")) {
        int yy, mm, dd, days;
        double first, next;
        if (!need(p, n, 2, 2) || fabs(y) > 120000 || !date_parts(p->b, floor(x), &i, &m, &d, &h, &mi, &sec))
            return fail(p, E_VALUE);
        /* date_make applies DATE's short-year rule, so handle historical
         * dates via the serial epoch instead of silently changing century. */
        k = (i*12 + m - 1) + (int) y;
        yy = k / 12;
        mm = k % 12 + 1;
        if (yy < 1900 || yy > 9999 || mm < 1 || mm > 12)
            return fail(p, E_UNSUPPORTED);
        {
            static const int lengths[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
            days = lengths[mm] + (mm == 2 && yy % 4 == 0 && (yy % 100 != 0 || yy % 400 == 0));
        }
        dd = IS("EOMONTH") ? days : d > days ? days : d;
        if (!date_make(p->b, yy, mm, 1, &first))
            return fail(p, E_VALUE);
        next = first + dd - 1;
        return val_num(next);
    }
    if (IS("ATAN2")) {
        if (!need(p, n, 2, 2))
            return val_blank();
        if (!x && !y)
            return fail(p, E_DIV);
        return checked(p, atan2(y, x));
    }
    if (IS("GCD") || IS("LCM")) {
        double u = IS("GCD") ? 0 : 1, w, t, g;
        if (!need(p, n, 1, 8))
            return val_blank();
        for (i = 0; i < n; i++) {
            if (a[i] < 0 || a[i] > 9007199254740991.0)
                return fail(p, E_NUM);
            w = floor(a[i]);
            g = u;
            t = w;
            while (t) {
                q = fmod(g, t);
                g = t;
                t = q;
            }
            u = IS("GCD") ? g : (!g ? 0 : u / g*w);
            if (!finite_number(u) || u > 9007199254740991.0)
                return fail(p, E_NUM);
        }
        return val_num(u);
    }
    if (IS("EVEN") || IS("ODD") || IS("ISODD") || IS("ISEVEN")) {
        if (!need(p, n, 1, 1))
            return val_blank();
        q = fabs(x);
        if (IS("ISODD") || IS("ISEVEN"))
            return val_bool((fmod(floor(q), 2) != 0) == IS("ISODD"));
        q = ceil(q);
        if ((fmod(q, 2) != 0) != IS("ODD"))
            q++;
        return checked(p, x < 0 ? -q : q);
    }
    if (IS("DATE")) {
        if (!need(p, n, 3, 3) || x < 0 || x > 9999 || fabs(y) > 120000 || fabs(z) > 4000000 || !date_make(p->b, (int) x,
                (int) y, (int) z, &q))
            return fail(p, E_VALUE);
        return val_num(q);
    }
    if (IS("YEAR") || IS("MONTH") || IS("DAY") || IS("HOUR") || IS("MINUTE") || IS("SECOND")) {
        if (!need(p, n, 1, 1) || !date_parts(p->b, x, &i, &m, &d, &h, &mi, &sec))
            return fail(p, E_VALUE);
        return val_num(IS("YEAR") ? i : IS("MONTH") ? m : IS("DAY") ? d : IS("HOUR") ? h : IS("MINUTE") ? mi : sec);
    }
    if (IS("TIME")) {
        if (!need(p, n, 3, 3))
            return val_blank();
        q = x*3600 + y*60 + z;
        if (q < 0)
            return fail(p, E_NUM);
        return checked(p, fmod(q, 86400) / 86400);
    }
    if (IS("DAYS")) {
        need(p, n, 2, 2);
        return checked(p, floor(x) - floor(y));
    }
    if (IS("WEEKDAY")) {
        if (!need(p, n, 1, 2) || !date_epoch(p->b, &q))
            return fail(p, E_VALUE);
        i = (int) fmod(floor(q + x), 7);
        if (i < 0)
            i += 7;
        if (n == 1 || y == 1)
            return val_num((i + 1) % 7 + 1);
        if (y == 2)
            return val_num(i + 1);
        if (y == 3)
            return val_num(i);
        return fail(p, E_UNSUPPORTED);
    }
    if (IS("PMT") || IS("PV") || IS("FV") || IS("NPER")) {
        if (!need(p, n, 3, 5))
            return val_blank();
        rate = x;
        type = a[4];
        if (rate <= -1 || (type != 0 && type != 1))
            return fail(p, E_NUM);
        if (IS("NPER")) {
            payment = y;
            pv = z;
            fv = a[3];
            if (!rate) {
                if (!payment)
                    return fail(p, E_DIV);
                return checked(p, -(pv + fv) / payment);
            }
            factor = payment*(1 + rate*type) / rate;
            return checked(p, log((factor - fv) / (pv + factor)) / log(1 + rate));
        }
        period = y;
        q = pow(1 + rate, period);
        factor = (rate ? (q - 1) / rate : period)*(1 + rate*type);
        if (IS("PMT")) {
            if (!factor)
                return fail(p, E_DIV);
            return checked(p, -(z*q + a[3]) / factor);
        }
        if (IS("PV"))
            return checked(p, -(a[3] + z*factor) / q);
        return checked(p, -(a[3]*q + z*factor));
    }
    if (IS("ROUND") || IS("ROUNDUP") || IS("ROUNDDOWN") || IS("TRUNC")) {
        if (!need(p, n, 1, 2) || y < -15 || y > 15 || floor(y) != y)
            return fail(p, E_VALUE);
        q = pow(10, y);
        z = fabs(x)*q;
        z = IS("ROUND") ? floor(z + 0.5) : IS("ROUNDUP") ? ceil(z) : floor(z);
        return checked(p, (x < 0 ? -z : z) / q);
    }
    if (IS("POWER") || IS("MOD") || IS("QUOTIENT") || IS("COMBIN") || IS("PERMUT")) {
        if (!need(p, n, 2, 2))
            return val_blank();
        if (IS("POWER"))
            return checked(p, pow(x, y));
        if (IS("MOD") || IS("QUOTIENT")) {
            if (!y)
                return fail(p, E_DIV);
            q = x / y;
            return checked(p, IS("MOD") ? x - y*floor(q) : q < 0 ? ceil(q) : floor(q));
        }
        i = integer(p, x, 0, 100000);
        j = integer(p, y, 0, i);
        q = 1;
        for (k = 0; k < j && !p->err; k++) {
            q *= i - k;
            if (IS("COMBIN"))
                q /= k + 1;
            if (!finite_number(q))
                bad(p, E_NUM);
        }
        return checked(p, q);
    }
    if (IS("LOG")) {
        if (!need(p, n, 1, 2))
            return val_blank();
        if (n == 1)
            y = 10;
        return checked(p, log(x) / log(y));
    }
    if (!need(p, n, 1, 1))
        return val_blank();
    if (IS("NOT"))
        return val_bool(x == 0);
    if (IS("ABS"))
        q = fabs(x);
    else if (IS("INT"))
        q = floor(x);
    else if (IS("SIGN"))
        q = x < 0 ? -1 : x > 0;
    else if (IS("SQRT"))
        q = sqrt(x);
    else if (IS("EXP"))
        q = exp(x);
    else if (IS("LN"))
        q = log(x);
    else if (IS("LOG10"))
        q = log10(x);
    else if (IS("SIN"))
        q = sin(x);
    else if (IS("COS"))
        q = cos(x);
    else if (IS("TAN"))
        q = tan(x);
    else if (IS("ASIN"))
        q = asin(x);
    else if (IS("ACOS"))
        q = acos(x);
    else if (IS("ATAN"))
        q = atan(x);
    else if (IS("SINH"))
        q = sinh(x);
    else if (IS("COSH"))
        q = cosh(x);
    else if (IS("TANH"))
        q = tanh(x);
    else if (IS("RADIANS"))
        q = x*acos(-1.0) / 180;
    else if (IS("DEGREES"))
        q = x*180 / acos(-1.0);
    else if (IS("FACT")) {
        i = integer(p, x, 0, 170);
        q = 1;
        while (i > 1)
            q *= i--;
    } else
        return fail(p, E_UNSUPPORTED);
    return checked(p, q);
}
