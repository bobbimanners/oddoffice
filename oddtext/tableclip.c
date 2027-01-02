/* Portable rectangular tables exchanged with Oddsheet. Neither application
 * needs the other application's model or a new clipboard protocol. */
#include "tableclip.h"
#include <ctype.h>
#include <errno.h>
#define T(tag) NS_TXT "|" tag
#define O(tag) NS_OFF "|" tag
#define S(tag) NS_STY "|" tag
#define F(tag) NS_FO "|" tag
#define A(tag) NS_TABLE "|" tag
#define LIMIT 256
#define STYLE_NS " xmlns:s=\"" NS_STY "\" xmlns:f=\"" NS_FO "\""

typedef struct {
    char *text, *style;
} GridCell;

static void field(Buf *out, const char *s)
{
    fmt(out, "%lu\n", (unsigned long)strlen(s));
    str(out, s);
}

static char *read_field(const char **p, size_t *left)
{
    const char *start = *p;
    char *end, *s;
    unsigned long n;
    if (!*left || !isdigit((unsigned char)**p)) return NULL;
    errno = 0;
    n = strtoul(*p, &end, 10);
    if (errno || (size_t)(end - start) >= *left || *end != '\n') return NULL;
    *left -= end - start + 1;
    *p = end + 1;
    if (n > *left || memchr(*p, 0, n)) return NULL;
    s = xn(*p, n);
    *p += n;
    *left -= n;
    return s;
}

static void tsv(Buf *out, const char *s)
{
    int quote = strpbrk(s, "\t\r\n\"") != NULL;
    if (quote) str(out, "\"");
    for (; *s; s++) {
        if (quote && *s == '"') str(out, "\"");
        add(out, s, 1);
    }
    if (quote) str(out, "\"");
}

static int text_valid(const Buf *text)
{
    size_t at = 0, start;
    uint32_t cp;
    while (at < text->n) {
        start = at;
        cp = utfget(text->s, text->n, &at);
        if ((cp == 0xfffd && (at - start != 3 || memcmp(text->s + start, "\xef\xbf\xbd", 3))) ||
            (cp < 32 && cp != '\t' && cp != '\r' && cp != '\n') ||
            (cp >= 127 && cp <= 159) || cp == 0xfffe || cp == 0xffff)
            return 0;
    }
    return 1;
}

/* Parse exactly the geometry in the rich packet. In particular, a final
 * empty cell or an empty one-cell rectangle is not discarded. */
static int read_tsv(const Buf *text, GridCell *cells, int rows, int cols)
{
    size_t at = 0;
    int i, quote, closed, n = rows * cols;
    if (!text_valid(text)) return 0;
    for (i = 0; i < n; i++) {
        Buf value = {0};
        char delimiter = (i + 1) % cols ? '\t' : '\n';
        quote = at < text->n && text->s[at] == '"';
        closed = !quote;
        if (quote) at++;
        while (at < text->n) {
            char ch = text->s[at];
            if (quote && ch == '"') {
                at++;
                if (at < text->n && text->s[at] == '"') { str(&value, "\""); at++; continue; }
                closed = 1;
                break;
            }
            if (!quote && strchr("\t\r\n", ch)) break;
            add(&value, &ch, 1);
            at++;
        }
        cells[i].text = value.s ? value.s : xs("");
        if (!closed) return 0;
        if (i == n - 1) return at == text->n;
        if (at == text->n) return 0;
        if (delimiter == '\n' && text->s[at] == '\r') {
            at++;
            if (at < text->n && text->s[at] == '\n') at++;
        } else if (text->s[at++] != delimiter) return 0;
    }
    return 0;
}

static void grid_free(GridCell *cells, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        free(cells[i].text);
        free(cells[i].style);
    }
}

/* Decode the existing sheet packet only for geometry and styles. Displayed
 * text is authoritative here, including formatted dates and formula results. */
static int read_grid(const OfficeClip *clip, GridCell *cells, int *rows, int *cols)
{
    const char *p;
    char *value;
    size_t left;
    int nr, nc, sr, sc, mode = 0, used = 0, i;
    if (!strncmp(clip->rich.s, "ODDSHEET2 ", 10)) {
        if (sscanf(clip->rich.s, "ODDSHEET2 %d %d %d %d %d%n", &nr, &nc, &sr, &sc, &mode, &used) != 5 ||
            mode < 1 || mode > 2 || sr < 0 || sc < 0) return 0;
    } else if (sscanf(clip->rich.s, "ODDSHEET1 %d %d%n", &nr, &nc, &used) != 2) return 0;
    if (nr < 1 || nc < 1 || nr > LIMIT || nc > LIMIT || nr * nc > LIMIT ||
        used <= 0 || (size_t)used >= clip->rich.n || clip->rich.s[used] != '\n') return 0;
    *rows = nr;
    *cols = nc;
    p = clip->rich.s + used + 1;
    left = clip->rich.n - used - 1;
    for (i = 0; i < nr * nc; i++) {
        value = read_field(&p, &left);
        if (!value) return 0;
        free(value);
        if (mode == 2 && !(cells[i].style = read_field(&p, &left))) return 0;
    }
    return !left && read_tsv(&clip->text, cells, nr, nc);
}

/* These are literal, transferable properties. No named references, links,
 * number formats or arbitrary source markup are copied into a document. */
typedef struct {
    const char *key, *qname;
    int group, prop;
} GridProp;
static const GridProp properties[] = {
    {F("background-color"), "f:background-color", 0, P_BG},
    {F("border"), "f:border", 0, -1},
    {F("border-top"), "f:border-top", 0, -1},
    {F("border-bottom"), "f:border-bottom", 0, -1},
    {F("border-left"), "f:border-left", 0, -1},
    {F("border-right"), "f:border-right", 0, -1},
    {S("vertical-align"), "s:vertical-align", 0, -1},
    {F("text-align"), "f:text-align", 1, P_ALIGN},
    {F("font-family"), "f:font-family", 2, P_FONT},
    {F("font-size"), "f:font-size", 2, P_SIZE},
    {F("font-weight"), "f:font-weight", 2, P_WEIGHT},
    {F("font-style"), "f:font-style", 2, P_ITALIC},
    {F("color"), "f:color", 2, P_COLOUR},
    {S("text-underline-style"), "s:text-underline-style", 2, P_UNDER},
    {S("text-underline-type"), "s:text-underline-type", 2, -1},
    {S("text-line-through-style"), "s:text-line-through-style", 2, P_STRIKE}
};
#define NPROPS ((int)(sizeof properties / sizeof *properties))
static const char *groups[] = {S("table-cell-properties"), S("paragraph-properties"), S("text-properties")};
static const char *tags[] = {"s:table-cell-properties", "s:paragraph-properties", "s:text-properties"};

static void attribute(Buf *out, const char *key, const char *value)
{
    str(out, " "); str(out, key); str(out, "=\""); escxml(out, value); str(out, "\"");
}

static int property_valid(int i, const char *value)
{
    size_t j;
    if (!value || !*value || strlen(value) > 128) return 0;
    if (properties[i].prop >= 0) return style_value_valid(properties[i].prop, value);
    for (j = 0; value[j]; j++)
        if ((unsigned char)value[j] < 32 || value[j] == 127) return 0;
    return 1;
}

static void property_group(Buf *out, int group, const char **values)
{
    int i, any = 0;
    for (i = 0; i < NPROPS; i++) if (properties[i].group == group && property_valid(i, values[i])) {
        if (!any) { str(out, "<"); str(out, tags[group]); any = 1; }
        attribute(out, properties[i].qname, values[i]);
    }
    if (any) str(out, "/>");
}

static const char *cell_property(Doc *doc, const XmlNode *cell, const char *key)
{
    const char *name = xml_attr(cell, A("style-name"));
    Style *s = name ? style_find(doc, name, "table-cell") : NULL;
    int depth;
    size_t i;
    for (depth = 0; depth < 32; depth++) {
        if (!s) s = style_find(doc, "", "table-cell");
        if (!s) break;
        for (i = 0; i < s->nprop; i++)
            if (!strcmp(s->prop[i].key, key)) return s->prop[i].value;
        if (!*s->name) break;
        s = *s->parent ? style_find(doc, s->parent, "table-cell") : NULL;
    }
    return NULL;
}

static void export_style(Doc *doc, const XmlNode *cell, const Block *block, Buf *out)
{
    const char *values[NPROPS];
    Resolved resolved[NPROPS];
    int i;
    unsigned path = block->n ? block->g[0].path : block->empty_path;
    memset(values, 0, sizeof values);
    for (i = 0; i < NPROPS; i++) {
        if (properties[i].group == 0)
            values[i] = cell_property(doc, cell, properties[i].key);
        else if (properties[i].prop >= 0) {
            resolved[i] = style_resolve(doc, block, path, properties[i].prop);
            values[i] = resolved[i].value;
            if (properties[i].prop == P_FONT && *resolved[i].display)
                values[i] = resolved[i].display;
        }
    }
    str(out, "<clip" STYLE_NS "><s:style s:name=\"cell\" s:family=\"table-cell\">");
    for (i = 0; i < 3; i++) property_group(out, i, values);
    str(out, "</s:style></clip>");
}

/* Whole document tables copy as literal text cells, retaining supported
 * cell-wide formatting. Multi-paragraph cell content uses line breaks. */
int tableclip_copy(Doc *doc, XmlTree *tree, size_t table, int *rows, int *cols)
{
    int r, c, ok = 0;
    size_t cell, p, j;
    Buf rich = {0}, text = {0}, value = {0}, input = {0}, style = {0};
    const Block *b, *first;
    char id[64];
    if (!struct_table_shape(tree, table, rows, cols) || *rows > LIMIT || *cols > LIMIT ||
        *rows * *cols > LIMIT) {
        err("Copy requires a rectangular, unmerged table of up to 256 cells");
        return 0;
    }
    fmt(&rich, "ODDSHEET2 %d %d 0 0 2\n", *rows, *cols);
    for (r = 1; r <= *rows; r++) for (c = 1; c <= *cols; c++) {
        cell = struct_table_cell(tree, table, r, c);
        first = NULL;
        for (p = tree->n[cell].first; p != NO_NODE; p = tree->n[p].next) {
            if (tree->n[p].block == NO_NODE || tree->n[p].block >= doc->n) goto unsupported;
            b = &doc->b[tree->n[p].block];
            if (b->invisible || b->hidden || b->ro) goto unsupported;
            if (first) str(&value, "\n"); else first = b;
            for (j = 0; j < b->n; j++) {
                if (path_atom(doc, b->g[j].path)) goto unsupported;
                utfput(&value, b->g[j].ch);
            }
        }
        if (!first) goto unsupported;
        if (r != 1 || c != 1) str(&text, c == 1 ? "\n" : "\t");
        tsv(&text, value.s ? value.s : "");
        /* A leading apostrophe is Oddsheet's literal-string convention;
         * it also prevents accidental formulas and loss of leading zeros. */
        if (value.n) { str(&input, "'"); str(&input, value.s); }
        field(&rich, input.s ? input.s : "");
        export_style(doc, &tree->n[cell], first, &style);
        field(&rich, style.s);
        free(value.s); memset(&value, 0, sizeof value);
        free(input.s); memset(&input, 0, sizeof input);
        free(style.s); memset(&style, 0, sizeof style);
        if (rich.n > OFFCLIP_LIMIT || text.n > OFFCLIP_LIMIT) {
            err("Table too large for shared clipboard");
            goto done;
        }
    }
    ok = officeclip_put(OFFCLIP_ODS, &text, &rich, id);
    goto done;
unsupported:
    err("Table contains protected or unsupported cell content");
done:
    free(value.s); free(input.s); free(style.s); free(text.s); free(rich.s);
    return ok;
}

/* Import only the selected literal properties from a sheet style fragment.
 * The original XML is never inserted into the destination document. */
static int import_style(const char *xml, const char *name, Buf *styles)
{
    XmlTree tree = {0};
    size_t root, cell, g, j;
    const char *values[NPROPS];
    int i, group, ok = 0;
    memset(values, 0, sizeof values);
    if (strlen(xml) > 128u * 1024u || !tree_parse(&tree, 0, "cell style", xml, strlen(xml)) || tree.limited) goto done;
    root = tree.n[0].first;
    if (!tree_is(&tree, root, "clip")) goto done;
    cell = tree.n[root].first;
    while (cell != NO_NODE && !tree_is(&tree, cell, S("style"))) cell = tree.n[cell].next;
    if (cell == NO_NODE) goto done;
    for (g = tree.n[cell].first; g != NO_NODE; g = tree.n[g].next) {
        for (group = 0; group < 3; group++) if (tree_is(&tree, g, groups[group])) break;
        if (group == 3) continue;
        for (j = 0; j < tree.n[g].na; j++)
            for (i = 0; i < NPROPS; i++)
                if (properties[i].group == group && !strcmp(properties[i].key, tree.n[g].a[j].name))
                    values[i] = tree.n[g].a[j].value;
    }
    fmt(styles, "<s:style" STYLE_NS " s:name=\"%s_C\" s:family=\"table-cell\">", name);
    property_group(styles, 0, values);
    str(styles, "</s:style>");
    fmt(styles, "<s:style" STYLE_NS " s:name=\"%s_P\" s:family=\"paragraph\">", name);
    property_group(styles, 1, values);
    property_group(styles, 2, values);
    str(styles, "</s:style>");
    ok = 1;
done:
    tree_free(&tree);
    return ok;
}

/* ODF whitespace markup is needed for literal spaces, tabs and line breaks. */
static void cell_text(Buf *out, const char *s)
{
    for (; *s; s++) {
        if (*s == ' ') str(out, "<text:s/>");
        else if (*s == '\t') str(out, "<text:tab/>");
        else if (*s == '\r' || *s == '\n') {
            if (*s == '\r' && s[1] == '\n') s++;
            str(out, "<text:line-break/>");
        } else if (*s == '<') str(out, "&lt;");
        else if (*s == '>') str(out, "&gt;");
        else if (*s == '&') str(out, "&amp;");
        else add(out, s, 1);
    }
}

/* Assemble one content.xml revision containing table and automatic styles.
 * The caller commits it using the normal structural undo transaction. */
int tableclip_insert(Doc *doc, XmlTree *tree, size_t block, const OfficeClip *clip, Buf *out)
{
    GridCell cells[LIMIT];
    int names[LIMIT], nr = 0, nc = 0, i, j, c, ok = 0;
    size_t node, at, auto_node = NO_NODE, body = NO_NODE, offset = 0, k;
    Buf table = {0}, styles = {0};
    char prefix[64], name[96];
    memset(cells, 0, sizeof cells);
    node = tree_block_node(tree, block);
    if ((!tree_is(tree, node, T("p")) && !tree_is(tree, node, T("h"))) ||
        !tree_is(tree, tree->n[node].parent, O("text"))) {
        err("Paste a table after an ordinary body paragraph");
        return 0;
    }
    if (!read_grid(clip, cells, &nr, &nc)) { err("Invalid shared table clipboard"); goto done; }
    do { snprintf(prefix, sizeof prefix, "Oddtext_Grid_%u", ++doc->serial); }
    while (strstr(tree->raw[0], prefix) || (doc->styles_xml && strstr(doc->styles_xml, prefix)));
    fmt(&table, "<table:table xmlns:table=\"" NS_TABLE "\" xmlns:office=\"" NS_OFF
        "\" xmlns:text=\"" NS_TXT "\" table:name=\"%s\">", prefix);
    for (c = 0; c < nc; c++) str(&table, "<table:table-column/>");
    for (i = 0; i < nr * nc; i++) {
        names[i] = -1;
        if (cells[i].style) {
            for (j = 0; j < i; j++)
                if (cells[j].style && !strcmp(cells[i].style, cells[j].style)) break;
            if (j < i) names[i] = names[j];
            else {
                snprintf(name, sizeof name, "%s_%d", prefix, i);
                if (!import_style(cells[i].style, name, &styles)) {
                    err("Invalid shared table formatting");
                    goto done;
                }
                names[i] = i;
            }
        }
        if (!(i % nc)) str(&table, "<table:table-row>");
        str(&table, "<table:table-cell office:value-type=\"string\"");
        if (names[i] >= 0) fmt(&table, " table:style-name=\"%s_%d_C\"", prefix, names[i]);
        str(&table, "><text:p");
        if (names[i] >= 0) fmt(&table, " text:style-name=\"%s_%d_P\"", prefix, names[i]);
        str(&table, ">");
        cell_text(&table, cells[i].text);
        str(&table, "</text:p></table:table-cell>");
        if ((i + 1) % nc == 0) str(&table, "</table:table-row>");
    }
    str(&table, "</table:table>");
    at = tree->n[node].end;
    if (styles.n) {
        for (k = 0; k < tree->count; k++) if (tree->n[k].part == 0) {
            if (tree_is(tree, k, O("automatic-styles"))) auto_node = k;
            if (tree_is(tree, k, O("body"))) body = k;
        }
        if (auto_node == NO_NODE) {
            if (body == NO_NODE || tree->n[body].start > at) goto done;
            offset = tree->n[body].start;
            add(out, tree->raw[0], offset);
            str(out, "<office:automatic-styles xmlns:office=\"" NS_OFF "\">");
            str(out, styles.s);
            str(out, "</office:automatic-styles>");
        } else {
            XmlNode *n = &tree->n[auto_node];
            offset = n->close_start;
            if (offset > at) goto done;
            add(out, tree->raw[0], offset);
            if (n->close_start < n->open_end) {
                /* A self-closing automatic-styles element. */
                k = n->start + 1;
                while (k < n->open_end && tree->raw[0][k] != '/' && tree->raw[0][k] != '>' &&
                       !isspace((unsigned char)tree->raw[0][k])) k++;
                str(out, ">");
                str(out, styles.s);
                str(out, "</");
                add(out, tree->raw[0] + n->start + 1, k - n->start - 1);
                str(out, ">");
                offset = n->end;
            } else str(out, styles.s);
        }
    }
    add(out, tree->raw[0] + offset, at - offset);
    str(out, table.s);
    add(out, tree->raw[0] + at, tree->len[0] - at);
    ok = 1;
done:
    grid_free(cells, LIMIT);
    free(table.s); free(styles.s);
    return ok;
}
