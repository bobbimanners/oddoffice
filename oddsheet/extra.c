/* Additional bounded, scalar OpenFormula functions. No external evaluation. */
#include "calc.h"
#include <time.h>
#include <wctype.h>
#define IS(s) (!strcasecmp(name,s))
static const char *names[] = {
    "ROW",
    "COLUMN",
    "ROWS",
    "COLUMNS",
    "CHOOSE",
    "NA",
    "ISERROR",
    "ISERR",
    "ISNA",
    "ERROR.TYPE",
    "XOR",
    "CEILING",
    "FLOOR",
    "MROUND",
    "FACTDOUBLE",
    "COMBINA",
    "PERMUTATIONA",
    "COT",
    "ACOT",
    "SEC",
    "CSC",
    "QUARTILE",
    "RANK",
    "GEOMEAN",
    "HARMEAN",
    "AVEDEV",
    "DEVSQ",
    "MODE",
    "CORREL",
    "COVAR",
    "SLOPE",
    "INTERCEPT",
    "RSQ",
    "FORECAST",
    "IRR",
    "SLN",
    "SYD",
    "EFFECT",
    "NOMINAL",
    "NOW",
    "NETWORKDAYS",
    "WORKDAY",
    "CLEAN",
    "PROPER",
    "UNICHAR",
    "UNICODE",
    "SUBTOTAL",
    NULL
};
int calc_extra_known(const char *name)
{
    int i;
    for (i = 0; names[i]; i++)
        if (IS(names[i]))
            return 1;
    return 0;
}

static Val fail(Parser *p, int e)
{
    bad(p, e);
    return val_num(0);
}

static Val checked(Parser *p, double n)
{
    return finite_number(n) ? val_num(n) : fail(p, E_NUM);
}

static int end(Parser *p)
{
    if (!take(p, ')'))
        bad(p, E_VALUE);
    return !p->err;
}

static int sep(Parser *p)
{
    if (!take(p, ';'))
        bad(p, E_VALUE);
    return !p->err;
}

static int args(Parser *p, double *a, int max)
{
    int n = 0;
    if (take(p, ')'))
        return 0;
    do {
        if (n == max) {
            bad(p, E_VALUE);
            return n;
        }
        a[n++] = as_num(p, expr(p));
    } while (!p->err && take(p, ';'));
    end(p);
    return n;
}

static int ref(Parser *p, Range *r)
{
    if (!read_range(p, r))
        bad(p, E_VALUE);
    return !p->err;
}

static Val at(Parser *p, Range *r, int i)
{
    int w = r->c2 - r->c + 1;
    return calc_cell(p, r->sh, r->r + i / w, r->c + i % w);
}

static int cmp(const void *a, const void *b)
{
    double x = *(const double *) a, y = *(const double *) b;
    return x < y ? -1 : x > y;
}

static int integer(double x, int lo, int hi)
{
    return x >= lo && x <= hi && floor(x) == x;
}

/* Collect at most MAX_RANGE numeric entries, ignoring nonnumeric references. */
static void collect(Parser *p, double **a, int *n, int *cap)
{
    Range r;
    Val v;
    int i, k, isrange = argument(p, &r, &v);
    k = isrange ? range_size(p, &r) : 1;
    for (i = 0; i < k && !p->err; i++) {
        if (isrange)
            v = at(p, &r, i);
        if (v.kind != V_NUM && (isrange || v.kind != V_BOOL))
            continue;
        if (*n == MAX_RANGE) {
            bad(p, E_LIMIT);
            break;
        }
        if (*n == *cap) {
            *cap = *cap ? *cap*2 : 32;
            *a = xrealloc(*a, *cap*sizeof **a);
        }
        (*a)[(*n)++] = v.n;
    }
}

static Val statistics(Parser *p, const char *name)
{
    double *a = NULL, k = 0, x = 0, mean = 0, m2 = 0, d, sum = 0;
    int n = 0, cap = 0, i, j, best = 1, run = 1;
    if (IS("RANK")) {
        k = as_num(p, expr(p));
        sep(p);
    }
    if (IS("RANK") || IS("QUARTILE")) {
        collect(p, &a, &n, &cap);
        if (IS("QUARTILE")) {
            sep(p);
            k = as_num(p, expr(p));
        } else if (take(p, ';'))
            x = as_num(p, expr(p));
    } else
        do {
            collect(p, &a, &n, &cap);
        } while (!p->err && take(p, ';'));
    end(p);
    if (p->err || !n) {
        free(a);
        return fail(p, E_NUM);
    }
    if (IS("RANK")) {
        j = 1;
        for (i = 0; i < n; i++)
            if (x ? a[i] < k : a[i] > k)
                j++;
        x = j;
    } else if (IS("QUARTILE") || IS("MODE")) {
        qsort(a, n, sizeof *a, cmp);
        if (IS("QUARTILE")) {
            if (!integer(k, 0, 4))
                bad(p, E_NUM);
            else {
                d = k*(n - 1) / 4;
                i = (int) d;
                x = a[i] + (i + 1 < n ? (d - i)*(a[i + 1] - a[i]) : 0);
            }
        } else {
            for (i = 1; i < n; i++) {
                run = a[i] == a[i - 1] ? run + 1 : 1;
                if (run > best) {
                    best = run;
                    x = a[i];
                }
            }
            if (best == 1)
                bad(p, E_NA);
        }
    } else {
        for (i = 0; i < n; i++) {
            d = a[i] - mean;
            mean += d / (i + 1);
            m2 += d*(a[i] - mean);
            if (IS("GEOMEAN") || IS("HARMEAN")) {
                if (a[i] <= 0) {
                    bad(p, E_NUM);
                    break;
                }
                sum += IS("GEOMEAN") ? log(a[i]) : 1 / a[i];
            }
        }
        if (IS("GEOMEAN"))
            x = exp(sum / n);
        else if (IS("HARMEAN"))
            x = n / sum;
        else if (IS("DEVSQ"))
            x = m2;
        else {
            for (i = 0; i < n; i++)
                sum += fabs(a[i] - mean);
            x = sum / n;
        }
    }
    free(a);
    return checked(p, x);
}

static Val paired(Parser *p, const char *name)
{
    Range a, b;
    Val v, w;
    int n, i, c = 0;
    double mx = 0, my = 0, xx = 0, yy = 0, xy = 0, dx, dy, x = 0, query = 0;
    if (IS("FORECAST")) {
        query = as_num(p, expr(p));
        sep(p);
    }
    if (!ref(p, &a) || !sep(p) || !ref(p, &b) || !end(p))
        return val_blank();
    if (a.r2 - a.r != b.r2 - b.r || a.c2 - a.c != b.c2 - b.c)
        return fail(p, E_VALUE);
    n = range_size(p, &a);
    for (i = 0; i < n && !p->err; i++) {
        v = at(p, &a, i);
        w = at(p, &b, i);
        if (v.kind != V_NUM || w.kind != V_NUM)
            continue;
        c++;
        dx = w.n - mx;
        dy = v.n - my;
        mx += dx / c;
        my += dy / c;
        xx += dx*(w.n - mx);
        yy += dy*(v.n - my);
        xy += dx*(v.n - my);
    }
    if (!c)
        return fail(p, E_DIV);
    if (IS("COVAR"))
        x = xy / c;
    else if (xx <= 0)
        return fail(p, E_DIV);
    else if (IS("INTERCEPT"))
        x = my - xy / xx*mx;
    else if (IS("SLOPE"))
        x = xy / xx;
    else if (IS("FORECAST"))
        x = my + xy / xx*(query - mx);
    else {
        if (yy <= 0)
            return fail(p, E_DIV);
        x = (xy / sqrt(xx)) / sqrt(yy);
        if (IS("RSQ"))
            x *= x;
    }
    return checked(p, x);
}

static Val irr(Parser *p)
{
    double *a = NULL, x = 0.1, f, df, z, scale, step;
    int n = 0, cap = 0, i, j, pos = 0, neg = 0;
    collect(p, &a, &n, &cap);
    if (take(p, ';'))
        x = as_num(p, expr(p));
    end(p);
    for (i = 0; i < n; i++) {
        if (a[i] > 0)
            pos = 1;
        if (a[i] < 0)
            neg = 1;
    }
    if (p->err || !pos || !neg || x <= -1) {
        free(a);
        return fail(p, E_NUM);
    }
    /* Horner evaluation in 1/(1+r); derivative evaluated alongside it. */
    for (j = 0; j < 80; j++) {
        z = 1 / (1 + x);
        f = a[n - 1];
        df = 0;
        scale = fabs(f);
        for (i = n - 2; i >= 0; i--) {
            df = df*z + f;
            f = f*z + a[i];
            scale = scale*z + fabs(a[i]);
        }
        if (!finite_number(f) || !finite_number(df) || !finite_number(scale))
            break;
        if (fabs(f) <= 1e-12*scale) {
            free(a);
            return checked(p, x);
        }
        if (!df)
            break;
        step = f / df / z / z;
        if (!finite_number(step))
            break;
        if (x + step <= -1)
            step = -(1 + x) / 2;
        if (x + step == x)
            break;
        x += step;
    }
    free(a);
    return fail(p, E_NUM);
}

static int weekday(double day, double epoch)
{
    double v = fmod(day + epoch, 7);
    return (int)(v < 0 ? v + 7 : v);
}

static Val workday(Parser *p, const char *name)
{
    double a, b, epoch, *hol = NULL, x;
    int n = 0, cap = 0, steps = 0, dir, count = 0, i, left, right, mid, w;
    a = floor(as_num(p, expr(p)));
    sep(p);
    b = as_num(p, expr(p));
    if (take(p, ';'))
        collect(p, &hol, &n, &cap);
    end(p);
    if (p->err || !date_epoch(p->b, &epoch) || fabs(a) > 4000000 || fabs(b) > 4000000) {
        free(hol);
        return fail(p, E_NUM);
    }
    for (i = 0; i < n; i++)
        hol[i] = floor(hol[i]);
    if (n)
        qsort(hol, n, sizeof *hol, cmp);
    b = b < 0 ? ceil(b) : floor(b);
    dir = IS("WORKDAY") ? (b < 0 ? -1 : 1) : (b < a ? -1 : 1);
    x = IS("WORKDAY") ? a + dir : a;
    while (IS("WORKDAY") ? count < fabs(b) : (dir > 0 ? x <= b : x >= b)) {
        if (++steps > MAX_RANGE) {
            bad(p, E_LIMIT);
            break;
        }
        w = weekday(x, epoch);
        left = 0;
        right = n;
        while (left < right) {
            mid = left + (right - left) / 2;
            if (hol[mid] < x)
                left = mid + 1;
            else
                right = mid;
        }
        if (w < 5 && (left == n || hol[left] != x))
            count++;
        if (IS("WORKDAY") && count == fabs(b))
            break;
        x += dir;
    }
    free(hol);
    return val_num(IS("WORKDAY") ? (b == 0 ? a : x) : dir*count);
}

static int nested_subtotal(Book *b, Cell *c)
{
    const char *s = cell_attr(b, c, T("formula"));
    int quoted = 0;
    if (!s)
        return 0;
    while (*s) {
        if (*s == '"')
            quoted = !quoted;
        if (!quoted && !strncasecmp(s, "SUBTOTAL", 8)) {
            const char *q = s + 8;
            while (isspace((unsigned char)*q))
                q++;
            if (*q == '(')
                return 1;
        }
        s++;
    }
    return 0;
}

static Val subtotal(Parser *p)
{
    Range r;
    Val v;
    Row *row;
    Cell *c;
    const char *vis;
    double code, mean = 0, m2 = 0, sum = 0, prod = 1, lo = 0, hi = 0, d;
    int n = 0, all = 0, num, i, w, k, hidden;
    code = as_num(p, expr(p));
    if (!sep(p) || !(integer(code, 1, 11) || integer(code, 101, 111)))
        return fail(p, E_VALUE);
    hidden = code >= 100;
    k = (int) code % 100;
    do {
        if (!ref(p, &r))
            return val_blank();
        num = range_size(p, &r);
        w = r.c2 - r.c + 1;
        for (i = 0; i < num && !p->err; i++) {
            row = NULL;
            c = book_cell(p->b, r.sh, r.r + i / w, r.c + i % w, &row);
            vis = row ? xml_attr(&p->b->tree.n[row->node], T("visibility")) : NULL;
            if ((vis && (!strcmp(vis, "filter") || (hidden && !strcmp(vis, "collapse")))) || nested_subtotal(p->b,
                    c))
                continue;
            v = at(p, &r, i);
            if (v.kind != V_BLANK)
                all++;
            if (v.kind != V_NUM && v.kind != V_BOOL)
                continue;
            if (!n || v.n < lo)
                lo = v.n;
            if (!n || v.n > hi)
                hi = v.n;
            n++;
            sum += v.n;
            prod *= v.n;
            d = v.n - mean;
            mean += d / n;
            m2 += d*(v.n - mean);
        }
    } while (!p->err && take(p, ';'));
    end(p);
    switch (k) {
    case 1:
        if (!n)
            return fail(p, E_DIV);
        return checked(p, mean);
    case 2:
        return val_num(n);
    case 3:
        return val_num(all);
    case 4:
        return val_num(hi);
    case 5:
        return val_num(lo);
    case 6:
        return checked(p, n ? prod : 0);
    case 9:
        return checked(p, sum);
    default:
        i = (k == 7 || k == 10);
        if (n <= i)
            return fail(p, E_DIV);
        d = m2 / (n - i);
        return checked(p, k == 7 || k == 8 ? sqrt(d) : d);
    }
}

Val calc_extra(Parser *p, const char *name)
{
    double a[4] = {0}, x, y, z, q;
    int n, i, j, e;
    Val v;
    Range r;
    const char *start, *stop, *s;
    Buf b = {0};
    size_t pos, len;
    uint32_t ch;
    time_t now;
    struct tm *t;
    if (IS("ROW") || IS("COLUMN") || IS("ROWS") || IS("COLUMNS")) {
        if (take(p, ')')) {
            if (IS("ROWS") || IS("COLUMNS"))
                return fail(p, E_VALUE);
            return val_num(1 + (IS("ROW") ? p->row : p->col));
        }
        if (!ref(p, &r) || !end(p))
            return val_blank();
        return val_num(1 + (IS("ROW") ? r.r : IS("COLUMN") ? r.c : IS("ROWS") ? r.r2 - r.r : r.c2 - r.c));
    }
    if (IS("NA")) {
        if (!end(p))
            return val_blank();
        return fail(p, E_NA);
    }
    if (IS("ISERROR") || IS("ISERR") || IS("ISNA") || IS("ERROR.TYPE")) {
        start = p->p;
        if (!skip_arg(p))
            return fail(p, E_VALUE);
        stop = p->p;
        p->p = start;
        v = expr(p);
        e = p->err;
        p->p = stop;
        if (e == E_LIMIT || e == E_UNSUPPORTED || e == E_CYCLE)
            return val_blank();
        p->err = 0;
        if (!end(p))
            return val_blank();
        if (IS("ERROR.TYPE")) {
            switch (e) {
            case E_DIV:
                return val_num(2);
            case E_VALUE:
                return val_num(3);
            case E_REF:
                return val_num(4);
            case E_NUM:
                return val_num(6);
            case E_NA:
                return val_num(7);
            default:
                return fail(p, E_NA);
            }
        }
        return val_bool(IS("ISNA") ? e == E_NA : IS("ISERR") ? e && e != E_NA : e != 0);
    }
    if (IS("CHOOSE")) {
        x = as_num(p, expr(p));
        if (!sep(p) || !integer(floor(x), 1, 255))
            return fail(p, E_VALUE);
        i = (int) x;
        j = 0;
        v = val_blank();
        do {
            j++;
            if (j == i)
                v = expr(p);
            else if (!skip_arg(p))
                bad(p, E_VALUE);
        } while (!p->err && take(p, ';'));
        end(p);
        if (j < i)
            bad(p, E_VALUE);
        return v;
    }
    if (IS("XOR")) {
        j = 0;
        do {
            x = as_num(p, expr(p));
            j ^= x != 0;
        } while (!p->err && take(p, ';'));
        end(p);
        return val_bool(j);
    }
    if (IS("QUARTILE") || IS("RANK") || IS("GEOMEAN") || IS("HARMEAN") || IS("AVEDEV") || IS("DEVSQ") ||
        IS("MODE"))
        return statistics(p, name);
    if (IS("CORREL") || IS("COVAR") || IS("SLOPE") || IS("INTERCEPT") || IS("RSQ") || IS("FORECAST"))
        return paired(p, name);
    if (IS("IRR"))
        return irr(p);
    if (IS("SUBTOTAL"))
        return subtotal(p);
    if (IS("NETWORKDAYS") || IS("WORKDAY"))
        return workday(p, name);
    if (IS("NOW")) {
        if (!end(p) || !date_today(p->b, &x))
            return fail(p, E_VALUE);
        now = time(NULL);
        t = localtime(&now);
        if (!t)
            return fail(p, E_VALUE);
        return val_num(x + (t->tm_hour*3600 + t->tm_min*60 + t->tm_sec) / 86400.0);
    }
    if (IS("CLEAN") || IS("PROPER") || IS("UNICODE")) {
        v = expr(p);
        if (!end(p))
            return val_blank();
        s = as_text(p, v);
        len = strlen(s);
        pos = 0;
        i = 1;
        if (IS("UNICODE")) {
            if (!len)
                return fail(p, E_VALUE);
            return val_num(utfget(s, len, &pos));
        }
        while (pos < len) {
            ch = utfget(s, len, &pos);
            if (IS("CLEAN")) {
                if (ch >= 32)
                    utfput(&b, ch);
            } else {
                utfput(&b, i ? towupper(ch) : towlower(ch));
                i = !iswalnum(ch);
            }
        }
        return own_text(p, &b);
    }
    n = args(p, a, 4);
    if (p->err)
        return val_blank();
    x = a[0];
    y = a[1];
    z = a[2];
    q = 0;
    if (IS("UNICHAR")) {
        if (n != 1 || !integer(x, 1, 0x10ffff) || (x < 32 && x != 9 && x != 10 && x != 13) || (x >= 0xd800 &&
                x <= 0xdfff) || x == 0xfffe || x == 0xffff)
            return fail(p, E_VALUE);
        utfput(&b, (uint32_t) x);
        return own_text(p, &b);
    }
    if (IS("CEILING") || IS("FLOOR") || IS("MROUND")) {
        if (n < 2 || n > (IS("MROUND") ? 2 : 3))
            return fail(p, E_VALUE);
        if (!x || !y)
            return val_num(0);
        if ((x < 0) != (y < 0))
            return fail(p, E_NUM);
        q = fabs(x / y);
        if (!finite_number(q))
            return fail(p, E_NUM);
        if (IS("MROUND"))
            q = floor(q + 0.5);
        else if ((IS("CEILING") && (x > 0 || z != 0)) || (IS("FLOOR") && x < 0 && z == 0))
            q = ceil(q > 1 && fabs(q - floor(q)) < 1e-12 ? floor(q) : q);
        else
            q = floor(q > 1 && fabs(q - ceil(q)) < 1e-12 ? ceil(q) : q);
        return checked(p, q*y);
    }
    if (IS("FACTDOUBLE") || IS("COMBINA") || IS("PERMUTATIONA")) {
        if (n != (IS("FACTDOUBLE") ? 1 : 2) || !integer(floor(x), 0, 10000) || (!IS("FACTDOUBLE") && !integer(floor(y), 0,
                    10000)))
            return fail(p, E_NUM);
        i = (int) x;
        j = (int) y;
        q = 1;
        if (IS("FACTDOUBLE")) {
            for (; i > 1; i -= 2) {
                q *= i;
                if (!finite_number(q))
                    break;
            }
        } else if (IS("PERMUTATIONA"))
            q = pow(i, j);
        else {
            if (!i && j)
                return fail(p, E_NUM);
            for (n = 1; n <= j; n++) {
                q *= ((double) i + n - 1) / n;
                if (!finite_number(q))
                    break;
            }
        }
        return checked(p, q);
    }
    if (IS("SLN") || IS("SYD")) {
        if (n != (IS("SLN") ? 3 : 4) || z <= 0 || (IS("SYD") && (a[3] < 1 || a[3] > z)))
            return fail(p, E_NUM);
        return checked(p, IS("SLN") ? (x - y) / z : (x - y)*(z - a[3] + 1)*2 / z / (z + 1));
    }
    if (IS("EFFECT") || IS("NOMINAL")) {
        if (n != 2 || x <= 0 || y < 1 || y > 100000)
            return fail(p, E_NUM);
        y = floor(y);
        return checked(p, IS("EFFECT") ? pow(1 + x / y, y) - 1 : y*(pow(1 + x, 1 / y) - 1));
    }
    if (n != 1)
        return fail(p, E_VALUE);
    if (IS("COT")) {
        q = tan(x);
        if (!q)
            return fail(p, E_DIV);
        return checked(p, 1 / q);
    }
    if (IS("ACOT"))
        return val_num(atan2(1, x));
    q = IS("SEC") ? cos(x) : sin(x);
    if (!q)
        return fail(p, E_DIV);
    return checked(p, 1 / q);
}
