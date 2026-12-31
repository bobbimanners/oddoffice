/* Project native ODF styles; source XML remains authoritative. */
#include "sheet.h"
#include <ctype.h>
#define S(x) NS_STY "|" x
#define F(x) NS_FO "|" x
static int is(XmlNode *n, const char *name)
{
    return n->kind == XN_ELEMENT && !strcmp(n->name, name);
}

static Column *column(Book *b, int sh, int col)
{
    Sheet *s = &b->s[sh];
    size_t lo = 0, hi = s->nc, m;
    Column *c;
    while (lo < hi) {
        m = lo + (hi - lo) / 2;
        c = &s->columns[m];
        if (col < c->col)
            hi = m;
        else if (col >= c->col + c->count)
            lo = m + 1;
        else
            return c;
    }
    return NULL;
}

static XmlNode *find_style(Book *b, const char *family, const char *name, XmlTree **tree)
{
    XmlTree *t;
    size_t i, j, k;
    int part;
    const char *f, *n;
    PROFILE_COUNT(PROF_STYLE);
    for (part = 0; part < 2; part++) {
        t = part ? &b->styles : &b->tree;
        if (!t->count)
            continue;
        for (i = t->n[0].first; i != NO_NODE; i = t->n[i].next) {
            if (t->n[i].kind != XN_ELEMENT)
                continue;
            for (j = t->n[i].first; j != NO_NODE; j = t->n[j].next) {
                if (!is(&t->n[j], O("automatic-styles")) && !is(&t->n[j], O("styles")))
                    continue;
                for (k = t->n[j].first; k != NO_NODE; k = t->n[k].next) {
                    XmlNode *x = &t->n[k];
                    PROFILE_COUNT(PROF_STYLE_PROBE);
                    if (!is(x, name ? S("style") : S("default-style")))
                        continue;
                    f = xml_attr(x, S("family"));
                    n = xml_attr(x, S("name"));
                    if (f && !strcmp(f, family) && (!name || (n && !strcmp(n, name)))) {
                        *tree = t;
                        return x;
                    }
                }
            }
        }
    }
    return NULL;
}

static const char *property(Book *b, const char *family, const char *name, const char *group, const char *key)
{
    XmlTree *t;
    XmlNode *n;
    size_t k;
    const char *v;
    int depth = 0, defaults = 0;
    PROFILE_COUNT(PROF_PROPERTY);
    for (; ;) {
        if (!name) {
            if (defaults++)
                return NULL;
        }
        n = find_style(b, family, name, &t);
        if (n) {
            for (k = n->first; k != NO_NODE; k = t->n[k].next)
                if (is(&t->n[k], group)) {
                    v = xml_attr(&t->n[k], key);
                    if (v)
                        return v;
                }
            name = xml_attr(n, S("parent-style-name"));
        } else
            name = NULL;
        if (++depth > 32)
            return NULL;
    }
}

/* Effective values for the interactive style inspector. */
const char *style_property(Book *b, const char *name, const char *group, const char *key)
{
    return property(b, "table-cell", name, group, key);
}

/* Resolve a property and identify the definition which actually supplies it.
 * A NULL group denotes an attribute of the style itself (number format). */
const char *style_property_source(Book *b, const char *name, const char *group,
                                  const char *key, const char **source)
{
    XmlTree *t;
    XmlNode *n;
    size_t k;
    const char *value;
    int depth, defaults = 0;
    *source = NULL;
    for (depth = 0; depth < 32; depth++) {
        if (!name && defaults++) break;
        n = find_style(b, "table-cell", name, &t);
        if (!n) { name = NULL; continue; }
        if (!group) {
            value = xml_attr(n, key);
            if (value) { *source = name; return value; }
        } else {
            for (k = n->first; k != NO_NODE; k = t->n[k].next) {
                if (!is(&t->n[k], group)) continue;
                value = xml_attr(&t->n[k], key);
                if (!value && !strcmp(key, F("font-family")))
                    value = xml_attr(&t->n[k], S("font-name"));
                if (value) { *source = name; return value; }
            }
        }
        name = xml_attr(n, S("parent-style-name"));
    }
    return NULL;
}

int column_width(Book *b, int sh, int col)
{
    Column *c = column(b, sh, col);
    const char *name, *v;
    char *end;
    double x;
    name = c ? xml_attr(&b->tree.n[c->node], T("style-name")) : NULL;
    v = property(b, "table-column", name, S("table-column-properties"), S("column-width"));
    if (!v)
        return 14;
    x = strtod(v, &end);
    if (end == v || !(x > 0))
        return 14;
    if (!strcmp(end, "cm"))
        x *= 72 / 2.54;
    else if (!strcmp(end, "mm"))
        x *= 72 / 25.4;
    else if (!strcmp(end, "in"))
        x *= 72;
    else if (!strcmp(end, "pc"))
        x *= 12;
    else if (!strcmp(end, "px"))
        x *= 0.75;
    else if (strcmp(end, "pt"))
        return 14;
    /* Approximate physical width using a 7-point monospace glyph. */
    x = x / 7;
    if (x < 3)
        return 3;
    if (x > 200)
        return 200;
    return (int)(x + 0.5);
}

int row_fixed(Book *b, int sh, int row)
{
    Row *r;
    const char *name, *v;
    book_cell(b, sh, row, 0, &r);
    name = r ? xml_attr(&b->tree.n[r->node], T("style-name")) : NULL;
    v = property(b, "table-row", name, S("table-row-properties"), S("use-optimal-row-height"));
    return v && (!strcmp(v, "false") || !strcmp(v, "0"));
}

int row_height(Book *b, int sh, int row)
{
    Row *r;
    const char *name, *v;
    char *end;
    double x;
    book_cell(b, sh, row, 0, &r);
    name = r ? xml_attr(&b->tree.n[r->node], T("style-name")) : NULL;
    v = property(b, "table-row", name, S("table-row-properties"), S("row-height"));
    if (!v)
        return 1;
    x = strtod(v, &end);
    if (end == v || !(x > 0))
        return 1;
    if (!strcmp(end, "cm"))
        x *= 72 / 2.54;
    else if (!strcmp(end, "mm"))
        x *= 72 / 25.4;
    else if (!strcmp(end, "in"))
        x *= 72;
    else if (!strcmp(end, "pc"))
        x *= 12;
    else if (!strcmp(end, "px"))
        x *= 0.75;
    else if (strcmp(end, "pt"))
        return 1;
    x /= 15;
    if (x < 1)
        return 1;
    if (x > 100)
        return 100;
    return (int)(x + 0.5);
}

static int colour(const char *v)
{
    char *end;
    unsigned long x;
    if (!v || *v != '#' || strlen(v) != 7)
        return -1;
    x = strtoul(v + 1, &end, 16);
    if (*end)
        return -1;
    return (int) x;
}

const char *cell_style_name(Book *b, int sh, int row, int col)
{
    Row *r;
    Cell *c = book_cell(b, sh, row, col, &r);
    Column *cl;
    const char *name = cell_attr(b, c, T("style-name"));
    if (!name && r)
        name = xml_attr(&b->tree.n[r->node], T("default-cell-style-name"));
    if (!name) {
        cl = column(b, sh, col);
        if (cl)
            name = xml_attr(&b->tree.n[cl->node], T("default-cell-style-name"));
    }
    return name;
}

XmlNode *lookup_cell_style(Book *b, const char *name, XmlTree **t)
{
    return name ? find_style(b, "table-cell", name, t) : NULL;
}

XmlNode *lookup_text_style(Book *b, const char *name, XmlTree **t)
{
    return name ? find_style(b, "text", name, t) : NULL;
}

void rich_style(Book *b, const char *name, CellStyle *out)
{
    const char *v;
    if (!name || !*name)
        return;
    v = property(b, "text", name, S("text-properties"), F("font-weight"));
    if (v)
        out->bold = !strcmp(v, "bold") || atoi(v) >= 600;
    v = property(b, "text", name, S("text-properties"), F("font-style"));
    if (v)
        out->italic = !strcmp(v, "italic") || !strcmp(v, "oblique");
    v = property(b, "text", name, S("text-properties"), S("text-underline-style"));
    if (v)
        out->underline = strcmp(v, "none") != 0;
    v = property(b, "text", name, S("text-properties"), F("color"));
    if (v)
        out->fg = colour(v);
}

void cell_style(Book *b, int sh, int row, int col, CellStyle *out)
{
    Row *r;
    Cell *c = book_cell(b, sh, row, col, &r);
    Column *cl;
    const char *name, *v;
    memset(out, 0, sizeof *out);
    out->fg = out->bg = -1;
    name = cell_attr(b, c, T("style-name"));
    if (!name && r)
        name = xml_attr(&b->tree.n[r->node], T("default-cell-style-name"));
    if (!name) {
        cl = column(b, sh, col);
        if (cl)
            name = xml_attr(&b->tree.n[cl->node], T("default-cell-style-name"));
    }
#define P(group,key) property(b,"table-cell",name,S(group),key)
    v = P("text-properties", F("font-weight"));
    out->bold = v && (!strcmp(v, "bold") || atoi(v) >= 600);
    v = P("text-properties", F("font-style"));
    out->italic = v && (!strcmp(v, "italic") || !strcmp(v, "oblique"));
    v = P("text-properties", S("text-underline-style"));
    out->underline = v && strcmp(v, "none");
    v = P("paragraph-properties", F("text-align"));
    if (v) {
        if (!strcmp(v, "center"))
            out->align = 3;
        else if (!strcmp(v, "right") || !strcmp(v, "end"))
            out->align = 2;
        else if (!strcmp(v, "left") || !strcmp(v, "start"))
            out->align = 1;
    }
    v = P("table-cell-properties", F("wrap-option"));
    out->wrap = v && !strcmp(v, "wrap");
    v = P("table-cell-properties", S("vertical-align"));
    out->valign = v && !strcmp(v, "middle") ? 1 : v && !strcmp(v, "bottom") ? 2 : 0;
    out->fg = colour(P("text-properties", F("color")));
    out->bg = colour(P("table-cell-properties", F("background-color")));
#undef P
}

/* Render the common, single-section ODF numeric formats. Unsupported
 * constructs fall back to the unformatted value rather than inventing a format. */
#define N(x) "urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0|" x
static const char *data_name(Book *b, int sh, int row, int col)
{
    Row *r;
    Cell *c = book_cell(b, sh, row, col, &r);
    Column *cl;
    const char *name, *v;
    XmlTree *t;
    XmlNode *n;
    int depth = 0, defaults = 0;
    name = cell_attr(b, c, T("style-name"));
    if (!name && r)
        name = xml_attr(&b->tree.n[r->node], T("default-cell-style-name"));
    if (!name) {
        cl = column(b, sh, col);
        if (cl)
            name = xml_attr(&b->tree.n[cl->node], T("default-cell-style-name"));
    }
    for (; ;) {
        if (!name && defaults++)
            return NULL;
        n = find_style(b, "table-cell", name, &t);
        if (n) {
            v = xml_attr(n, S("data-style-name"));
            if (v)
                return v;
            name = xml_attr(n, S("parent-style-name"));
        } else
            name = NULL;
        if (++depth > 32)
            return NULL;
    }
}

static int calendar_display(Book *b, XmlTree *t, XmlNode *n, double value, Buf *out)
{
    static const char *months[] = {
        "January",
        "February",
        "March",
        "April",
        "May",
        "June",
        "July",
        "August",
        "September",
        "October",
        "November",
        "December"
    };
    size_t i, j;
    XmlNode *q;
    const char *v;
    int y, m, d, h, mi, sec, wide, seen = 0;
    Buf tmp = {0};
    if (!date_parts(b, value, &y, &m, &d, &h, &mi, &sec))
        return 0;
    for (i = n->first; i != NO_NODE; i = t->n[i].next) {
        q = &t->n[i];
        if (q->kind == XN_TEXT || q->kind == XN_COMMENT)
            continue;
        v = xml_attr(q, N("style"));
        wide = v && !strcmp(v, "long");
        if (is(q, N("year"))) {
            fmt(&tmp, wide ? "%04d" : "%02d", wide ? y : y % 100);
            seen++;
        } else if (is(q, N("month"))) {
            v = xml_attr(q, N("textual"));
            if (v && !strcmp(v, "true"))
                add(&tmp, months[m - 1], wide ? strlen(months[m - 1]) : 3);
            else
                fmt(&tmp, wide ? "%02d" : "%d", m);
            seen++;
        } else if (is(q, N("day"))) {
            fmt(&tmp, wide ? "%02d" : "%d", d);
            seen++;
        } else if (is(q, N("hours"))) {
            fmt(&tmp, wide ? "%02d" : "%d", h);
            seen++;
        } else if (is(q, N("minutes"))) {
            fmt(&tmp, wide ? "%02d" : "%d", mi);
            seen++;
        } else if (is(q, N("seconds")) && !xml_attr(q, N("decimal-places"))) {
            fmt(&tmp, wide ? "%02d" : "%d", sec);
            seen++;
        } else if (is(q, N("text"))) {
            if (q->first == NO_NODE && q->close_start >= q->open_end) {
                size_t k;
                for (k = q->open_end; k < q->close_start; k++)
                    if (!isspace((unsigned char) t->raw[0][k]))
                        goto fail;
                add(&tmp, t->raw[0] + q->open_end, q->close_start - q->open_end);
            }
            for (j = q->first; j != NO_NODE; j = t->n[j].next) {
                if (t->n[j].kind != XN_TEXT)
                    goto fail;
                str(&tmp, t->n[j].value);
            }
        } else
            goto fail;
    }
    if (!seen)
        goto fail;
    str(out, tmp.s);
    free(tmp.s);
    return 1;
fail:
    free(tmp.s);
    return 0;
}

/* Human-readable summary of a data-style reference, without attempting to
 * interpret arbitrary custom ODF formatting patterns. */
void number_style_summary(Book *b, const char *name, char *out, size_t cap)
{
    XmlTree *t;
    XmlNode *n, *q;
    const char *v, *kind, *dec;
    int part;
    size_t i, k;
    if (!name) { snprintf(out, cap, "General"); return; }
    for (part = 0; part < 2; part++) {
        t = part ? &b->styles : &b->tree;
        for (i = 0; i < t->count; i++) {
            n = &t->n[i];
            v = xml_attr(n, S("name"));
            if (!v || strcmp(v, name) || n->kind != XN_ELEMENT) continue;
            if (is(n, N("number-style"))) kind = "Number";
            else if (is(n, N("currency-style"))) kind = "Currency";
            else if (is(n, N("percentage-style"))) kind = "Percentage";
            else if (is(n, N("date-style"))) kind = "Date";
            else if (is(n, N("time-style"))) kind = "Time";
            else continue;
            for (k = n->first; k != NO_NODE; k = t->n[k].next) {
                q = &t->n[k];
                if (!is(q, N("number"))) continue;
                dec = xml_attr(q, N("decimal-places"));
                if (dec) snprintf(out, cap, "%s (%s dp)", kind, dec);
                else snprintf(out, cap, "%s (automatic precision)", kind);
                return;
            }
            snprintf(out, cap, "%s (%s)", kind, name);
            return;
        }
    }
    snprintf(out, cap, "%s (custom/unresolved)", name);
}

int number_display(Book *b, int sh, int row, int col, double value, Buf *out)
{
    const char *name = data_name(b, sh, row, col), *v, *kind;
    XmlTree *t;
    XmlNode *n = NULL, *q;
    size_t i, j, k;
    int part, seen = 0, dec = 0, group = 0, min = 1;
    char raw[384], *dot, *p;
    Buf tmp = {0};
    if (!name)
        return 0;
    for (part = 0; part < 2 && !n; part++) {
        t = part ? &b->styles : &b->tree;
        for (i = 0; i < t->count; i++) {
            q = &t->n[i];
            v = xml_attr(q, S("name"));
            if (v && !strcmp(v, name) && q->kind == XN_ELEMENT && (!strcmp(q->name, N("number-style")) || !strcmp(q->name,
                        N("currency-style")) || !strcmp(q->name, N("percentage-style")) || !strcmp(q->name, N("date-style")) ||
                    !strcmp(q->name, N("time-style")))) {
                n = q;
                break;
            }
        }
    }
    if (!n)
        return 0;
    kind = n->name;
    if (!strcmp(kind, N("date-style")) || !strcmp(kind, N("time-style")))
        return calendar_display(b, t, n, value, out);
    if (!strcmp(kind, N("percentage-style")))
        value *= 100;
    if (!(value >= -1e100 && value <= 1e100))
        return 0;
    for (i = n->first; i != NO_NODE; i = t->n[i].next) {
        q = &t->n[i];
        if (q->kind == XN_TEXT || q->kind == XN_COMMENT)
            continue;
        if (is(q, N("number"))) {
            if (seen++ || q->first != NO_NODE || xml_attr(q, N("display-factor")) || xml_attr(q,
                    N("decimal-replacement")))
                goto fail;
            v = xml_attr(q, N("decimal-places"));
            /* No fixed precision in a plain number style: use the normal
             * numeric renderer instead of rounding to zero decimal places. */
            if (!v && !strcmp(kind, N("number-style")) && q->next == NO_NODE && i == n->first &&
                !xml_attr(q, N("grouping")) && !xml_attr(q, N("min-decimal-places")) &&
                (!xml_attr(q, N("min-integer-digits")) || !strcmp(xml_attr(q, N("min-integer-digits")), "1"))) goto fail;
            dec = v ? atoi(v) : 0;
            v = xml_attr(q, N("min-decimal-places"));
            if (v && atoi(v) != dec)
                goto fail;
            v = xml_attr(q, N("min-integer-digits"));
            min = v ? atoi(v) : 1;
            if (dec < 0 || dec > 15 || min < 1 || min > 30)
                goto fail;
            v = xml_attr(q, N("grouping"));
            group = v && !strcmp(v, "true");
            sprintf(raw, "%0*.*f", min + (dec ? dec + 1 : 0) + (value < 0 ? 1 : 0), dec, value);
            p = raw;
            if (*p == '-') {
                str(&tmp, "-");
                p++;
            }
            dot = strchr(p, '.');
            if (!dot)
                dot = p + strlen(p);
            for (; p < dot; p++) {
                if (group && p != raw && p[-1] != '-' && (dot - p) % 3 == 0)
                    str(&tmp, ",");
                add(&tmp, p, 1);
            }
            str(&tmp, dot);
        } else if (is(q, N("text")) || is(q, N("currency-symbol"))) {
            for (j = q->first; j != NO_NODE; j = t->n[j].next) {
                if (t->n[j].kind != XN_TEXT)
                    goto fail;
                if (t->n[j].value)
                    str(&tmp, t->n[j].value);
            }
        } else
            goto fail;
    }
    if (seen != 1)
        goto fail;
    /* Negative currency convention is a leading minus, not a minus after $. */
    if (value < 0 && tmp.s && tmp.s[0] != '-') {
        for (k = 0; k < tmp.n; k++)
            if (tmp.s[k] == '-')
                break;
        if (k < tmp.n) {
            memmove(tmp.s + 1, tmp.s, k);
            tmp.s[0] = '-';
        }
    }
    str(out, tmp.s ? tmp.s : "");
    free(tmp.s);
    return 1;
fail:
    free(tmp.s);
    return 0;
}

/* Physical print dimensions, not the rounded terminal grid projection. */
double print_length(const char *v, double fallback)
{
    char *end;
    double x;
    if (!v)
        return fallback;
    x = strtod(v, &end);
    if (end == v || !(x >= 0) || x > 100000)
        return fallback;
    if (!strcmp(end, "cm"))
        x *= 72 / 2.54;
    else if (!strcmp(end, "mm"))
        x *= 72 / 25.4;
    else if (!strcmp(end, "in"))
        x *= 72;
    else if (!strcmp(end, "pc"))
        x *= 12;
    else if (!strcmp(end, "px"))
        x *= 0.75;
    else if (strcmp(end, "pt"))
        return fallback;
    return x;
}

double column_points(Book *b, int sh, int col)
{
    Column *c = column(b, sh, col);
    const char *name = c ? xml_attr(&b->tree.n[c->node], T("style-name")) : NULL;
    double v = print_length(property(b, "table-column", name, S("table-column-properties"), S("column-width")),
        98);
    return v > 0 ? v : 98;
}

double row_points(Book *b, int sh, int row)
{
    Row *r;
    const char *name;
    double v;
    book_cell(b, sh, row, 0, &r);
    name = r ? xml_attr(&b->tree.n[r->node], T("style-name")) : NULL;
    v = print_length(property(b, "table-row", name, S("table-row-properties"), S("row-height")), 15);
    return v > 0 ? v : 15;
}

double cell_print_size(Book *b, int sh, int r, int c)
{
    double v = print_length(property(b, "table-cell", cell_style_name(b, sh, r, c), S("text-properties"), F("font-size")),
        10);
    return v >= 4 && v <= 144 ? v : 10;
}

const char *sheet_master(Book *b, int sh)
{
    const char *name = xml_attr(&b->tree.n[b->s[sh].node], T("style-name"));
    XmlTree *t;
    XmlNode *n;
    int depth = 0;
    while (name && depth++ < 32) {
        const char *v;
        n = find_style(b, "table", name, &t);
        if (!n)
            break;
        v = xml_attr(n, S("master-page-name"));
        if (v)
            return v;
        name = xml_attr(n, S("parent-style-name"));
    }
    return "Default";
}

/* Map standard printer families without requiring installed font files. */
int cell_print_font(Book *b, int sh, int r, int c)
{
    const char *name = cell_style_name(b, sh, r, c), *v, *family;
    XmlTree *t;
    size_t i;
    int part;
    family = property(b, "table-cell", name, S("text-properties"), F("font-family"));
    if (!family) {
        v = property(b, "table-cell", name, S("text-properties"), S("font-name"));
        family = v;
        if (v)
            for (part = 0; part < 2; part++) {
                t = part ? &b->styles : &b->tree;
                for (i = 0; i < t->count; i++)
                    if (is(&t->n[i], S("font-face"))) {
                        const char *n = xml_attr(&t->n[i], S("name"));
                        if (n && !strcmp(n, v)) {
                            const char *f = xml_attr(&t->n[i], NS_SVG "|font-family");
                            if (f)
                                family = f;
                        }
                    }
            }
    }
    if (family) {
        char tmp[128];
        size_t n;
        for (n = 0; n < sizeof tmp - 1 && family[n]; n++)
            tmp[n] = tolower((unsigned char) family[n]);
        tmp[n] = 0;
        if (strstr(tmp, "courier") || strstr(tmp, "mono") || strstr(tmp, "consolas"))
            return 0;
        if (strstr(tmp, "times") || strstr(tmp, "liberation serif") || strstr(tmp, "nimbus roman") || strstr(tmp,
                "cambria"))
            return 8;
        if (strstr(tmp, "palatino") || strstr(tmp, "palladio"))
            return 12;
    }
    return 4;
}

const char *cell_print_border(Book *b, int sh, int r, int c, const char *side)
{
    const char *name = cell_style_name(b, sh, r, c), *v = property(b, "table-cell", name, S("table-cell-properties"),
        side);
    return v ? v : property(b, "table-cell", name, S("table-cell-properties"), F("border"));
}

/* Native manual page breaks and hidden axes. */
int print_axis_info(Book *b, int sh, int axis, int at, int *header, int *before, int *after)
{
    Row *r = NULL;
    Column *c = NULL;
    XmlNode *n;
    size_t id, p;
    const char *name, *v, *family, *group;
    *header = *before = *after = 0;
    if (axis) {
        c = column(b, sh, at);
        if (!c)
            return 1;
        id = c->node;
        family = "table-column";
        group = S("table-column-properties");
    } else {
        book_cell(b, sh, at, 0, &r);
        if (!r)
            return 1;
        id = r->node;
        family = "table-row";
        group = S("table-row-properties");
    }
    n = &b->tree.n[id];
    name = xml_attr(n, T("style-name"));
    v = property(b, family, name, group, F("break-before"));
    *before = v && !strcmp(v, "page") && at == (axis ? c->col : r->row);
    v = property(b, family, name, group, F("break-after"));
    *after = v && !strcmp(v, "page") && at == (axis ? c->col + c->count - 1 : r->row + r->count - 1);
    for (p = n->parent; p != NO_NODE; p = b->tree.n[p].parent) {
        XmlNode *a = &b->tree.n[p];
        if (is(a, axis ? T("table-header-columns") : T("table-header-rows")))
            *header = 1;
    }
    v = xml_attr(n, T("visibility"));
    if (v && strcmp(v, "visible"))
        return 0;
    return 1;
}

/* Portable shared clipboard: flatten the effective cell style and copy a
 * self-contained number style. No foreign style identifiers or raw XML are
 * injected into the destination. Complex conditional styles are refused. */
#define CLIP_NS " xmlns:s=\"" NS_STY "\" xmlns:f=\"" NS_FO "\" xmlns:n=\"urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0\""
#define CLIP_PROPS 192
static const char *clip_groups[] = {S("table-cell-properties"), S("paragraph-properties"),
    S("text-properties")};
static int clip_group(const char *name)
{
    int i;
    for (i = 0; i < 3; i++)
        if (!strcmp(name, clip_groups[i]))
            return i;
    return -1;
}

static int clip_qname(Buf *out, const char *name)
{
    const char *p = strchr(name, '|');
    size_t n;
    if (!p)
        return 0;
    n = p - name;
    if (n == strlen(NS_STY) && !strncmp(name, NS_STY, n))
        str(out, "s:");
    else if (n == strlen(NS_FO) && !strncmp(name, NS_FO, n))
        str(out, "f:");
    else if (n == strlen("urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0") && !strncmp(name, N(""), n))
        str(out, "n:");
    else
        return 0;
    str(out, p + 1);
    return 1;
}

static int clip_attr(Buf *out, const char *key, const char *value)
{
    str(out, " ");
    if (!clip_qname(out, key))
        return 0;
    str(out, "=\"");
    escxml(out, value);
    str(out, "\"");
    return 1;
}

static int clip_prop_ok(const char *key)
{
    /* Literal style/FO properties only; named references require resolution. */
    if (strncmp(key, NS_STY "|", strlen(NS_STY) + 1) && strncmp(key, NS_FO "|", strlen(NS_FO) + 1))
        return 0;
    if (strstr(key, "-name") || strstr(key, "href") || strstr(key, "-id") || strstr(key, "-style-name"))
        return 0;
    return 1;
}

static const char *clip_font_family(Book *b, const char *name)
{
    size_t i;
    int part;
    XmlTree *t;
    const char *v;
    for (part = 0; part < 2; part++) {
        t = part ? &b->styles : &b->tree;
        for (i = 0; i < t->count; i++)
            if (is(&t->n[i], S("font-face"))) {
                v = xml_attr(&t->n[i], S("name"));
                if (v && !strcmp(v, name)) {
                    v = xml_attr(&t->n[i], NS_SVG "|font-family");
                    return v ? v : name;
                }
            }
    }
    return NULL;
}

static int clip_number_kind(const char *name, int root)
{
    static const char *roots[] = {
        N("number-style"),
        N("currency-style"),
        N("percentage-style"),
        N("date-style"),
        N("time-style"),
        N("boolean-style"),
        N("text-style"),
        NULL
    };
    static const char *children[] = {
        N("number"),
        N("text"),
        N("currency-symbol"),
        N("year"),
        N("month"),
        N("day"),
        N("day-of-week"),
        N("hours"),
        N("minutes"),
        N("seconds"),
        N("am-pm"),
        N("quarter"),
        N("week-of-year"),
        N("era"),
        N("boolean"),
        N("text-content"),
        N("scientific-number"),
        N("fraction"),
        N("embedded-text"),
        S("text-properties"),
        NULL
    };
    const char **list = root ? roots : children;
    int i;
    for (i = 0; list[i]; i++)
        if (!strcmp(name, list[i]))
            return 1;
    return 0;
}

static int clip_number(XmlTree *t, XmlNode *n, const char *name, Buf *out, int depth)
{
    size_t i;
    const char *key;
    XmlNode *q;
    if (depth > 4 || !clip_number_kind(n->name, !depth))
        return 0;
    str(out, "<");
    if (!clip_qname(out, n->name))
        return 0;
    if (!depth) {
        str(out, CLIP_NS);
        if (!clip_attr(out, S("name"), name))
            return 0;
    }
    for (i = 0; i < n->na; i++) {
        key = n->a[i].name;
        if (!depth && !strcmp(key, S("name")))
            continue;
        if (strncmp(key, N(""), strlen(N(""))) && strcmp(key, S("volatile")) && !(is(n, S("text-properties")) &&
                clip_prop_ok(key)))
            return 0;
        if (!clip_attr(out, key, n->a[i].value))
            return 0;
    }
    str(out, ">");
    if (n->first == NO_NODE && n->close_start >= n->open_end && (is(n, N("text")) || is(n, N("currency-symbol")) ||
            is(n, N("embedded-text")))) {
        for (i = n->open_end; i < n->close_start; i++)
            if (!isspace((unsigned char) t->raw[0][i]))
                return 0;
        add(out, t->raw[0] + n->open_end, n->close_start - n->open_end);
    }
    for (i = n->first; i != NO_NODE; i = t->n[i].next) {
        q = &t->n[i];
        if (q->kind == XN_TEXT)
            escxml(out, q->value);
        else if (q->kind == XN_ELEMENT) {
            if (!clip_number(t, q, name, out, depth + 1))
                return 0;
        } else if (q->kind != XN_COMMENT)
            return 0;
    }
    str(out, "</");
    clip_qname(out, n->name);
    str(out, ">");
    return 1;
}

static XmlNode *clip_data(Book *b, const char *name, XmlTree **where)
{
    int part;
    size_t i;
    XmlTree *t;
    const char *v;
    for (part = 0; part < 2; part++) {
        t = part ? &b->styles : &b->tree;
        for (i = 0; i < t->count; i++)
            if (t->n[i].kind == XN_ELEMENT && clip_number_kind(t->n[i].name, 1)) {
                v = xml_attr(&t->n[i], S("name"));
                if (v && !strcmp(v, name)) {
                    *where = t;
                    return &t->n[i];
                }
            }
    }
    return NULL;
}

int clip_style_export(Book *b, int sh, int row, int col, Buf *out)
{
    const char *name = cell_style_name(b, sh, row, col), *data = NULL, *key, *value, *parent;
    XmlTree *t;
    XmlNode *n, *q;
    int depth = 0, defaults = 0, g, k, ng[3] = {0, 0, 0};
    size_t i, j;
    const char *keys[3][CLIP_PROPS], *vals[3][CLIP_PROPS];
    while (1) {
        if (!name && defaults++)
            break;
        n = find_style(b, "table-cell", name, &t);
        if (!n) {
            if (name)
                goto fail;
            break;
        }
        if (!data)
            data = xml_attr(n, S("data-style-name"));
        for (i = 0; i < n->na; i++) {
            key = n->a[i].name;
            if (strcmp(key, S("name")) && strcmp(key, S("family")) && strcmp(key, S("display-name")) && strcmp(key,
                    S("parent-style-name")) && strcmp(key, S("data-style-name")) && strcmp(key, S("class")))
                goto fail;
        }
        for (i = n->first; i != NO_NODE; i = t->n[i].next) {
            q = &t->n[i];
            if (q->kind == XN_COMMENT)
                continue;
            if (q->kind != XN_ELEMENT || (g = clip_group(q->name)) < 0 || q->first != NO_NODE)
                goto fail;
            for (j = 0; j < q->na; j++) {
                key = q->a[j].name;
                value = q->a[j].value;
                if (!strcmp(key, S("font-name")) || !strcmp(key, S("font-name-asian")) || !strcmp(key,
                        S("font-name-complex"))) {
                    if (!strcmp(key, S("font-name")))
                        key = F("font-family");
                    else if (!strcmp(key, S("font-name-asian")))
                        key = S("font-family-asian");
                    else
                        key = S("font-family-complex");
                    value = clip_font_family(b, value);
                    if (!value)
                        goto fail;
                }
                if (!clip_prop_ok(key))
                    goto fail;
                for (k = 0; k < ng[g]; k++)
                    if (!strcmp(keys[g][k], key))
                        break;
                if (k == ng[g]) {
                    if (k == CLIP_PROPS)
                        goto fail;
                    keys[g][k] = key;
                    vals[g][k] = value;
                    ng[g]++;
                }
            }
        }
        parent = xml_attr(n, S("parent-style-name"));
        name = parent;
        if (++depth > 32)
            goto fail;
    }
    str(out, "<clip" CLIP_NS ">");
    if (data) {
        n = clip_data(b, data, &t);
        if (!n || !clip_number(t, n, "data", out, 0))
            goto fail;
    }
    str(out, "<s:style s:name=\"cell\" s:family=\"table-cell\"");
    if (data)
        str(out, " s:data-style-name=\"data\"");
    str(out, ">");
    for (g = 0; g < 3; g++)
        if (ng[g]) {
            str(out, "<");
            clip_qname(out, clip_groups[g]);
            for (k = 0; k < ng[g]; k++)
                if (!clip_attr(out, keys[g][k], vals[g][k]))
                    goto fail;
            str(out, "/>");
        }
    str(out, "</s:style></clip>");
    return 1;
fail:
    err("Shared formatting cannot transfer this conditional or complex style");
    return 0;
}

/* Validate and reconstruct the portable fragment under fresh names. */
int clip_style_import(const char *xml, const char *style, const char *data, Buf *out)
{
    XmlTree t = {0};
    XmlNode *n, *root = NULL, *cell = NULL, *num = NULL, *q;
    size_t i, j, k;
    int ok = 0, g, seen[3] = {0, 0, 0};
    const char *v;
    if (strlen(xml) > 128u*1024u || !tree_parse(&t, 0, "clipboard", xml, strlen(xml)) || t.limited)
        goto done;
    for (i = t.n[0].first; i != NO_NODE; i = t.n[i].next) {
        if (root || !is(&t.n[i], "clip"))
            goto done;
        root = &t.n[i];
    }
    if (!root || root->na)
        goto done;
    for (i = root->first; i != NO_NODE; i = t.n[i].next) {
        n = &t.n[i];
        if (is(n, S("style")) && !cell)
            cell = n;
        else if (n->kind == XN_ELEMENT && clip_number_kind(n->name, 1) && !num)
            num = n;
        else
            goto done;
    }
    if (!cell || (v = xml_attr(cell, S("name"))) == NULL || strcmp(v, "cell") || (v = xml_attr(cell,
                S("family"))) == NULL || strcmp(v, "table-cell"))
        goto done;
    v = xml_attr(cell, S("data-style-name"));
    if ((v != NULL) != (num != NULL) || (v && strcmp(v, "data")) || cell->na != (num ? 3u : 2u))
        goto done;
    if (num) {
        v = xml_attr(num, S("name"));
        if (!v || strcmp(v, "data") || !clip_number(&t, num, data, out, 0))
            goto done;
    }
    str(out, "<s:style" CLIP_NS);
    clip_attr(out, S("name"), style);
    str(out, " s:family=\"table-cell\"");
    if (num)
        clip_attr(out, S("data-style-name"), data);
    str(out, ">");
    for (j = cell->first; j != NO_NODE; j = t.n[j].next) {
        q = &t.n[j];
        if (q->kind != XN_ELEMENT || (g = clip_group(q->name)) < 0 || seen[g]++ || q->first != NO_NODE)
            goto done;
        str(out, "<");
        clip_qname(out, q->name);
        for (k = 0; k < q->na; k++)
            if (!clip_prop_ok(q->a[k].name) || !clip_attr(out, q->a[k].name, q->a[k].value))
                goto done;
        str(out, "/>");
    }
    str(out, "</s:style>");
    ok = 1;
done:
    tree_free(&t);
    if (!ok)
        err("Invalid or unsupported portable cell style");
    return ok;
}
