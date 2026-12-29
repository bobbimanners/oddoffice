/* ODF table geometry, deliberately independent of the mutation whitelist.
 * Reading a complex table does not imply that rearranging it is safe. */
#include "oddtext.h"
#include <ctype.h>
#define X(ns,tag) ns "|" tag
#define A(tag) X(NS_TABLE,tag)
#define O(tag) X(NS_OFF,tag)
#define T(tag) X(NS_TXT,tag)
#define TABLE_LIMIT 1000000

/* Test whether a numeric table property denotes a single cell or row. */
static int one(const char *a, const char *b)
{
    return a && !strcmp(a, b);
}

/* Read a bounded numeric table attribute. */
static int number(XmlNode *node, const char *key)
{
    const char *v = xml_attr(node, key);
    char *e;
    long k;
    if (!v)
        return 1;
    k = strtol(v, &e, 10);
    if (e == v || *e || k < 1 || k > TABLE_LIMIT)
        return 0;
    return (int) k;
}

/* Check whether a table node has protected structure. */
static int protected_node(XmlNode *node)
{
    const char *v = xml_attr(node, A("protected"));
    return (v && !one(v, "false") && !one(v, "0")) || xml_attr(node, A("protection-key")) != NULL;
}

/* Determine whether a table cell must remain read-only. */
static int cell_readonly(XmlNode *node)
{
    size_t i;
    const char *v = xml_attr(node, O("value-type"));
    if (protected_node(node) || (v && !one(v, "string")))
        return 1;
    for (i = 0; i < node->na; i++) {
        const char *k = node->a[i].name;
        if (one(k, A("style-name")) || one(k, A("number-columns-repeated")) ||
            one(k, A("number-columns-spanned")) || one(k, A("number-rows-spanned")) ||
            one(k, A("protected")) || one(k, O("value-type")))
            continue;
        /* Writer/Calc extensions may record the actual cached value type. */
        if (one(k, "urn:org:documentfoundation:names:experimental:calc:xmlns:calcext:1.0|value-type") &&
            one(node->a[i].value,
                "string"))
            continue;
        /* Formula, numeric/string cached values, validations, unknown
         * semantics: preserve that cell without disabling its neighbours. */
        return 1;
    }
    return 0;
}

/* Test whether a node can be ignored while mapping a table. */
static int ignore(XmlTree *tree, size_t i)
{
    XmlNode *node = &tree->n[i];
    return node->kind == XN_COMMENT || node->kind == XN_PI || tree_is(tree, i, T("soft-page-break"));
}

/* Determine the declared column count. */
static int columns(XmlTree *tree, size_t i, int *total)
{
    size_t j;
    int k;
    if (tree_is(tree, i, A("table-column"))) {
        k = number(&tree->n[i], A("number-columns-repeated"));
        if (!k || *total > TABLE_LIMIT - k)
            return 0;
        *total += k;
        return 1;
    }
    if (tree_is(tree, i, A("table-column-group")) || tree_is(tree, i, A("table-columns")) || tree_is(tree, i,
            A("table-header-columns"))) {
        for (j = tree->n[i].first; j != NO_NODE; j = tree->n[j].next)
            if (!ignore(tree, j) && !columns(tree, j, total))
                return 0;
        return 1;
    }
    return 0;
}

/* Append a row to the logical table map. */
static int addrow(XmlTree *tree, size_t i, TableMap *table_map, int header, int ro)
{
    TableRow *r;
    size_t j;
    int repeat = number(&tree->n[i], A("number-rows-repeated")), col = 0;
    if (!repeat || table_map->rows > TABLE_LIMIT - repeat)
        return 0;
    if (table_map->nr == table_map->cr) {
        table_map->cr = table_map->cr ? table_map->cr * 2 : 32;
        table_map->row = xrealloc(table_map->row, table_map->cr * sizeof *table_map->row);
    }
    r = &table_map->row[table_map->nr];
    memset(r, 0, sizeof *r);
    r->node = i;
    r->row = table_map->rows + 1;
    r->repeat = repeat;
    r->header = header;
    r->first = table_map->nc;
    r->ro = ro || protected_node(&tree->n[i]) || repeat > 1;
    for (j = tree->n[i].first; j != NO_NODE; j = tree->n[j].next) {
        XmlNode *n = &tree->n[j];
        TableCell *c;
        int cr, rs, cs, covered;
        if (ignore(tree, j))
            continue;
        covered = tree_is(tree, j, A("covered-table-cell"));
        if (!covered && !tree_is(tree, j, A("table-cell")))
            return 0;
        cr = number(n, A("number-columns-repeated"));
        rs = number(n, A("number-rows-spanned"));
        cs = number(n, A("number-columns-spanned"));
        if (!cr || !rs || !cs || col > TABLE_LIMIT - cr)
            return 0;
        if (table_map->nc == table_map->cc) {
            table_map->cc = table_map->cc ? table_map->cc * 2 : 64;
            table_map->cell = xrealloc(table_map->cell, table_map->cc * sizeof *table_map->cell);
        }
        c = &table_map->cell[table_map->nc++];
        c->node = j;
        c->row_index = table_map->nr;
        c->col = col + 1;
        c->repeat = cr;
        c->rspan = rs;
        c->cspan = cs;
        c->covered = covered;
        c->ro = r->ro || covered || cr > 1 || cell_readonly(n);
        /* Repeated spanning anchors are ambiguous for the projection. */
        if (!covered && ((rs > 1 && repeat > 1) || (cs > 1 && cr > 1)))
            c->ro = 1;
        col += cr;
    }
    if (!col)
        return 0;
    r->count = table_map->nc - r->first;
    r->cols = col;
    table_map->nr++;
    table_map->rows += repeat;
    if (col > table_map->cols)
        table_map->cols = col;
    return 1;
}

/* Traverse and map the table's row structures. */
static int rows(XmlTree *tree, size_t i, TableMap *table_map, int header, int ro, int *decl)
{
    size_t j;
    if (ignore(tree, i))
        return 1;
    if (tree_is(tree, i, A("table-row")))
        return addrow(tree, i, table_map, header, ro);
    if (tree_is(tree, i, A("table-header-rows")) || tree_is(tree, i, A("table-rows")) || tree_is(tree, i,
            A("table-row-group"))) {
        header = header || tree_is(tree, i, A("table-header-rows"));
        ro = ro || protected_node(&tree->n[i]);
        for (j = tree->n[i].first; j != NO_NODE; j = tree->n[j].next)
            if (!rows(tree, j, table_map, header, ro, decl))
                return 0;
        return 1;
    }
    if (tree_is(tree, i, A("table-column")) || tree_is(tree, i, A("table-column-group")) || tree_is(tree, i,
            A("table-columns"))
        || tree_is(tree, i, A("table-header-columns")))
        return columns(tree, i, decl);
    return 0;
}

/* Release storage owned by a logical table map. */
void table_map_free(TableMap *table_map)
{
    free(table_map->row);
    free(table_map->cell);
    memset(table_map, 0, sizeof *table_map);
}

/* Build the logical grid including repeated and spanned cells. */
int table_map_build(XmlTree *tree, size_t table, TableMap *table_map)
{
    size_t i;
    int decl = 0;
    memset(table_map, 0, sizeof *table_map);
    if (!tree_is(tree, table, A("table")))
        return 0;
    for (i = tree->n[table].first; i != NO_NODE; i = tree->n[i].next)
        if (!rows(tree, i, table_map, 0, protected_node(&tree->n[table]), &decl))
            goto bad;
    if (!table_map->nr || !table_map->cols)
        goto bad;
    if (decl > table_map->cols)
        table_map->cols = decl;
    /* A span must have corresponding physical slots in its anchor row and
     * fit the table height; do not interpret truncated/malformed markup. */
    for (i = 0; i < table_map->nc; i++) {
        TableCell *c = &table_map->cell[i];
        TableRow *r = &table_map->row[c->row_index];
        if (!c->covered && (c->cspan > r->cols - c->col + 1 || c->rspan > table_map->rows - r->row + 1))
            goto bad;
    }
    return 1;
bad:
    table_map_free(table_map);
    return 0;
}

/* Find the logical table slot at the supplied coordinates. */
const TableCell *table_map_slot(const TableMap *table_map, int row, int col, const TableRow **out)
{
    size_t a = 0, z = table_map->nr;
    const TableRow *r;
    if (out)
        *out = NULL;
    if (row < 1 || col < 1 || row > table_map->rows || col > table_map->cols)
        return NULL;
    while (a < z) {
        size_t mid = a + (z - a) / 2;
        r = &table_map->row[mid];
        if (row < r->row)
            z = mid;
        else if (row >= r->row + r->repeat)
            a = mid + 1;
        else {
            a = mid;
            break;
        }
    }
    if (a >= table_map->nr)
        return NULL;
    r = &table_map->row[a];
    if (out)
        *out = r;
    a = r->first;
    z = a + r->count;
    while (a < z) {
        size_t mid = a + (z - a) / 2;
        const TableCell *c = &table_map->cell[mid];
        if (col < c->col)
            z = mid;
        else if (col >= c->col + c->repeat)
            a = mid + 1;
        else
            return c;
    }
    return NULL;
}

/* Find the anchor cell associated with a logical slot. */
const TableCell *table_map_anchor(const TableMap *table_map, int row, int col, const TableRow **out)
{
    const TableRow *r = NULL;
    const TableCell *c = table_map_slot(table_map, row, col, &r);
    size_t ri, j;
    if (out)
        *out = r;
    if (!c || !c->covered)
        return c;
    /* Covered slots refer to an earlier anchor. Search physical rows,
     * never expand repeated logical rows. Malformed/orphaned slots stay
     * non-editable, rather than jumping into unrelated text. */
    ri = c->row_index + 1;
    while (ri--) {
        const TableRow *q = &table_map->row[ri];
        if (q->repeat != 1 && ri != c->row_index)
            continue;
        for (j = q->first; j < q->first + q->count; j++) {
            const TableCell *a = &table_map->cell[j];
            if (!a->covered && a->repeat == 1 && q->repeat == 1 && col >= a->col && col < a->col + a->cspan &&
                row >= q->row
                && row < q->row + a->rspan) {
                if (out)
                    *out = q;
                return a;
            }
        }
    }
    return c;
}

/* Locate one logical column, also in ODF grouped/repeated declarations. */
size_t table_column_node(XmlTree *tree, size_t table, int col, int *before, int *repeat)
{
    size_t i;
    int n = 0, k;
    for (i = table + 1; i < tree->count && tree->n[i].start < tree->n[table].end; i++) {
        if (!tree_is(tree, i, A("table-column")) ||
            tree_ancestor(tree, tree->n[i].parent, A("table")) != table)
            continue;
        k = number(&tree->n[i], A("number-columns-repeated"));
        if (!k)
            break;
        if (col > n && col <= n + k) {
            *before = col - n - 1;
            *repeat = k;
            return i;
        }
        n += k;
    }
    *before = n;
    *repeat = 0;
    return NO_NODE;
}

/* Isolate a repeated declaration without changing its neighbours' styles.
 * Unrecognised attributes (IDs, extensions) are never duplicated. */
int table_column_width(Doc *doc, XmlTree *tree, size_t table, int col, int cols, const char *value, Buf *out)
{
    int before, repeat, i, n;
    size_t node = table_column_node(tree, table, col, &before, &repeat), a, z, j;
    XmlTree next = {0};
    Buf replacement = {0}, staged = {0}, patch = {0};
    char num[32];
    int ok = 0;
    if (col < 1 || col > cols || cols > 10000 || protected_node(&tree->n[table]))
        goto done;
    if (node != NO_NODE && repeat == 1)
        return tree_set_table_style(doc, tree, node, "table-column", NS_STY "|table-column-properties",
            NS_STY "|column-width", value, out);
    if (node != NO_NODE) {
        XmlNode *p = &tree->n[node];
        if (p->first != NO_NODE)
            goto done;
        for (j = 0; j < p->na; j++)
            if (strcmp(p->a[j].name, A("style-name")) && strcmp(p->a[j].name, A("default-cell-style-name")) &&
                strcmp(p->a[j].name, A("number-columns-repeated")) && strcmp(p->a[j].name, A("visibility")))
                goto done;
        a = p->start;
        z = p->end;
        for (i = 0; i < 3; i++) {
            n = i == 0 ? before : i == 1 ? 1 : repeat - before - 1;
            if (!n)
                continue;
            snprintf(num, sizeof num, "%d", n);
            if (!tree_patch_attribute(tree, node, A("number-columns-repeated"), n == 1 ? NULL : num, &patch))
                goto done;
            add(&replacement, patch.s + a, patch.n - tree->len[0] + z - a);
            free(patch.s);
            memset(&patch, 0, sizeof patch);
        }
    } else {
        /* No declaration for this column: add the missing declarations
         * before the first row/group, after any existing columns. */
        a = tree->n[table].close_start;
        for (j = tree->n[table].first; j != NO_NODE; j = tree->n[j].next)
            if (tree_is(tree, j, A("table-row")) || tree_is(tree, j, A("table-header-rows")) ||
                tree_is(tree, j, A("table-rows")) || tree_is(tree, j, A("table-row-group"))) {
                a = tree->n[j].start;
                break;
            }
        z = a;
        for (i = before + 1; i <= cols; i++)
            str(&replacement, "<table:table-column xmlns:table=\"" NS_TABLE "\"/>");
    }
    if (!tree_replace(tree, 0, a, z, replacement.s, replacement.n, &staged) ||
        !tree_parse(&next, 0, "column width", staged.s, staged.n) || next.limited)
        goto done;
    for (j = 0; j < next.count; j++)
        if (tree_is(&next, j, A("table")) && next.n[j].start == tree->n[table].start)
            break;
    if (j == next.count)
        goto done;
    node = table_column_node(&next, j, col, &before, &repeat);
    if (node != NO_NODE && repeat == 1)
        ok = tree_set_table_style(doc, &next, node, "table-column", NS_STY "|table-column-properties",
            NS_STY "|column-width", value, out);
done:
    tree_free(&next);
    free(replacement.s);
    free(staged.s);
    free(patch.s);
    if (!ok)
        err("Cannot safely set this column width (protected or complex declaration)");
    return ok;
}
