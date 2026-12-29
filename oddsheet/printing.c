/* Native, read-only PostScript projection. Physical dimensions are in points. */
#include "sheet.h"
#include "../oddtext/psmetrics.h"
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <math.h>
#include <ctype.h>
#define S(x) NS_STY "|" x
#define F(x) NS_FO "|" x
#define PRINT_LIMIT 250000L
#define PAGE_LIMIT 1000
static XmlNode *named(XmlTree *t, const char *tag, const char *name)
{
    size_t i;
    const char *v;
    for (i = 0; i < t->count; i++)
        if (t->n[i].kind == XN_ELEMENT && !strcmp(t->n[i].name, tag)) {
            v = xml_attr(&t->n[i], S("name"));
            if (v && name && !strcmp(v, name))
                return &t->n[i];
        }
    return NULL;
}

static XmlNode *child(XmlTree *t, XmlNode *n, const char *tag)
{
    size_t i;
    if (!n)
        return NULL;
    for (i = n->first; i != NO_NODE; i = t->n[i].next)
        if (t->n[i].kind == XN_ELEMENT && !strcmp(t->n[i].name, tag))
            return &t->n[i];
    return NULL;
}

static const char *attr(XmlNode *n, const char *key)
{
    return n ? xml_attr(n, key) : NULL;
}

static double length(XmlNode *n, const char *key, double fallback)
{
    return print_length(attr(n, key), fallback);
}

static int range(const char *p, int *r0, int *c0, int *r1, int *c1)
{
    if (!cell_address(&p, r0, c0))
        return 0;
    *r1 = *r0;
    *c1 = *c0;
    if (*p == ':') {
        p++;
        if (!cell_address(&p, r1, c1))
            return 0;
    }
    return !*p && *r0 <= *r1 && *c0 <= *c1;
}

/* Single native range, optionally with quoted sheet qualifiers. Reject rather
 * than silently printing the wrong region for multiple/foreign ranges. */
int sheet_native_range(const char *p, const char *sheet, int *r0, int *c0, int *r1, int *c1)
{
    char a[64], b[64];
    Buf q = {0};
    int i, quoted = 0, ok = 0;
    const char *start = p, *dot = NULL, *end;
    for (i = 0; i < 2; i++) {
        dot = NULL;
        quoted = 0;
        start = p;
        while (*p) {
            if (*p == '\'') {
                if (quoted && p[1] == '\'') {
                    p += 2;
                    continue;
                }
                quoted = !quoted;
            }
            if (!quoted && *p == ':')
                break;
            if (!quoted && *p == '.')
                dot = p;
            if (!quoted && *p == ' ')
                goto done;
            p++;
        }
        if (quoted)
            goto done;
        if (dot && dot > start) {
            const char *s = start;
            if (*s == '$')
                s++;
            if (*s == '\'') {
                s++;
                while (s < dot - 1) {
                    if (*s == '\'' && s[1] == '\'')
                        s++;
                    add(&q, s++, 1);
                }
                if (dot[-1] != '\'')
                    goto done;
            } else {
                if (s > dot)
                    goto done;
                add(&q, s, dot - s);
            }
            if (strcmp(q.s ? q.s : "", sheet))
                goto done;
            free(q.s);
            memset(&q, 0, sizeof q);
        }
        start = dot ? dot + 1 : start;
        end = p;
        if (end - start >= 63 || end == start)
            goto done;
        memcpy(i ? b : a, start, end - start);
        (i ? b : a)[end - start] = 0;
        if (!*p) {
            if (!i)
                strcpy(b, a);
            break;
        }
        if (i)
            goto done;
        p++;
        if (!*p)
            goto done;
    }
    p = a;
    if (!cell_address(&p, r0, c0) || *p)
        goto done;
    p = b;
    if (!cell_address(&p, r1, c1) || *p)
        goto done;
    ok = *r0 <= *r1 && *c0 <= *c1;
done:
    free(q.s);
    return ok;
}

static void used(Book *b, int sh, int *r1, int *c1)
{
    Sheet *s = &b->s[sh];
    size_t i, j;
    Row *r;
    Cell *c;
    int mr, mc;
    *r1 = *c1 = 0;
    for (i = 0; i < s->n; i++) {
        r = &s->rows[i];
        for (j = 0; j < r->n; j++) {
            c = &r->cells[j];
            if (cell_span(b, sh, r->row, c->col, &mr, &mc)) {
                int last_r = r->row + r->count + mr - 2, last_c = c->col + c->count + mc - 2;
                if (last_r >= ROWMAX)
                    last_r = ROWMAX - 1;
                if (last_c >= COLMAX)
                    last_c = COLMAX - 1;
                if (last_r > *r1)
                    *r1 = last_r;
                if (last_c > *c1)
                    *c1 = last_c;
            }
            if (!*c->text && !cell_attr(b, c, T("formula")) && !cell_attr(b, c, O("value-type")))
                continue;
            if (r->row + r->count - 1 > *r1)
                *r1 = r->row + r->count - 1;
            if (c->col + c->count - 1 > *c1)
                *c1 = c->col + c->count - 1;
        }
    }
}

/* Detect a selection cutting through a merge, even if its anchor is outside
 * the selection. Repeated anchor runs are bounded by their stored extents. */
static int clipped_merges(Book *b, int sh, int r0, int c0, int r1, int c1)
{
    Sheet *s = &b->s[sh];
    size_t i, j;
    int mr, mc, ar, ac, er, ec;
    Row *r;
    Cell *c;
    for (i = 0; i < s->n; i++) {
        r = &s->rows[i];
        if (r->row > r1)
            break;
        for (j = 0; j < r->n; j++) {
            c = &r->cells[j];
            if (c->col > c1)
                break;
            if (!cell_span(b, sh, r->row, c->col, &mr, &mc))
                continue;
            ar = r->row;
            ac = c->col;
            er = ar + r->count + mr - 2;
            ec = ac + c->count + mc - 2;
            if (er < r0 || ec < c0)
                continue;
            if (ar < r0 || ac < c0 || er > r1 || ec > c1)
                return 1;
        }
    }
    return 0;
}

static int encode(uint32_t ch, int *warn)
{
    static const uint32_t extra[] = {
        0x20ac,
        0,
        0x201a,
        0x0192,
        0x201e,
        0x2026,
        0x2020,
        0x2021,
        0x02c6,
        0x2030,
        0x0160,
        0x2039,
        0x0152,
        0,
        0x017d,
        0,
        0,
        0x2018,
        0x2019,
        0x201c,
        0x201d,
        0x2022,
        0x2013,
        0x2014,
        0x02dc,
        0x2122,
        0x0161,
        0x203a,
        0x0153,
        0,
        0x017e,
        0x0178
    };
    int i;
    if ((ch >= 32 && ch <= 126) || (ch >= 160 && ch <= 255))
        return ch;
    if (ch == '\t')
        return ' ';
    for (i = 0; i < 32; i++)
        if (extra[i] && extra[i] == ch)
            return i + 128;
    *warn |= 1;
    return '?';
}

static void literal(FILE *f, const char *s, size_t n)
{
    size_t i;
    unsigned char c;
    fputc('(', f);
    for (i = 0; i < n; i++) {
        c = (unsigned char) s[i];
        if (c < 32 || c >= 127 || c == '(' || c == ')' || c == '\\')
            fprintf(f, "\\%03o", c);
        else
            fputc(c, f);
    }
    fputc(')', f);
}

static void rgb(FILE *f, int c)
{
    fprintf(f, "%.4f %.4f %.4f setrgbcolor\n", ((c >> 16)&255) / 255.0, ((c >> 8)&255) / 255.0,
        (c&255) / 255.0);
}

static void text(Book *b, int sh, int r, int c, Buf *out, int *numeric)
{
    Cell *cell = book_cell(b, sh, r, c, NULL);
    const char *type = cell_attr(b, cell, O("value-type"));
    double v;
    *numeric = 0;
    cell_display(b, sh, r, c, out);
    if (cell_attr(b, cell, T("formula")) || (type && strcmp(type, "string") && strcmp(type, "boolean"))) {
        if (formula_eval(b, sh, r, c, &v, 0) == E_OK) {
            Buf formatted = {0};
            *numeric = 1;
            if (number_display(b, sh, r, c, v, &formatted)) {
                free(out->s);
                *out = formatted;
            } else
                free(formatted.s);
        }
    }
}

/* Layout lines using the same base-font advances as Oddtext. */
static int lines(FILE *f, const char *s, int font, double size, double width, double x, double y, int align, int wrap,
    int max, int underline, int *warn)
{
    Buf bytes = {0};
    size_t i = 0, n = strlen(s), a, z, k, last;
    double w, advance, offset;
    int ch, count = 0;
    while (i < n) {
        uint32_t u = utfget(s, n, &i);
        char c = (char)(u == '\n' ? '\n' : encode(u, warn));
        add(&bytes, &c, 1);
    }
    a = 0;
    do {
        z = a;
        last = a;
        w = 0;
        while (z < bytes.n && bytes.s[z] != '\n') {
            ch = (unsigned char) bytes.s[z];
            advance = ps_width[font][ch - 32]*size / 1000;
            if (wrap && z > a && w + advance > width) {
                if (last > a)
                    z = last;
                break;
            }
            w += advance;
            z++;
            if (ch == ' ')
                last = z;
        }
        w = 0;
        for (k = a; k < z; k++)
            w += ps_width[font][(unsigned char) bytes.s[k] - 32]*size / 1000;
        if (f && (count >= max || w > width + 0.01))
            *warn |= 2;
        if (f && count < max) {
            offset = align == 2 ? width - w : align == 3 ? (width - w) / 2 : 0;
            if (offset < 0)
                offset = 0;
            fprintf(f, "%.3f %.3f moveto ", x + offset, y - count*size*1.2);
            literal(f, bytes.s ? bytes.s + a : "", z - a);
            fputs(" show\n", f);
            if (underline && w > 0)
                fprintf(f, "%.3f setlinewidth newpath %.3f %.3f moveto %.3f %.3f lineto stroke\n", size / 18, x + offset,
                    y - count*size*1.2 - size*0.12, x + offset + w, y - count*size*1.2 - size*0.12);
        }
        count++;
        a = z;
        if (a < bytes.n && bytes.s[a] == '\n')
            a++;
        else if (wrap)
            while (a < bytes.n && bytes.s[a] == ' ')
                a++;
    } while (a < bytes.n);
    free(bytes.s);
    return count;
}

static double text_width(const char *s, int font, double size, int *warn)
{
    size_t i = 0, n = strlen(s);
    double w = 0;
    while (i < n) {
        uint32_t ch = utfget(s, n, &i);
        if (ch == '\n')
            break;
        w += ps_width[font][encode(ch, warn) - 32]*size / 1000;
    }
    return w;
}

static int font_for(Book *b, int sh, int r, int c, CellStyle *s)
{
    return cell_print_font(b, sh, r, c) + s->bold + 2*s->italic;
}

static int border_visible(Book *b, int sh, int r, int c, const char *side)
{
    const char *v = cell_print_border(b, sh, r, c, side);
    return v && strcmp(v, "none") && strcmp(v, "hidden") && print_length(v, 0.5) > 0;
}

static void cell_borders(FILE *f, Book *b, int sh, int r, int c, double x, double y, double w, double h)
{
    static const char *sides[] = {F("border-left"), F("border-right"), F("border-top"), F("border-bottom")};
    int i, colour;
    const char *v, *p;
    char dim[64];
    double width, xx, yy, ex, ey;
    for (i = 0; i < 4; i++) {
        v = cell_print_border(b, sh, r, c, sides[i]);
        if (!v || !strcmp(v, "none") || !strcmp(v, "hidden"))
            continue;
        if (sscanf(v, "%63s", dim) != 1)
            continue;
        width = print_length(dim, 0.5);
        if (width <= 0)
            continue;
        p = strchr(v, '#');
        colour = p ? (int) strtol(p + 1, NULL, 16) : 0;
        rgb(f, colour);
        xx = x + (i == 1 ? w : 0);
        yy = y - (i == 3 ? h : 0);
        ex = xx + (i >= 2 ? w : 0);
        ey = yy - (i < 2 ? h : 0);
        fprintf(f, "%.3f setlinewidth newpath %.3f %.3f moveto %.3f %.3f lineto stroke\n", width, xx, yy, ex,
            ey);
    }
}

/* Single-line flat rich text uses each run's font metrics, colour and
 * underline. Wrapped and multi-paragraph cells retain the safe projection. */
static int print_rich(FILE *f, Book *b, int sh, int r, int c, const char *plain, CellStyle *base, double size, double width,
    double x, double y, int align, int *warn)
{
    int n, i, font;
    size_t off = 0, len = strlen(plain);
    double total = 0, w, offset;
    Buf text = {0}, style = {0};
    CellStyle st;
    Cell *cell = book_cell(b, sh, r, c, NULL);
    if (!cell || cell_simple(b, cell) || base->wrap || strchr(plain, '\n') || cell_attr(b, cell, T("formula")))
        return 0;
    n = book_rich_run(b, sh, r, c, 0, NULL, NULL);
    if (n <= 0 || n > 128)
        return 0;
    for (i = 1; i <= n; i++) {
        book_rich_run(b, sh, r, c, i, &text, &style);
        if (off + text.n > len || (text.n && strncmp(plain + off, text.s, text.n)))
            goto fail;
        off += text.n;
        st = *base;
        rich_style(b, style.s, &st);
        font = font_for(b, sh, r, c, &st);
        total += text_width(text.s ? text.s : "", font, size, warn);
        text.n = style.n = 0;
        if (text.s)
            text.s[0] = 0;
        if (style.s)
            style.s[0] = 0;
    }
    if (off != len)
        goto fail;
    offset = align == 2 ? width - total : align == 3 ? (width - total) / 2 : 0;
    if (offset < 0)
        offset = 0;
    if (total > width)
        *warn |= 2;
    for (i = 1; i <= n; i++) {
        book_rich_run(b, sh, r, c, i, &text, &style);
        st = *base;
        rich_style(b, style.s, &st);
        font = font_for(b, sh, r, c, &st);
        w = text_width(text.s ? text.s : "", font, size, warn);
        rgb(f, st.fg < 0 ? 0 : st.fg);
        fprintf(f, "F%d %.3f scalefont setfont\n", font, size);
        if (text.n)
            lines(f, text.s, font, size, w + 0.1, x + offset, y, 1, 0, 1, st.underline, warn);
        offset += w;
        text.n = style.n = 0;
        if (text.s)
            text.s[0] = 0;
        if (style.s)
            style.s[0] = 0;
    }
    free(text.s);
    free(style.s);
    return 1;
fail:
    free(text.s);
    free(style.s);
    return 0;
}

static void cell_print(FILE *f, Book *b, int sh, int r, int c, double x, double y, double w, double h, int grid, int pass,
    int end, const double *widths, int c0, int *warn)
{
    CellStyle s;
    Buf out = {0};
    int num, font, max, j, nlines, mr, mc;
    double size, span, offset;
    cell_style(b, sh, r, c, &s);
    size = cell_print_size(b, sh, r, c);
    font = font_for(b, sh, r, c, &s);
    if (!pass && s.bg >= 0) {
        rgb(f, s.bg);
        fprintf(f, "%.3f %.3f %.3f %.3f rectfill\n", x, y - h, w, h);
    }
    if (!pass && grid) {
        fputs("0.78 setgray 0.25 setlinewidth\n", f);
        fprintf(f, "%.3f %.3f %.3f %.3f rectstroke\n", x, y - h, w, h);
    }
    if (!pass) {
        cell_borders(f, b, sh, r, c, x, y, w, h);
        return;
    }
    if (cell_covered(b, book_cell(b, sh, r, c, NULL)))
        return;
    text(b, sh, r, c, &out, &num);
    if (out.n) {
        span = w;
        if (!cell_span(b, sh, r, c, &mr, &mc) && !num && !s.wrap && s.align <= 1 && !strchr(out.s, '\n'))
            for (j = c + 1; j < end; j++) {
                Cell *next = book_cell(b, sh, r, j, NULL);
                CellStyle ns;
                if (next && (*next->text || cell_attr(b, next, T("formula")) || cell_attr(b, next, O("value-type")) ||
                        !cell_simple(b, next)))
                    break;
                cell_style(b, sh, r, j, &ns);
                if (ns.bg >= 0 || border_visible(b, sh, r, j, F("border-left")) || border_visible(b, sh, r, j - 1,
                        F("border-right")))
                    break;
                span += widths[j - c0];
            }
        w = span;
        fprintf(f, "gsave %.3f %.3f %.3f %.3f rectclip\n", x, y - h, w, h);
        rgb(f, s.fg < 0 ? 0 : s.fg);
        fprintf(f, "F%d %.3f scalefont setfont\n", font, size);
        max = (int)((h - 2) / (size*1.2));
        if (max < 1)
            max = 1;
        if (num && !s.wrap && text_width(out.s, font, size, warn) > w - 4) {
            *warn |= 2;
            lines(f, "###", font, size, w > 4 ? w - 4 : 1, x + 2, y - size - 1, 2, 0, 1, 0, warn);
        } else {
            offset = 0;
            if (s.valign) {
                nlines = lines(NULL, out.s, font, size, w > 4 ? w - 4 : 1, 0, 0, 0, s.wrap, 0, 0, warn);
                if (nlines < max) {
                    offset = h - 2 - nlines*size*1.2;
                    if (offset < 0)
                        offset = 0;
                    if (s.valign == 1)
                        offset /= 2;
                }
            }
            if (!print_rich(f, b, sh, r, c, out.s, &s, size, w > 4 ? w - 4 : 1, x + 2, y - size - 1 - offset,
                    s.align ? s.align : (num ? 2 : 1), warn))
                lines(f, out.s, font, size, w > 4 ? w - 4 : 1, x + 2, y - size - 1 - offset,
                    s.align ? s.align : (num ? 2 : 1), s.wrap, max, s.underline, warn);
        }
        fputs("grestore\n", f);
    }
    free(out.s);
}

/* Native print titles and page breaks. The leading contiguous title group
 * is repeated on subsequent bands; a selected print range can override it. */
static double sum(const double *a, int n)
{
    double w = 0;
    int i;
    for (i = 0; i < n; i++)
        w += a[i];
    return w;
}

static int band_end(int start, int last, int first, int repeat, const double *sizes, const unsigned char *br,
    double cap)
{
    int i;
    double w = start == first ? 0 : sum(sizes, repeat);
    for (i = start; i <= last; i++) {
        if (i > start && br[i - first] && w > 0)
            break;
        if (w + sizes[i - first] > cap + 0.001)
            break;
        w += sizes[i - first];
    }
    return i;
}

static void furniture_text(XmlTree *t, XmlNode *n, const char *sheet, int page, int total, Buf *out, int *warn)
{
    size_t i;
    const char *v;
    int k;
    if (n->kind == XN_TEXT) {
        str(out, n->value);
        return;
    }
    if (n->kind != XN_ELEMENT)
        return;
    if (!strcmp(n->name, X("sheet-name"))) {
        str(out, sheet);
        return;
    }
    if (!strcmp(n->name, X("page-number"))) {
        fmt(out, "%d", page);
        return;
    }
    if (!strcmp(n->name, X("page-count"))) {
        fmt(out, "%d", total);
        return;
    }
    if (!strcmp(n->name, X("s"))) {
        v = attr(n, X("c"));
        k = v ? atoi(v) : 1;
        while (k-- > 0 && k < 4096)
            str(out, " ");
        return;
    }
    if (!strcmp(n->name, X("tab"))) {
        str(out, " ");
        return;
    }
    if (!strcmp(n->name, X("line-break"))) {
        str(out, "\n");
        return;
    }
    if (!strcmp(n->name, X("date")) || !strcmp(n->name, X("time")) || !strcmp(n->name, X("title")))
        *warn |= 4;
    for (i = n->first; i != NO_NODE; i = t->n[i].next)
        furniture_text(t, &t->n[i], sheet, page, total, out, warn);
    if (!strcmp(n->name, X("p")))
        str(out, "\n");
}

static int furniture_enabled(XmlNode *n)
{
    const char *v = attr(n, S("display"));
    return n && (!v || (strcmp(v, "false") && strcmp(v, "0")));
}

static void furniture(FILE *f, XmlTree *t, XmlNode *n, const char *sheet, int page, int total, double x, double y, double w,
    int *warn)
{
    static const char *tags[] = {S("region-left"), S("region-center"), S("region-right")};
    int i, regions = 0;
    XmlNode *q;
    Buf out = {0};
    if (!furniture_enabled(n))
        return;
    fputs("0 setgray F4 9 scalefont setfont\n", f);
    for (i = 0; i < 3; i++)
        if ((q = child(t, n, tags[i])) != NULL) {
            regions = 1;
            furniture_text(t, q, sheet, page, total, &out, warn);
            if (out.n)
                lines(f, out.s, 4, 9, w / 3, x + i*w / 3, y, i == 0 ? 1 : i == 1 ? 3 : 2, 0, 1, 0, warn);
            free(out.s);
            memset(&out, 0, sizeof out);
        }
    if (!regions) {
        furniture_text(t, n, sheet, page, total, &out, warn);
        if (out.n)
            lines(f, out.s, 4, 9, w, x, y, 3, 0, 1, 0, warn);
        free(out.s);
    }
}

static void column_labels(FILE *f, int start, int end, const double *widths, int c0, double *x, int *warn)
{
    int j;
    char addr[32];
    double w;
    for (j = start; j < end; j++) {
        w = widths[j - c0];
        if (w <= 0)
            continue;
        cell_name(0, j, addr);
        addr[strlen(addr) - 1] = 0;
        lines(f, addr, 4, 9, w, *x, -11, 3, 0, 1, 0, warn);
        *x += w;
    }
}

static void print_cell_run(FILE *f, Book *b, int sh, int r, int start, int end, int c0, const double *widths, double *xp,
    double y, double h, int grid, int pass, int rend, int r0, const double *heights, int *warn)
{
    int j, k, mr, mc;
    double w, mh;
    for (j = start; j < end; j = k) {
        w = widths[j - c0];
        k = j + 1;
        mh = h;
        if (cell_covered(b, book_cell(b, sh, r, j, NULL))) {
            *xp += w;
            continue;
        }
        if (cell_span(b, sh, r, j, &mr, &mc)) {
            while (k < end && k - j < mc && cell_covered(b, book_cell(b, sh, r, k, NULL))) {
                w += widths[k - c0];
                k++;
            }
            if (k - j < mc || mr > rend - r)
                *warn |= 4;
            if (mr > rend - r)
                mr = rend - r;
            mh = sum(heights + r - r0, mr);
        }
        if (w > 0) {
            cell_print(f, b, sh, r, j, *xp, y, w, mh, grid, pass, end, widths, c0, warn);
            *xp += w;
        }
    }
}

static void print_row(FILE *f, Book *b, int sh, int i, int cc, int ce, int c0, int repeat, const double *widths, double y,
    double h, int heads, int grid, int rend, int r0, const double *heights, int *warn)
{
    int pass;
    double x;
    char addr[32];
    if (h <= 0)
        return;
    if (heads) {
        fputs("0 setgray F4 9 scalefont setfont\n", f);
        sprintf(addr, "%d", i + 1);
        lines(f, addr, 4, 9, 28, 0, y - 11, 2, 0, 1, 0, warn);
    }
    for (pass = 0; pass < 2; pass++) {
        x = heads ? 32 : 0;
        if (cc > c0)
            print_cell_run(f, b, sh, i, c0, c0 + repeat, c0, widths, &x, y, h, grid, pass, rend, r0, heights,
                warn);
        print_cell_run(f, b, sh, i, cc, ce, c0, widths, &x, y, h, grid, pass, rend, r0, heights, warn);
    }
}

/* Current editable page properties. Non-single areas are not silently
 * projected as auto: the caller must explicitly choose a new area. */
int sheet_page_info(Book *b, int sh, PageSetup *p)
{
    XmlNode *master = named(&b->styles, S("master-page"), sheet_master(b, sh));
    XmlNode *layout = named(&b->styles, S("page-layout"), attr(master, S("page-layout-name")));
    XmlNode *prop = child(&b->styles, layout, S("page-layout-properties"));
    const char *v;
    double scale;
    int r0, c0, r1, c1;
    char a[32], z[32];
    memset(p, 0, sizeof *p);
    p->pw = length(prop, F("page-width"), 612);
    p->ph = length(prop, F("page-height"), 792);
    p->l = length(prop, F("margin-left"), length(prop, F("margin"), 36));
    p->r = length(prop, F("margin-right"), length(prop, F("margin"), 36));
    p->t = length(prop, F("margin-top"), length(prop, F("margin"), 36));
    p->b = length(prop, F("margin-bottom"), length(prop, F("margin"), 36));
    v = attr(prop, S("print-orientation"));
    p->landscape = v ? !strcmp(v, "landscape") : p->pw > p->ph;
    v = attr(prop, S("scale-to"));
    scale = v ? strtod(v, NULL) : 100;
    p->scale = scale >= 1 && scale <= 400 ? (int)(scale + 0.5) : 100;
    v = attr(prop, S("print"));
    p->grid = v && strstr(v, "grid");
    p->headings = v && strstr(v, "headers");
    v = attr(&b->tree.n[b->s[sh].node], T("print-ranges"));
    strcpy(p->area, "auto");
    if (v && *v) {
        if (!sheet_native_range(v, b->s[sh].name, &r0, &c0, &r1, &c1)) {
            strcpy(p->area, "(complex range: replace or cancel)");
            return 0;
        }
        cell_name(r0, c0, a);
        cell_name(r1, c1, z);
        sprintf(p->area, "%s:%s", a, z);
    }
    return 1;
}

static int dimensions_list(const char *s, double *a, int count)
{
    int i;
    const char *q;
    char *part;
    double v;
    for (i = 0; i < count; i++) {
        q = strchr(s, ',');
        if ((i < count - 1 && !q) || (i == count - 1 && q))
            return 0;
        part = q ? xn(s, q - s) : xs(s);
        v = print_length(part, -1);
        free(part);
        if (!(v >= 0 && v <= 14400))
            return 0;
        a[i] = v;
        if (q)
            s = q + 1;
    }
    return 1;
}

int sheet_page_parse(PageSetup *p, const char *area, const char *paper, const char *orient, const char *margins,
    const char *scale, const char *flags)
{
    int r0, c0, r1, c1;
    double dims[4], w;
    char *end;
    long n;
    memset(p, 0, sizeof *p);
    if (strlen(area) >= sizeof p->area || (strcmp(area, "auto") && !range(area, &r0, &c0, &r1, &c1))) {
        err("Invalid print area");
        return 0;
    }
    strcpy(p->area, area);
    if (!strcmp(paper, "letter")) {
        dims[0] = 612;
        dims[1] = 792;
    } else if (!strcmp(paper, "a4")) {
        dims[0] = 595.276;
        dims[1] = 841.89;
    } else if (!strcmp(paper, "legal")) {
        dims[0] = 612;
        dims[1] = 1008;
    } else if (!dimensions_list(paper, dims, 2)) {
        err("Paper: letter, a4, legal or width,height with units");
        return 0;
    }
    p->pw = dims[0];
    p->ph = dims[1];
    if (!strcmp(orient, "landscape"))
        p->landscape = 1;
    else if (strcmp(orient, "portrait")) {
        err("Use portrait or landscape");
        return 0;
    }
    if ((p->landscape && p->pw < p->ph) || (!p->landscape && p->pw > p->ph)) {
        w = p->pw;
        p->pw = p->ph;
        p->ph = w;
    }
    if (!strchr(margins, ',')) {
        dims[0] = print_length(margins, -1);
        dims[1] = dims[2] = dims[3] = dims[0];
    } else if (!dimensions_list(margins, dims, 4)) {
        err("Margins: one length or left,right,top,bottom");
        return 0;
    }
    p->l = dims[0];
    p->r = dims[1];
    p->t = dims[2];
    p->b = dims[3];
    if (!(p->l >= 0 && p->r >= 0 && p->t >= 0 && p->b >= 0 && p->pw - p->l - p->r >= 36 &&
            p->ph - p->t - p->b >= 72)) {
        err("Margins leave too little printable area");
        return 0;
    }
    n = strtol(scale, &end, 10);
    if (end == scale || (*end && strcmp(end, "%")) || n < 1 || n > 400) {
        err("Scale must be 1 to 400 percent");
        return 0;
    }
    p->scale = (int) n;
    if (!strcmp(flags, "plain"))
        return 1;
    if (!strcmp(flags, "grid"))
        p->grid = 1;
    else if (!strcmp(flags, "headings"))
        p->headings = 1;
    else if (!strcmp(flags, "grid,headings") || !strcmp(flags, "headings,grid"))
        p->grid = p->headings = 1;
    else {
        err("Print flags: plain, grid, headings or grid,headings");
        return 0;
    }
    return 1;
}

/* options: native, portrait, landscape, fit, grid, headings, plain.
 * Flags are comma separated; fit scales to one page horizontally. */
int sheet_print(Book *b, int sh, const char *path, const char *area, const char *options)
{
    XmlNode *master, *layout, *prop, *table, *header, *footer;
    const char *v;
    double pw, ph, l, r, t, bot, scale = 1, usablew, usableh, tw = 0, x, y, w, h, size, headspace, footspace;
    double *widths = NULL, *heights = NULL;
    int mr, mc;
    int r0 = 0, c0 = 0, r1, c1, i, j, rr, cc, re, ce, pages = 0, total, grid = 0, heads = 0, fit = 0, orient = 0, fd,
        warn = 0, ok = 0, started = 0, num, n, font, hr = 0, hc = 0, repeat_r = -1, repeat_c = -1, ish, before, after,
        prev;
    unsigned char *rb = NULL, *cb = NULL;
    FILE *f = NULL;
    CellStyle st;
    Buf textbuf = {0};
    char *opts, *p, *q, addr[64];
    table = &b->tree.n[b->s[sh].node];
    master = named(&b->styles, S("master-page"), sheet_master(b, sh));
    layout = named(&b->styles, S("page-layout"), attr(master, S("page-layout-name")));
    prop = child(&b->styles, layout, S("page-layout-properties"));
    header = child(&b->styles, master, S("header"));
    footer = child(&b->styles, master, S("footer"));
    headspace = master ? (furniture_enabled(header) ? 20 : 0) : 20;
    footspace = master ? (furniture_enabled(footer) ? 16 : 0) : 16;
    if (attr(prop, S("scale-to-pages")) || attr(prop, S("scale-to-X")) || attr(prop, S("scale-to-Y")))
        warn |= 4;
    pw = length(prop, F("page-width"), 612);
    ph = length(prop, F("page-height"), 792);
    l = length(prop, F("margin-left"), length(prop, F("margin"), 36));
    r = length(prop, F("margin-right"), length(prop, F("margin"), 36));
    t = length(prop, F("margin-top"), length(prop, F("margin"), 36));
    bot = length(prop, F("margin-bottom"), length(prop, F("margin"), 36));
    v = attr(prop, S("scale-to"));
    if (v) {
        double s = strtod(v, NULL) / 100;
        if (s >= 0.01 && s <= 4)
            scale = s;
    }
    v = attr(prop, S("print"));
    if (v) {
        grid = strstr(v, "grid") != NULL;
        heads = strstr(v, "headers") != NULL;
    }
    opts = xs(options ? options : "native");
    p = opts;
    while (p) {
        q = strchr(p, ',');
        if (q)
            *q++ = 0;
        if (!strcmp(p, "portrait"))
            orient = 1;
        else if (!strcmp(p, "landscape"))
            orient = 2;
        else if (!strcmp(p, "fit"))
            fit = 1;
        else if (!strcmp(p, "grid"))
            grid = 1;
        else if (!strcmp(p, "headings"))
            heads = 1;
        else if (!strcmp(p, "plain"))
            grid = heads = 0;
        else if (!strncmp(p, "scale=", 6)) {
            char *end;
            double n = strtod(p + 6, &end);
            if (*end || !(n >= 1 && n <= 400)) {
                err("Invalid print scale");
                free(opts);
                return 0;
            }
            scale = n / 100;
        } else if (!strncmp(p, "repeat-rows=", 12) || !strncmp(p, "repeat-cols=", 12)) {
            char *end;
            long n = strtol(p + 12, &end, 10);
            if (*end || end == p + 12 || n < 0 || n > ROWMAX) {
                err("Invalid print title count");
                free(opts);
                return 0;
            }
            if (p[7] == 'r')
                repeat_r = (int) n;
            else
                repeat_c = (int) n;
        } else if (strcmp(p, "native")) {
            err("Unknown print option: %s", p);
            free(opts);
            return 0;
        }
        p = q;
    }
    free(opts);
    v = attr(prop, S("print-orientation"));
    if (!orient && v && !strcmp(v, "landscape"))
        orient = 2;
    if ((orient == 2 && pw < ph) || (orient == 1 && pw > ph)) {
        w = pw;
        pw = ph;
        ph = w;
    }
    used(b, sh, &r1, &c1);
    if (area && strcmp(area, "auto")) {
        if (!range(area, &r0, &c0, &r1, &c1)) {
            err("Invalid print range");
            return 0;
        }
    } else if ((v = attr(table, T("print-ranges"))) && *v && !sheet_native_range(v, b->s[sh].name, &r0, &c0, &r1,
            &c1)) {
        err("Unsupported native print ranges; specify a single range explicitly");
        return 0;
    }
    if (clipped_merges(b, sh, r0, c0, r1, c1))
        warn |= 4;
    if ((long)(r1 - r0 + 1) > PRINT_LIMIT / (c1 - c0 + 1)) {
        err("Print range exceeds 250000 cells; select a smaller range");
        return 0;
    }
    usablew = pw - l - r;
    usableh = ph - t - bot - headspace - footspace;
    if (usablew < 36 || usableh < 36 || pw > 14400 || ph > 14400) {
        err("Invalid print page dimensions or margins");
        return 0;
    }
    widths = xmalloc((c1 - c0 + 1)*sizeof *widths);
    heights = xmalloc((r1 - r0 + 1)*sizeof *heights);
    rb = xmalloc(r1 - r0 + 1);
    cb = xmalloc(c1 - c0 + 1);
    prev = 0;
    for (j = c0; j <= c1; j++) {
        int visible = print_axis_info(b, sh, 1, j, &ish, &before, &after);
        cb[j - c0] = before || prev;
        prev = after;
        if (ish && hc == j - c0)
            hc++;
        widths[j - c0] = visible ? column_points(b, sh, j) : 0;
        tw += widths[j - c0];
    }
    if (repeat_c >= 0)
        hc = repeat_c;
    if (hc > c1 - c0 + 1 || repeat_r > r1 - r0 + 1) {
        err("Print titles exceed print range");
        goto done;
    }
    if (fit && tw > 0) {
        double s = usablew / (tw + (heads ? 32 : 0));
        if (s < scale)
            scale = s;
    }
    if (scale < 0.01) {
        err("Print scaling too small; select a smaller range");
        goto done;
    }
    usablew = usablew / scale - (heads ? 32 : 0);
    usableh = usableh / scale - (heads ? 18 : 0);
    if (usablew <= 0 || usableh <= 0) {
        err("No printable area after scaling and headings");
        goto done;
    }
    prev = 0;
    for (i = r0; i <= r1; i++) {
        int visible = print_axis_info(b, sh, 0, i, &ish, &before, &after);
        rb[i - r0] = before || prev;
        prev = after;
        if (ish && hr == i - r0)
            hr++;
        h = visible ? row_points(b, sh, i) : 0;
        if (visible && !row_fixed(b, sh, i))
            for (j = c0; j <= c1; j++) {
                if (widths[j - c0] <= 0 || cell_covered(b, book_cell(b, sh, i, j, NULL)))
                    continue;
                cell_span(b, sh, i, j, &mr, &mc);
                if (mr > 1)
                    continue;
                cell_style(b, sh, i, j, &st);
                text(b, sh, i, j, &textbuf, &num);
                if (textbuf.n) {
                    size = cell_print_size(b, sh, i, j);
                    font = font_for(b, sh, i, j, &st);
                    w = sum(widths + j - c0, mc <= c1 - j + 1 ? mc : c1 - j + 1) - 4;
                    n = lines(NULL, textbuf.s, font, size, w > 1 ? w : 1, 0, 0, 0, st.wrap, 0, 0, &warn);
                    if (n*size*1.2 + 3 > h)
                        h = n*size*1.2 + 3;
                }
                free(textbuf.s);
                memset(&textbuf, 0, sizeof textbuf);
            }
        heights[i - r0] = h;
        if (h > usableh + 0.001) {
            err("A row is taller than a printable page; reduce scaling or row height");
            goto done;
        }
    }
    for (j = c0; j <= c1; j++)
        if (widths[j - c0] > usablew + 0.001) {
            err("A column is wider than a printable page; use fit scaling");
            goto done;
        }
    if (repeat_r >= 0)
        hr = repeat_r;
    /* Count pages before opening the output; guard title-only bands. */
    for (rr = r0; rr <= r1; rr = re) {
        re = band_end(rr, r1, r0, hr, heights, rb, usableh);
        if (re <= rr || (rr == r0 && re < r0 + hr)) {
            err("Repeated print rows leave no room for data; reduce scale or titles");
            goto done;
        }
        for (cc = c0; cc <= c1; cc = ce) {
            ce = band_end(cc, c1, c0, hc, widths, cb, usablew);
            if (ce <= cc || (cc == c0 && ce < c0 + hc)) {
                err("Repeated print columns leave no room for data; reduce scale or titles");
                goto done;
            }
            if (++pages > PAGE_LIMIT) {
                err("Print exceeds 1000 pages");
                goto done;
            }
        }
    }
    fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        err("Cannot create PostScript file (must not already exist): %s", path);
        goto done;
    }
    started = 1;
    f = fdopen(fd, "w");
    if (!f) {
        close(fd);
        err("Cannot open PostScript output");
        goto done;
    }
    fprintf(f, "%%!PS-Adobe-3.0\n%%%%Creator: Oddsheet 0.9pl9\n%%%%Pages: %d\n%%%%BoundingBox: 0 0 %d %d\n%%%%LanguageLevel: 2\n%%%%EndComments\n%%%%BeginProlog\n", pages, (int) ceil(pw), (int) ceil(ph));
    fputs("/OddEncoding 256 array def 0 1 255 {OddEncoding exch /.notdef put} for\n", f);
    for (i = 0; i < 224; i++)
        fprintf(f, "OddEncoding %d /%s put\n", i + 32, ps_encoding[i]);
    for (i = 0; i < 16; i++)
        fprintf(f, "/F%d dup /%s findfont dup length dict begin {1 index /FID ne {def} {pop pop} ifelse} forall /Encoding OddEncoding def currentdict end definefont def\n", i, ps_font_names[i]);
    fputs("%%EndProlog\n", f);
    total = pages;
    pages = 0;
    for (rr = r0; rr <= r1; rr = re) {
        re = band_end(rr, r1, r0, hr, heights, rb, usableh);
        for (cc = c0; cc <= c1; cc = ce) {
            ce = band_end(cc, c1, c0, hc, widths, cb, usablew);
            pages++;
            fprintf(f, "%%%%Page: %d %d\n<< /PageSize [%.3f %.3f] >> setpagedevice\n0 setgray F4 10 scalefont setfont\n",
                pages, pages, pw, ph);
            if (master) {
                furniture(f, &b->styles, header, b->s[sh].name, pages, total, l, ph - t - 10, pw - l - r,
                    &warn);
                furniture(f, &b->styles, footer, b->s[sh].name, pages, total, l, bot + 4, pw - l - r, &warn);
            } else {
                lines(f, b->s[sh].name, 4, 10, pw - l - r, l, ph - t - 10, 1, 0, 1, 0, &warn);
                sprintf(addr, "Page %d", pages);
                lines(f, addr, 4, 9, pw - l - r, l, bot + 4, 2, 0, 1, 0, &warn);
            }
            fprintf(f, "gsave %.3f %.3f translate %.6f %.6f scale\n", l, ph - t - headspace, scale, scale);
            if (heads) {
                fputs("0 setgray F4 9 scalefont setfont\n", f);
                x = 32;
                if (cc > c0)
                    column_labels(f, c0, c0 + hc, widths, c0, &x, &warn);
                column_labels(f, cc, ce, widths, c0, &x, &warn);
            }
            y = heads ? -18 : 0;
            if (rr > r0)
                for (i = r0; i < r0 + hr; i++) {
                    h = heights[i - r0];
                    print_row(f, b, sh, i, cc, ce, c0, hc, widths, y, h, heads, grid, r0 + hr, r0, heights,
                        &warn);
                    y -= h;
                }
            for (i = rr; i < re; i++) {
                h = heights[i - r0];
                print_row(f, b, sh, i, cc, ce, c0, hc, widths, y, h, heads, grid, re, r0, heights, &warn);
                y -= h;
            }
            fputs("grestore showpage\n", f);
        }
    }
    fputs("%%EOF\n", f);
    {
        int failed = ferror(f);
        if (fclose(f))
            failed = 1;
        f = NULL;
        if (failed) {
            err("PostScript write failed");
            goto done;
        }
    }
    err("Wrote %d PostScript page%s%s%s%s", pages, pages == 1 ? "" : "s", warn&1 ? "; missing glyphs" : "",
        warn&2 ? "; clipped text or ###" : "", warn&4 ? "; unsupported print settings/fields" : "");
    ok = 1;
done:
    if (f)
        fclose(f);
    if (started && !ok)
        unlink(path);
    free(widths);
    free(heights);
    free(rb);
    free(cb);
    free(textbuf.s);
    return ok;
}

/* Make a private PostScript snapshot at an unpredictable pathname.
 * sheet_print is create-only. The caller owns the completed file. */
char *sheet_print_temp(Book *b, int sh, const char *area, const char *options)
{
    char path[] = "/tmp/oddsheet-print-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) {
        err("Cannot create print snapshot");
        return NULL;
    }
    close(fd);
    if (unlink(path) < 0) {
        err("Cannot prepare print snapshot");
        return NULL;
    }
    if (!sheet_print(b, sh, path, area, options))
        return NULL;
    return xs(path);
}

int sheet_pdf(Book *b, int sh, const char *path, const char *area, const char *options)
{
    Buf tmp = {0};
    char *ps;
    int fd = -1, ok = 0;
    ps = sheet_print_temp(b, sh, area, options);
    if (!ps)
        return 0;
    fmt(&tmp, "%s.oddsheet-XXXXXX", path);
    fd = mkstemp(tmp.s);
    if (fd < 0) {
        err("Cannot create PDF destination: %s", strerror(errno));
        goto done;
    }
    if (!print_run("ps2pdf %s -", ps, fd))
        goto done;
    {
        char magic[5];
        if (lseek(fd, 0, SEEK_SET) < 0 || read(fd, magic, 5) != 5 || memcmp(magic, "%PDF-", 5)) {
            err("PDF conversion did not produce a PDF");
            goto done;
        }
    }
    if (fsync(fd) < 0) {
        err("Cannot flush PDF");
        goto done;
    }
    if (close(fd) < 0) {
        fd = -1;
        err("Cannot close PDF");
        goto done;
    }
    fd = -1;
    if (link(tmp.s, path) < 0) {
        err("Cannot install PDF destination: %s", strerror(errno));
        goto done;
    }
    ok = 1;
    err("PDF exported");
done:
    if (fd >= 0)
        close(fd);
    if (tmp.s)
        unlink(tmp.s);
    unlink(ps);
    free(ps);
    free(tmp.s);
    return ok;
}
