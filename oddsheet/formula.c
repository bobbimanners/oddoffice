/* Small, deliberately bounded OpenFormula numeric subset. */
#include "calc.h"
#include <ctype.h>
#include <float.h>
#include <math.h>
#include <errno.h>
#include <strings.h>
const char *error_text(int e)
{
    static const char *v[] = {"", "#VALUE!", "#DIV/0!", "#REF!", "#CYCLE!", "#UNSUPPORTED", "#LIMIT!", "#NUM!",
        "#N/A"};
    return e >= 0 && e < (int)(sizeof v / sizeof *v) ? v[e] : "#ERROR!";
}

/* The grid accepts A1 notation. Store true OpenFormula bracketed references. */
static void upper_ref(Buf *out, const char *a, const char *z)
{
    while (a < z) {
        char c = (char) toupper((unsigned char)*a++);
        add(out, &c, 1);
    }
}

/* Locate a closing bracket, ignoring brackets in quoted sheet names. */
static const char *bracket_end(const char *p)
{
    int quoted = 0;
    for (p++; *p; p++) {
        if (*p == '\'') {
            if (quoted && p[1] == '\'')
                p++;
            else
                quoted = !quoted;
        } else if (*p == ']' && !quoted)
            return p;
    }
    return NULL;
}

int formula_encode(const char *input, Buf *out)
{
    const char *p = input + 1, *q, *z, *end;
    int row, col, r, c;
    char *numend;
    str(out, "osof:=");
    while (*p) {
        if (*p == '[') {
            q = bracket_end(p);
            if (!q)
                return 0;
            add(out, p, q - p + 1);
            p = q + 1;
            continue;
        }
        if (*p == '\"') {
            q = p + 1;
            while (*q) {
                if (*q++ == '\"') {
                    if (*q == '\"')
                        q++;
                    else
                        break;
                }
            }
            if (q[-1] != '\"')
                return 0;
            add(out, p, q - p);
            p = q;
            continue;
        }
        if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char) p[1]))) {
            (void) strtod(p, &numend);
            if (numend > p) {
                add(out, p, numend - p);
                p = numend;
                continue;
            }
        }
        q = p;
        if ((isalpha((unsigned char)*p) || *p == '$') && cell_address(&q, &row, &col) && !isalnum((unsigned char)*q) &&
            *q != '_' && *q != '(' && *q != '.') {
            str(out, "[.");
            upper_ref(out, p, q);
            z = q;
            if (*q == ':') {
                end = q + 1;
                if (cell_address(&end, &r, &c)) {
                    str(out, ":.");
                    upper_ref(out, q + 1, end);
                    z = end;
                }
            }
            str(out, "]");
            p = z;
            continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            q = p + 1;
            while (isalnum((unsigned char)*q) || *q == '_' || *q == '.')
                q++;
            add(out, p, q - p);
            p = q;
            continue;
        }
        if (*p == ',')
            str(out, ";");
        else
            add(out, p, 1);
        p++;
    }
    return 1;
}

static const char *formula_body(const char *s)
{
    if (!strncmp(s, "of:=", 4))
        return s + 4;
    if (!strncmp(s, "osof:=", 6))
        return s + 6;
    return NULL;
}

int formula_decode(const char *input, Buf *out)
{
    const char *p = formula_body(input), *q, *z;
    int r, c;
    if (!p)
        return 0;
    str(out, "=");
    while (*p) {
        if (*p == '"') {
            q = p + 1;
            while (*q) {
                if (*q++ == '"') {
                    if (*q == '"')
                        q++;
                    else
                        break;
                }
            }
            add(out, p, q - p);
            p = q;
            continue;
        }
        if (*p == '[' && p[1] == '.') {
            q = p + 2;
            if (cell_address(&q, &r, &c)) {
                if (*q == ']') {
                    add(out, p + 2, q - p - 2);
                    p = q + 1;
                    continue;
                }
                if (q[0] == ':' && q[1] == '.') {
                    z = q + 2;
                    if (cell_address(&z, &r, &c) && *z == ']') {
                        add(out, p + 2, q - p - 2);
                        str(out, ":");
                        add(out, q + 2, z - q - 2);
                        p = z + 1;
                        continue;
                    }
                }
            }
        }
        if (*p == '[' && (q = bracket_end(p)) != NULL) {
            add(out, p, q - p + 1);
            p = q + 1;
            continue;
        }
        add(out, p++, 1);
    }
    return 1;
}

void spaces(Parser *p)
{
    while (isspace((unsigned char)*p->p))
        p->p++;
}

int take(Parser *p, char c)
{
    spaces(p);
    if (*p->p == c) {
        p->p++;
        return 1;
    }
    return 0;
}

void bad(Parser *p, int e)
{
    if (!p->err)
        p->err = e;
}

int finite_number(double d)
{
    return d <= DBL_MAX && d >= -DBL_MAX;
}

Val val_num(double n)
{
    Val v;
    v.kind = V_NUM;
    v.n = n;
    v.s = NULL;
    return v;
}

Val val_bool(int n)
{
    Val v = val_num(n != 0);
    v.kind = V_BOOL;
    return v;
}

Val val_blank(void)
{
    Val v = val_num(0);
    v.kind = V_BLANK;
    return v;
}

Val val_text(const char *s)
{
    Val v = val_blank();
    v.kind = V_TEXT;
    v.s = s ? s : "";
    return v;
}

Val own_text(Parser *p, Buf *b)
{
    char *s = b->s;
    size_t n = b->n;
    memset(b, 0, sizeof *b);
    if (!s)
        return val_text("");
    if (n > MAX_TEXT || p->bytes + n + 1 > MAX_TEXT_TOTAL) {
        free(s);
        bad(p, E_LIMIT);
        return val_text("");
    }
    if (p->no == p->cap) {
        p->cap = p->cap ? p->cap*2 : 16;
        p->owned = xrealloc(p->owned, p->cap*sizeof *p->owned);
    }
    p->owned[p->no++] = s;
    p->bytes += n + 1;
    return val_text(s);
}

const char *as_text(Parser *p, Val v)
{
    Buf b = {0};
    if (v.kind == V_TEXT)
        return v.s;
    if (v.kind == V_BLANK)
        return "";
    if (v.kind == V_BOOL)
        return v.n ? "TRUE" : "FALSE";
    fmt(&b, "%.15g", v.n);
    return own_text(p, &b).s;
}

double as_num(Parser *p, Val v)
{
    if (v.kind == V_TEXT) {
        bad(p, E_VALUE);
        return 0;
    }
    return v.n;
}

int val_compare(Val a, Val b, int exact)
{
    if (a.kind == V_BLANK)
        a = b.kind == V_TEXT ? val_text("") : val_num(0);
    if (b.kind == V_BLANK)
        b = a.kind == V_TEXT ? val_text("") : val_num(0);
    if (a.kind == V_TEXT && b.kind == V_TEXT)
        return exact ? strcmp(a.s, b.s) : strcasecmp(a.s, b.s);
    if (a.kind == V_TEXT || b.kind == V_TEXT)
        return a.kind == V_TEXT ? 1 : -1;
    return a.n > b.n ? 1 : a.n < b.n ? -1 : 0;
}

/* Parse ODF local or named-sheet reference endpoint. Quoted names use doubled apostrophes. */
static int endpoint(const char **pp, Buf *name, int *r, int *c)
{
    const char *s = *pp, *a;
    char ch = 0;
    if (*s == '.')
        s++;
    else {
        if (*s == '$')
            s++;
        if (*s == '\'') {
            s++;
            while (*s) {
                ch = *s++;
                if (ch == '\'') {
                    if (*s != '\'')
                        break;
                    s++;
                }
                add(name, &ch, 1);
            }
            if (ch != '\'' || *s != '.')
                return 0;
        } else {
            a = s;
            while (isalnum((unsigned char)*s) || *s == '_')
                s++;
            if (s == a || *s != '.')
                return 0;
            add(name, a, s - a);
        }
        s++;
    }
    if (!cell_address(&s, r, c))
        return 0;
    *pp = s;
    return 1;
}

/* Relocate bracketed references without touching strings or function names. */
static int shift_endpoint(const char **pp, Buf *out, int dr, int dc, int ds)
{
    const char *a = *pp, *s = a, *addr, *q;
    Buf name = {0};
    int r, c, ac, ar, ok = 0;
    char label[32];
    if (!endpoint(&s, &name, &r, &c))
        goto done;
    if (ds && name.n && *a != '$')
        goto done;
    /* Locate the address by scanning backwards from the parsed endpoint. */
    addr = s;
    while (addr > a && isdigit((unsigned char) addr[-1]))
        addr--;
    ar = addr > a && addr[-1] == '$';
    if (ar)
        addr--;
    while (addr > a && isalpha((unsigned char) addr[-1]))
        addr--;
    ac = addr > a && addr[-1] == '$';
    if (ac)
        addr--;
    if (!ar)
        r += dr;
    if (!ac)
        c += dc;
    if (r < 0 || r >= ROWMAX || c < 0 || c >= COLMAX)
        goto done;
    add(out, a, addr - a);
    cell_name(r, c, label);
    q = label;
    if (ac)
        str(out, "$");
    while (isalpha((unsigned char)*q))
        add(out, q++, 1);
    if (ar)
        str(out, "$");
    str(out, q);
    *pp = s;
    ok = 1;
done:
    free(name.s);
    return ok;
}

int formula_shift(const char *f, int dr, int dc, int ds, Buf *out)
{
    const char *s = formula_body(f);
    if (!s)
        return 0;
    str(out, "=");
    while (*s) {
        if (*s == '"') {
            add(out, s++, 1);
            while (*s) {
                if (*s == '"') {
                    add(out, s++, 1);
                    if (*s != '"')
                        break;
                }
                add(out, s++, 1);
            }
        } else if (*s == '[') {
            add(out, s++, 1);
            if (!shift_endpoint(&s, out, dr, dc, ds))
                return 0;
            if (*s == ':') {
                add(out, s++, 1);
                if (!shift_endpoint(&s, out, dr, dc, ds))
                    return 0;
            }
            if (*s != ']')
                return 0;
            add(out, s++, 1);
        } else
            add(out, s++, 1);
    }
    return 1;
}

static int sheet_index(Parser *p, Buf *name, int fallback)
{
    size_t i;
    if (!name->n)
        return fallback;
    for (i = 0; i < p->b->n; i++)
        if (!strcmp(name->s, p->b->s[i].name))
            return (int) i;
    return -1;
}

static int ref(Parser *p, int *sh, int *r, int *c, int *r2, int *c2)
{
    const char *s;
    Buf n = {0}, n2 = {0};
    int ok = 0, sh2;
    spaces(p);
    if (*p->p != '[')
        return 0;
    s = p->p + 1;
    if (!strncmp(s, ".#REF!]", 7)) {
        bad(p, E_REF);
        goto done;
    }
    if (!endpoint(&s, &n, r, c))
        goto done;
    *sh = sheet_index(p, &n, p->sh);
    *r2 = *r;
    *c2 = *c;
    if (*s == ':') {
        s++;
        if (!endpoint(&s, &n2, r2, c2))
            goto done;
        sh2 = sheet_index(p, &n2, *sh);
        if (sh2 != *sh)
            goto done;
    }
    if (*s != ']')
        goto done;
    if (*sh < 0) {
        bad(p, E_REF);
        goto done;
    }
    p->p = s + 1;
    ok = 1;
done:
    free(n.s);
    free(n2.s);
    if (!ok)
        bad(p, E_UNSUPPORTED);
    return ok;
}

static int typed_result(Book *b, int sh, int row, int col, Val *result, int depth);
Val calc_cell(Parser *p, int sh, int r, int c)
{
    Val v = val_blank();
    int e;
    if (++p->visits > MAX_RANGE) {
        bad(p, E_LIMIT);
        return v;
    }
    e = typed_result(p->b, sh, r, c, &v, p->depth + 1);
    if (e)
        bad(p, e);
    return v;
}

int read_range(Parser *p, Range *r)
{
    int t;
    if (!ref(p, &r->sh, &r->r, &r->c, &r->r2, &r->c2)) {
        bad(p, E_VALUE);
        return 0;
    }
    if (r->r > r->r2) {
        t = r->r;
        r->r = r->r2;
        r->r2 = t;
    }
    if (r->c > r->c2) {
        t = r->c;
        r->c = r->c2;
        r->c2 = t;
    }
    return 1;
}

int range_size(Parser *p, Range *r)
{
    double n = (double)(r->r2 - r->r + 1)*(r->c2 - r->c + 1);
    if (n > MAX_RANGE) {
        bad(p, E_LIMIT);
        return 0;
    }
    return (int) n;
}

/* Return 1 for a standalone reference/range argument, 0 for a scalar expression. */
int argument(Parser *p, Range *r, Val *v)
{
    const char *start = p->p;
    spaces(p);
    if (*p->p == '[') {
        if (!read_range(p, r))
            return 0;
        spaces(p);
        if (*p->p == ';' || *p->p == ')')
            return 1;
        p->p = start;
    }
    *v = expr(p);
    return 0;
}

/* Skip an unselected IF argument without evaluating its cell dependencies.
 * Track parentheses, array braces, quoted strings and bracketed references. */
int skip_arg(Parser *p)
{
    const char *s = p->p, *q;
    int depth = 0, braces = 0;
    while (*s) {
        if (*s == '"') {
            s++;
            while (*s) {
                if (*s++ == '"') {
                    if (*s == '"')
                        s++;
                    else
                        break;
                }
            }
            continue;
        }
        if (*s == '[') {
            q = bracket_end(s);
            if (!q)
                return 0;
            s = q + 1;
            continue;
        }
        if (*s == '(')
            depth++;
        else if (*s == ')') {
            if (!depth && !braces)
                break;
            if (--depth < 0)
                return 0;
        } else if (*s == '{')
            braces++;
        else if (*s == '}') {
            if (--braces < 0)
                return 0;
        } else if (*s == ';' && !depth && !braces)
            break;
        s++;
    }
    if (!*s || s == p->p || depth || braces)
        return 0;
    p->p = s;
    return 1;
}

static Val primary(Parser *p)
{
    Val v = val_blank();
    double d;
    char *end, name[96];
    const char *start;
    size_t len;
    Range r;
    Buf text = {0};
    if (p->err)
        return v;
    if (++p->level > MAX_DEPTH || ++p->ops > MAX_OPS) {
        bad(p, E_LIMIT);
        p->level--;
        return v;
    }
    spaces(p);
    if (take(p, '(')) {
        v = expr(p);
        if (!take(p, ')'))
            bad(p, E_VALUE);
    } else if (!strncmp(p->p, "#REF!", 5)) {
        p->p += 5;
        bad(p, E_REF);
    } else if (*p->p == '[') {
        if (read_range(p, &r)) {
            if (r.r != r.r2 || r.c != r.c2)
                bad(p, E_UNSUPPORTED);
            else
                v = calc_cell(p, r.sh, r.r, r.c);
        }
    } else if (isalpha((unsigned char)*p->p)) {
        start = p->p;
        while (isalnum((unsigned char)*p->p) || *p->p == '_' || *p->p == '.')
            p->p++;
        len = p->p - start;
        if (len >= sizeof name || !take(p, '('))
            bad(p, E_UNSUPPORTED);
        else {
            memcpy(name, start, len);
            name[len] = 0;
            v = calc_function(p, name);
        }
    } else if (isdigit((unsigned char)*p->p) || *p->p == '.') {
        errno = 0;
        d = strtod(p->p, &end);
        if (end == p->p || errno || !finite_number(d))
            bad(p, E_VALUE);
        else {
            p->p = end;
            v = val_num(d);
        }
    } else if (*p->p == '"') {
        p->p++;
        for (; ;) {
            if (!*p->p) {
                bad(p, E_VALUE);
                break;
            }
            if (*p->p == '"') {
                p->p++;
                if (*p->p != '"')
                    break;
            }
            add(&text, p->p++, 1);
            if (text.n > MAX_TEXT) {
                bad(p, E_LIMIT);
                break;
            }
        }
        v = own_text(p, &text);
    } else
        bad(p, *p->p == '#' ? E_UNSUPPORTED : E_VALUE);
    p->level--;
    return v;
}

/* Keep the established Calc operator precedence. */
static Val unary(Parser *p)
{
    int neg = 0, sign = 0;
    Val v;
    spaces(p);
    while (*p->p == '+' || *p->p == '-') {
        sign = 1;
        if (*p->p++ == '-')
            neg = !neg;
        spaces(p);
        if (++p->ops > MAX_OPS) {
            bad(p, E_LIMIT);
            return val_num(0);
        }
    }
    v = primary(p);
    if (sign)
        return val_num((neg ? -1 : 1)*as_num(p, v));
    return v;
}

static Val power(Parser *p)
{
    Val v = unary(p), x;
    double d;
    while (!p->err) {
        if (take(p, '%'))
            d = as_num(p, v) / 100;
        else if (take(p, '^')) {
            x = unary(p);
            d = pow(as_num(p, v), as_num(p, x));
        } else
            break;
        if (!finite_number(d))
            bad(p, E_NUM);
        v = val_num(d);
    }
    return v;
}

static Val term(Parser *p)
{
    Val v = power(p), x;
    double d, n;
    while (!p->err) {
        if (take(p, '*')) {
            x = power(p);
            d = as_num(p, v)*as_num(p, x);
        } else if (take(p, '/')) {
            x = power(p);
            n = as_num(p, x);
            d = as_num(p, v);
            if (n == 0)
                bad(p, E_DIV);
            else
                d /= n;
        } else
            break;
        if (!finite_number(d))
            bad(p, E_NUM);
        v = val_num(d);
    }
    return v;
}

static Val arithmetic(Parser *p)
{
    Val v = term(p), x;
    double d;
    int plus;
    while (!p->err) {
        if (take(p, '+'))
            plus = 1;
        else if (take(p, '-'))
            plus = 0;
        else
            break;
        x = term(p);
        d = as_num(p, v) + (plus ? 1 : -1)*as_num(p, x);
        if (!finite_number(d))
            bad(p, E_NUM);
        v = val_num(d);
    }
    return v;
}

static Val concat(Parser *p)
{
    Val v = arithmetic(p), x;
    Buf b = {0};
    if (!p->err && take(p, '&')) {
        str(&b, as_text(p, v));
        do {
            x = arithmetic(p);
            str(&b, as_text(p, x));
            if (b.n > MAX_TEXT) {
                bad(p, E_LIMIT);
                break;
            }
        } while (!p->err && take(p, '&'));
        v = own_text(p, &b);
    }
    return v;
}

static Val comparison(Parser *p)
{
    Val v = concat(p), x;
    int op, cmp;
    while (!p->err) {
        spaces(p);
        op = 0;
        if (!strncmp(p->p, "<=", 2)) {
            op = 1;
            p->p += 2;
        } else if (!strncmp(p->p, ">=", 2)) {
            op = 2;
            p->p += 2;
        } else if (!strncmp(p->p, "<>", 2)) {
            op = 3;
            p->p += 2;
        } else if (take(p, '<'))
            op = 4;
        else if (take(p, '>'))
            op = 5;
        else if (take(p, '='))
            op = 6;
        if (!op)
            break;
        x = concat(p);
        cmp = val_compare(v, x, 0);
        v = val_bool(op == 1 ? cmp <= 0 : op == 2 ? cmp >= 0 : op == 3 ? cmp != 0 : op == 4 ? cmp < 0 : op == 5 ? cmp > 0 : cmp == 0);
    }
    return v;
}

static int word(Parser *p, const char *s)
{
    size_t n = strlen(s);
    spaces(p);
    if (strncasecmp(p->p, s, n) || isalnum((unsigned char) p->p[n]) || p->p[n] == '_' || p->p[n] == '.')
        return 0;
    p->p += n;
    return 1;
}

static Val conjunction(Parser *p)
{
    Val v = comparison(p), x;
    double a, b;
    while (!p->err && word(p, "AND")) {
        x = comparison(p);
        a = as_num(p, v);
        b = as_num(p, x);
        v = val_bool(a != 0 && b != 0);
    }
    return v;
}

Val expr(Parser *p)
{
    Val v = conjunction(p), x;
    double a, b;
    while (!p->err && word(p, "OR")) {
        x = conjunction(p);
        a = as_num(p, v);
        b = as_num(p, x);
        v = val_bool(a != 0 || b != 0);
    }
    return v;
}

static int typed_result(Book *b, int sh, int row, int col, Val *result, int depth)
{
    Row *r;
    Cell *c = book_cell(b, sh, row, col, &r);
    const char *f, *v, *type;
    char *end;
    Parser p;
    double d = 0;
    Val value;
    size_t i;
    *result = val_blank();
    if (!c)
        return E_OK;
    f = cell_attr(b, c, T("formula"));
    type = cell_attr(b, c, O("value-type"));
    if (!f) {
        if (!type) {
            if (*c->text)
                *result = val_text(c->text);
            return E_OK;
        }
        if (!strcmp(type, "string")) {
            *result = val_text(c->text);
            return E_OK;
        }
        if (!strcmp(type, "date")) {
            if (!date_value(b, cell_attr(b, c, O("date-value")), &d))
                return E_UNSUPPORTED;
            *result = val_num(d);
            return E_OK;
        }
        if (!strcmp(type, "time")) {
            if (!time_value(cell_attr(b, c, O("time-value")), &d))
                return E_UNSUPPORTED;
            *result = val_num(d);
            return E_OK;
        }
        if (!strcmp(type, "boolean")) {
            v = cell_attr(b, c, O("boolean-value"));
            if (!v)
                return E_VALUE;
            if (!strcmp(v, "true") || !strcmp(v, "1"))
                *result = val_bool(1);
            else if (!strcmp(v, "false") || !strcmp(v, "0"))
                *result = val_bool(0);
            else
                return E_VALUE;
            return E_OK;
        }
        if (strcmp(type, "float") && strcmp(type, "percentage") && strcmp(type, "currency"))
            return E_UNSUPPORTED;
        v = cell_attr(b, c, O("value"));
        if (!v)
            return E_VALUE;
        errno = 0;
        d = strtod(v, &end);
        if (end == v || *end || errno || !finite_number(d))
            return E_VALUE;
        *result = val_num(d);
        return E_OK;
    }
    if (r->count > 1 || c->count > 1)
        return E_UNSUPPORTED;
    if (c->state == 2) {
        PROFILE_COUNT(PROF_FORMULA_HIT);
        *result = val_num(c->value);
        result->kind = c->result_kind;
        result->s = c->formula_text;
        return c->error;
    }
    if (c->state == 1)
        return E_CYCLE;
    if (depth >= MAX_DEPTH)
        return E_LIMIT;
    PROFILE_COUNT(PROF_FORMULA_MISS);
    memset(&p, 0, sizeof p);
    p.b = b;
    p.sh = sh;
    p.row = row;
    p.col = col;
    p.depth = depth;
    p.p = formula_body(f);
    if (!p.p)
        return E_UNSUPPORTED;
    c->state = 1;
    value = expr(&p);
    spaces(&p);
    if (*p.p && !p.err)
        p.err = E_UNSUPPORTED;
    if (value.kind != V_TEXT && !finite_number(value.n) && !p.err)
        p.err = E_NUM;
    if (value.kind == V_BLANK)
        value = val_num(0);
    free(c->formula_text);
    c->formula_text = NULL;
    if (!p.err && value.kind == V_TEXT) {
        c->formula_text = xs(value.s ? value.s : "");
        value.s = c->formula_text;
    } else if (p.err)
        value = val_num(0);
    c->error = p.err;
    c->value = value.n;
    c->result_kind = value.kind;
    c->state = 2;
    *result = value;
    for (i = 0; i < p.no; i++)
        free(p.owned[i]);
    free(p.owned);
    calc_patterns_free(&p);
    return p.err;
}

int formula_result(Book *b, int sh, int row, int col, double *number, const char **text, int depth)
{
    Val v;
    int e = typed_result(b, sh, row, col, &v, depth);
    *number = v.n;
    if (text)
        *text = v.kind == V_TEXT ? v.s : NULL;
    return e;
}

int formula_eval(Book *b, int sh, int row, int col, double *result, int depth)
{
    const char *text = NULL;
    int e = formula_result(b, sh, row, col, result, &text, depth);
    return e ? e : text ? E_VALUE : E_OK;
}

/* Refuse dynamic references and unknown names even in an unexecuted IF branch. */
static int structural_word(const char *s, size_t n, const char *after)
{
    char name[96];
    while (isspace((unsigned char)*after))
        after++;
    if (n >= sizeof name)
        return 0;
    memcpy(name, s, n);
    name[n] = 0;
    return calc_known(name) && (*after == '(' || !strcasecmp(name, "AND") || !strcasecmp(name, "OR"));
}

/* Structural references move even when absolute. Ranges contract on deletion. */
static void structural_endpoint(Buf *out, const char *a, const char *z, int r, int c)
{
    const char *p = z, *q;
    int ar, ac;
    char label[32];
    while (p > a && isdigit((unsigned char) p[-1]))
        p--;
    ar = p > a && p[-1] == '$';
    if (ar)
        p--;
    while (p > a && isalpha((unsigned char) p[-1]))
        p--;
    ac = p > a && p[-1] == '$';
    if (ac)
        p--;
    add(out, a, p - a);
    cell_name(r, c, label);
    q = label;
    if (ac)
        str(out, "$");
    while (isalpha((unsigned char)*q))
        add(out, q++, 1);
    if (ar)
        str(out, "$");
    str(out, q);
}

typedef struct {
    int r0, c0, r1, c1, dr, dc;
} MoveRef;
static int relocate(Book *b, const char *f, int owner, int target, int axis, int at, int delta, const char *name,
    const MoveRef *move, Buf *out)
{
    const char *s = formula_body(f), *a, *z, *a2, *z2;
    char *numend;
    Buf n = {0}, n2 = {0};
    Parser p;
    int r, c, r2, c2, sh, sh2, range, x, y, lo, hi, rev, limit, ok = 0;
    if (!s)
        return 0;
    memset(&p, 0, sizeof p);
    p.b = b;
    add(out, f, s - f);
    limit = axis ? COLMAX : ROWMAX;
    while (*s) {
        if (*s == '"') {
            add(out, s++, 1);
            while (*s) {
                if (*s == '"') {
                    add(out, s++, 1);
                    if (*s != '"')
                        break;
                }
                add(out, s++, 1);
            }
            continue;
        }
        if (*s != '[') {
            if (!strncmp(s, "#REF!", 5)) {
                add(out, s, 5);
                s += 5;
                continue;
            }
            if (isdigit((unsigned char)*s) || (*s == '.' && isdigit((unsigned char) s[1]))) {
                (void) strtod(s, &numend);
                if (numend == s)
                    goto done;
                add(out, s, numend - s);
                s = numend;
                continue;
            }
            if (isalpha((unsigned char)*s) || *s == '_') {
                a = s++;
                while (isalnum((unsigned char)*s) || *s == '_' || *s == '.')
                    s++;
                if (!structural_word(a, s - a, s))
                    goto done;
                add(out, a, s - a);
                continue;
            }
            if (!isspace((unsigned char)*s) && !strchr("+-*/^%<>=();&", *s))
                goto done;
            add(out, s++, 1);
            continue;
        }
        if (!strncmp(s, "[.#REF!]", 8)) {
            add(out, s, 8);
            s += 8;
            continue;
        }
        a = ++s;
        n.n = n2.n = 0;
        if (n.s)
            n.s[0] = 0;
        if (n2.s)
            n2.s[0] = 0;
        if (!endpoint(&s, &n, &r, &c))
            goto done;
        z = s;
        sh = sheet_index(&p, &n, owner);
        range = (*s == ':');
        a2 = z2 = NULL;
        r2 = r;
        c2 = c;
        if (range) {
            a2 = ++s;
            if (!endpoint(&s, &n2, &r2, &c2))
                goto done;
            z2 = s;
            sh2 = sheet_index(&p, &n2, sh);
            if (sh2 != sh)
                goto done;
        }
        if (*s++ != ']' || sh < 0)
            goto done;
        if (axis == 5 && (n.n || n2.n))
            goto done;
        if (sh != target) {
            add(out, a - 1, s - a + 1);
            continue;
        }
        if (move) {
            int minr = r < r2 ? r : r2, maxr = r > r2 ? r : r2, minc = c < c2 ? c : c2, maxc = c > c2 ? c : c2;
            if (maxr < move->r0 || minr > move->r1 || maxc < move->c0 || minc > move->c1) {
                add(out, a - 1, s - a + 1);
                continue;
            }
            /* A partly moved range would become discontiguous. Refuse it. */
            if (minr < move->r0 || maxr > move->r1 || minc < move->c0 || maxc > move->c1)
                goto done;
            str(out, "[");
            structural_endpoint(out, a, z, r + move->dr, c + move->dc);
            if (range) {
                str(out, ":");
                structural_endpoint(out, a2, z2, r2 + move->dr, c2 + move->dc);
            }
            str(out, "]");
            continue;
        }
        if (axis >= 2) {
            const char *q, *end;
            int i;
            const char *starts[2], *ends[2];
            Buf *names[2];
            if (axis == 3) {
                str(out, "[.#REF!]");
                continue;
            }
            if (axis == 4) {
                add(out, a - 1, s - a + 1);
                continue;
            }
            starts[0] = a;
            ends[0] = z;
            names[0] = &n;
            starts[1] = a2;
            ends[1] = z2;
            names[1] = &n2;
            str(out, "[");
            for (i = 0; i <= range; i++) {
                if (i)
                    str(out, ":");
                q = starts[i];
                end = ends[i];
                if (!names[i]->n) {
                    add(out, q, end - q);
                    continue;
                }
                if (*q == '$') {
                    str(out, "$");
                    q++;
                }
                if (*q == '\'') {
                    q++;
                    while (q < end) {
                        if (*q++ == '\'') {
                            if (*q == '\'')
                                q++;
                            else
                                break;
                        }
                    }
                } else
                    while (q < end && *q != '.')
                        q++;
                str(out, "'");
                {
                    const char *k;
                    for (k = name; *k; k++) {
                        add(out, k, 1);
                        if (*k == '\'')
                            str(out, "'");
                    }
                }
                str(out, "'");
                add(out, q, end - q);
            }
            str(out, "]");
            continue;
        }
        x = axis ? c : r;
        y = axis ? c2 : r2;
        rev = x > y;
        lo = rev ? y : x;
        hi = rev ? x : y;
        if (delta > 0) {
            if (lo >= at)
                lo++;
            if (hi >= at)
                hi++;
        } else if (at < lo) {
            lo--;
            hi--;
        } else if (at <= hi) {
            if (lo == hi) {
                str(out, "[.#REF!]");
                continue;
            }
            hi--;
        }
        if (hi >= limit) {
            str(out, "[.#REF!]");
            continue;
        }
        x = rev ? hi : lo;
        y = rev ? lo : hi;
        if (axis) {
            c = x;
            c2 = y;
        } else {
            r = x;
            r2 = y;
        }
        str(out, "[");
        structural_endpoint(out, a, z, r, c);
        if (range) {
            str(out, ":");
            structural_endpoint(out, a2, z2, r2, c2);
        }
        str(out, "]");
    }
    ok = 1;
done:
    free(n.s);
    free(n2.s);
    return ok;
}

int formula_structure(Book *b, const char *f, int owner, int target, int axis, int at, int delta, Buf *out)
{
    return relocate(b, f, owner, target, axis, at, delta, NULL, NULL, out);
}

int formula_sheet_manage(Book *b, const char *f, int owner, int target, int mode, const char *name, Buf *out)
{
    return relocate(b, f, owner, target, mode + 2, 0, 0, name, NULL, out);
}

int formula_shared(Book *b, const char *f, int owner)
{
    Buf out = {0};
    int ok = relocate(b, f, owner, -1, 5, 0, 0, NULL, NULL, &out);
    free(out.s);
    return ok;
}

int formula_move(Book *b, const char *f, int owner, int sh, int r0, int c0, int r1, int c1, int dr, int dc,
    Buf *out)
{
    MoveRef move;
    move.r0 = r0;
    move.c0 = c0;
    move.r1 = r1;
    move.c1 = c1;
    move.dr = dr;
    move.dc = dc;
    return relocate(b, f, owner, sh, 6, 0, 0, NULL, &move, out);
}
