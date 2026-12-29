/* Guarded structural edits of original XML ranges. */
#include "oddtext.h"
#include <ctype.h>
#define X(ns,tag) ns "|" tag
#define T(tag) X(NS_TXT,tag)
#define A(tag) X(NS_TABLE,tag)
#define O(tag) X(NS_OFF,tag)
#define S(tag) X(NS_STY,tag)

/* Set the diagnostic for a refused structural edit and return failure. */
static int fail(const char *s)
{
    err("%s", s);
    return 0;
}

/* Test whether an XML node is a paragraph or heading. */
static int ispara(XmlTree *tree, size_t i)
{
    return tree_is(tree, i, T("p")) || tree_is(tree, i, T("h"));
}

/* Check that a node contains only the permitted attributes. */
static int only_attrs(XmlNode *node, const char *first_allowed, const char *second_allowed)
{
    size_t i;
    for (i = 0; i < node->na; i++)
        if ((!first_allowed || strcmp(node->a[i].name, first_allowed)) && (!second_allowed ||
                strcmp(node->a[i].name,
                    second_allowed)))
            return 0;
    return 1;
}

/* Check whether a paragraph contains only supported inline structure. */
static int plain(XmlTree *tree, size_t i)
{
    size_t j;
    XmlNode *node = &tree->n[i];
    if (!ispara(tree, i) || !only_attrs(node, T("style-name"), T("outline-level")))
        return 0;
    for (j = node->first; j != NO_NODE; j = tree->n[j].next) {
        XmlNode *c = &tree->n[j];
        if (c->kind == XN_TEXT)
            continue;
        if (tree_is(tree, j, T("span")) && only_attrs(c, T("style-name"), NULL)) {
            size_t k;
            for (k = c->first; k != NO_NODE; k = tree->n[k].next)
                if (tree->n[k].kind != XN_TEXT && !tree_is(tree, k, T("s")) && !tree_is(tree, k, T("tab")) &&
                    !tree_is(tree,
                        k, T("line-break")) && !tree_is(tree, k, T("soft-page-break")))
                    return 0;
        } else if (!(tree_is(tree, j, T("s")) || tree_is(tree, j, T("tab")) || tree_is(tree, j, T("line-break")) ||
                tree_is(tree,
                    j, T("soft-page-break"))) || !only_attrs(c, T("c"), NULL) || c->first != NO_NODE)
            return 0;
    }
    return 1;
}

/* Test whether a node can contain adjacent editable paragraphs. */
static int para_container(XmlTree *tree, size_t i)
{
    return tree_is(tree, i, O("text")) || tree_is(tree, i, A("table-cell")) || tree_is(tree, i, T("section"));
}

/* Test whether a paragraph is a direct child of the document body. */
static int bodypara(XmlTree *tree, size_t i)
{
    return ispara(tree, i) && tree_is(tree, tree->n[i].parent, O("text"));
}

/* Append the exact original XML bytes of a node. */
static void raw(Buf *buffer, XmlTree *tree, size_t i)
{
    XmlNode *node = &tree->n[i];
    add(buffer, tree->raw[node->part] + node->start, node->end - node->start);
}

/* Append an opening text-namespace tag with a local namespace declaration. */
static void tag(Buf *buffer, const char *name)
{
    fmt(buffer, "<text:%s xmlns:text=\"" NS_TXT "\">", name);
}

/* Check whether the opening tag contains a namespace declaration. */
static int local_ns(XmlTree *tree, size_t i)
{
    XmlNode *node = &tree->n[i];
    char *s = xn(tree->raw[node->part] + node->start, node->open_end - node->start);
    int result = strstr(s, "xmlns") != NULL;
    free(s);
    return result;
}

/* Test whether a node uses self-closing syntax. */
static int selfclose(XmlNode *node)
{
    return node->close_start < node->open_end;
}

/* Match the native print layout: right-aligned label, 5pt gap, 24pt
 * per nesting level. Declare namespaces locally for imported packages. */
static void list_position(Buf *out, int level)
{
    fmt(out, "<style:list-level-properties xmlns:style=\"" NS_STY
        "\" xmlns:text=\"" NS_TXT "\" xmlns:fo=\"" NS_FO
        "\" fo:text-align=\"end\" text:list-level-position-and-space-mode=\"label-alignment\">"
        "<style:list-level-label-alignment text:label-followed-by=\"listtab\""
        " text:list-tab-stop-position=\"%dpt\" fo:text-indent=\"-%dpt\""
        " fo:margin-left=\"%dpt\"/></style:list-level-properties>",
        LIST_STEP_PT * level, LIST_GAP_PT, LIST_STEP_PT * level);
}

/* Repair only bare levels in our own automatic list definitions. Keep the
 * original tag, attributes and prefixes, and leave imported/custom layouts
 * untouched. Operates on the serialized XML, not the live undo history. */
void struct_list_positions(Buf *xml)
{
    XmlTree tree = {0};
    Buf out = {0};
    size_t i, p = 0;
    if (!strstr(xml->s, "Oddtext_List_"))
        return;
    if (!tree_parse(&tree, 0, "content.xml", xml->s, xml->n) || tree.limited)
        goto done;
    for (i = 0; i < tree.count; i++) {
        XmlNode *n = &tree.n[i];
        size_t slash, end;
        const char *name, *value;
        char *tail;
        long level;
        if ((!tree_is(&tree, i, T("list-level-style-bullet")) &&
                !tree_is(&tree, i, T("list-level-style-number"))) ||
            !selfclose(n) || !tree_is(&tree, n->parent, T("list-style")) ||
            !tree_is(&tree, tree.n[n->parent].parent, O("automatic-styles")))
            continue;
        name = xml_attr(&tree.n[n->parent], S("name"));
        if (!name || strncmp(name, "Oddtext_List_", 13) || !name[13] ||
            name[13 + strspn(name + 13, "0123456789")])
            continue;
        value = xml_attr(n, T("level"));
        if (!value || !*value)
            continue;
        level = strtol(value, &tail, 10);
        if (*tail || level < 1 || level > 10)
            continue;
        slash = n->open_end - 2;
        if (xml->s[slash] != '/' || xml->s[slash + 1] != '>')
            continue;
        end = n->start + 1;
        while (end < slash && !isspace((unsigned char) xml->s[end]) && xml->s[end] != '/')
            end++;
        add(&out, xml->s + p, slash - p);
        str(&out, ">");
        list_position(&out, (int) level);
        str(&out, "</");
        add(&out, xml->s + n->start + 1, end - n->start - 1);
        str(&out, ">");
        p = n->end;
    }
    if (p) {
        add(&out, xml->s + p, xml->n - p);
        free(xml->s);
        *xml = out;
    }
done:
    tree_free(&tree);
}

/* Wrap a range of compatible paragraphs in an ODF list. */
int struct_list_wrap(Doc *doc, XmlTree *t, size_t first, size_t last, int numbered, Buf *out)
{
    size_t a = tree_block_node(t, first), z = tree_block_node(t, last), i, automatic = NO_NODE, body = NO_NODE,
           p;
    Buf list = {0}, styles = {0}, merged = {0};
    char name[64];
    int ok = 0, l;
    if (a == NO_NODE || z == NO_NODE || !ispara(t, a) || !ispara(t, z) || t->n[a].parent != t->n[z].parent ||
        !para_container(t,
            t->n[a].parent))
        return fail("Select paragraphs in one body, section or cell");
    for (i = first; i <= last; i++)
        if (!doc->b[i].hidden && doc->b[i].ro)
            return fail("Selection includes protected content");
    for (i = a; ; i = t->n[i].next) {
        if (i == NO_NODE || !tree_is(t, i, T("p")) || !plain(t, i))
            return fail("List conversion requires adjacent ordinary paragraphs");
        if (i == z)
            break;
    }
    do {
        snprintf(name, sizeof name, "Oddtext_List_%u", ++doc->serial);
    } while (strstr(t->raw[0], name) || strstr(t->raw[1] ? t->raw[1] : "", name));
    fmt(&list, "<text:list xmlns:text=\"" NS_TXT "\" text:style-name=\"%s\">", name);
    p = t->n[a].start;
    for (i = a; ; i = t->n[i].next) {
        add(&list, t->raw[0] + p, t->n[i].start - p);
        tag(&list, "list-item");
        raw(&list, t, i);
        str(&list, "</text:list-item>");
        p = t->n[i].end;
        if (i == z)
            break;
    }
    str(&list, "</text:list>");
    fmt(&styles, "<text:list-style xmlns:text=\"" NS_TXT "\" xmlns:style=\"" NS_STY "\" style:name=\"%s\">",
        name);
    for (l = 1; l <= 10; l++) {
        if (numbered)
            fmt(&styles, "<text:list-level-style-number text:level=\"%d\" style:num-format=\"1\" style:num-suffix=\".\">",
                l);
        else
            fmt(&styles, "<text:list-level-style-bullet text:level=\"%d\" text:bullet-char=\"&#x2022;\">", l);
        list_position(&styles, l);
        str(&styles, numbered ? "</text:list-level-style-number>" : "</text:list-level-style-bullet>");
    }
    str(&styles, "</text:list-style>");
    for (i = 0; i < t->count; i++) {
        if (t->n[i].part != 0)
            continue;
        if (tree_is(t, i, O("automatic-styles")))
            automatic = i;
        if (tree_is(t, i, O("body")))
            body = i;
    }
    if (body == NO_NODE)
        goto done;
    if (automatic == NO_NODE) {
        p = t->n[body].start;
        add(&merged, t->raw[0], p);
        str(&merged, "<office:automatic-styles xmlns:office=\"" NS_OFF "\">");
        str(&merged, styles.s);
        str(&merged, "</office:automatic-styles>");
    } else {
        XmlNode *node = &t->n[automatic];
        p = node->close_start;
        add(&merged, t->raw[0], p);
        if (selfclose(node)) {
            size_t k = node->start + 1;
            while (k < node->open_end && t->raw[0][k] != '/' && t->raw[0][k] != '>' &&
                !isspace((unsigned char) t->raw[0][k]))
                k++;
            str(&merged, ">");
            str(&merged, styles.s);
            str(&merged, "</");
            add(&merged, t->raw[0] + node->start + 1, k - node->start - 1);
            str(&merged, ">");
            p = node->end;
        } else
            str(&merged, styles.s);
    }
    if (p > t->n[a].start)
        goto done;
    add(&merged, t->raw[0] + p, t->n[a].start - p);
    str(&merged, list.s);
    add(&merged, t->raw[0] + t->n[z].end, t->len[0] - t->n[z].end);
    *out = merged;
    merged.s = NULL;
    ok = 1;
done:
    free(list.s);
    free(styles.s);
    free(merged.s);
    if (!ok)
        err("Cannot construct native list");
    return ok;
}

/* Split a compatible list item at the requested paragraph boundary. */
int struct_list_split(Doc *doc, XmlTree *tree, size_t block, size_t pos, Buf *out)
{
    size_t i = tree_block_node(tree, block), item;
    Block a, b;
    Buf buffer = {0};
    int ok;
    if (i == NO_NODE || !plain(tree, i) || !tree_is(tree, i, T("p")))
        return fail("Cannot split protected list paragraph");
    item = tree->n[i].parent;
    if (!tree_is(tree, item, T("list-item")) || !only_attrs(&tree->n[item], T("start-value"), NULL) ||
        tree->n[item].first != i || tree->n[i].next != NO_NODE)
        return fail("Enter: complex list item; use Ctrl-J for line break");
    a = block_copy(&doc->b[block]);
    b = new_block(&a);
    glyph_insert(&b, 0, a.g ? a.g + pos : NULL, a.n - pos);
    glyph_delete(&a, pos, a.n - pos);
    a.changed = 1;
    /* Preserve original wrapper and its namespace scope, including declarations. */
    add(&buffer, tree->raw[0] + tree->n[item].start, tree->n[i].start - tree->n[item].start);
    doc_emit_block(doc, &buffer, &a);
    add(&buffer, tree->raw[0] + tree->n[i].end, tree->n[item].end - tree->n[i].end);
    tag(&buffer, "list-item");
    doc_emit_block(doc, &buffer, &b);
    str(&buffer, "</text:list-item>");
    ok = tree_replace(tree, 0, tree->n[item].start, tree->n[item].end, buffer.s, buffer.n, out);
    free(buffer.s);
    block_free(&a);
    block_free(&b);
    return ok;
}

/* Unwrap supported list items into ordinary paragraphs. */
int struct_list_unwrap(XmlTree *tree, size_t node, Buf *out)
{
    size_t list = tree_ancestor(tree, node, T("list")), i, j;
    Buf buffer = {0};
    int ok = 0;
    if (list == NO_NODE || !para_container(tree, tree->n[list].parent) || !only_attrs(&tree->n[list],
            T("style-name"),
            NULL))
        return fail("Only simple lists in a body, section or cell can be unwrapped");
    if (local_ns(tree, list)) {
        const char *name = xml_attr(&tree->n[list], T("style-name"));
        char *op = xn(tree->raw[0] + tree->n[list].start, tree->n[list].open_end - tree->n[list].start);
        Buf expected = {0};
        int safe = 0;
        if (name && !strncmp(name, "Oddtext_List_", 13)) {
            fmt(&expected, "<text:list xmlns:text=\"" NS_TXT "\" text:style-name=\"");
            escxml(&expected, name);
            str(&expected, "\">");
            safe = !strcmp(op, expected.s);
        }
        free(expected.s);
        free(op);
        if (!safe)
            return fail("List has local namespace bindings; unwrap protected");
    }
    for (i = tree->n[list].first; i != NO_NODE; i = tree->n[i].next) {
        if (!tree_is(tree, i, T("list-item")) || tree->n[i].na)
            goto done;
        if (local_ns(tree, i)) {
            char *op = xn(tree->raw[0] + tree->n[i].start, tree->n[i].open_end - tree->n[i].start);
            int safe = !strcmp(op, "<text:list-item xmlns:text=\"" NS_TXT "\">");
            free(op);
            if (!safe)
                goto done;
        }
        for (j = tree->n[i].first; j != NO_NODE; j = tree->n[j].next) {
            if (!plain(tree, j))
                goto done;
            raw(&buffer, tree, j);
        }
    }
    /* Namespace bindings may be on the removed wrappers. Validate after patch. */
    ok = tree_replace(tree, 0, tree->n[list].start, tree->n[list].end, buffer.s, buffer.n, out);
done:
    free(buffer.s);
    if (!ok)
        err("Complex list structure protected");
    return ok;
}

/* Delete only an empty, single-paragraph list item. Do not discard
 * attributes, embedded structures, comments or other items. If it was
 * the only item, keep its paragraph by unwrapping the simple list. */
int struct_list_delete_empty(Doc *doc, XmlTree *tree, size_t block, Buf *out)
{
    size_t i = tree_block_node(tree, block), item, list;
    XmlNode *node, *it, *ls;
    if (i == NO_NODE || doc->b[block].n || doc->b[block].ro ||
        !tree_is(tree, i, T("p")) || !plain(tree, i))
        return fail("Empty an ordinary list item before removing it");
    node = &tree->n[i];
    item = node->parent;
    if (!tree_is(tree, item, T("list-item")))
        return fail("Protected list item");
    it = &tree->n[item];
    list = it->parent;
    if (!tree_is(tree, list, T("list")) || !only_attrs(it, T("start-value"), NULL) || it->first != i ||
        node->next != NO_NODE ||
        !tree_whitespace(tree, 0, it->open_end, node->start) ||
        !tree_whitespace(tree, 0, node->end, it->close_start))
        return fail("Complex list item protected");
    ls = &tree->n[list];
    if (ls->first == item && it->next == NO_NODE) {
        if (!tree_whitespace(tree, 0, ls->open_end, it->start) ||
            !tree_whitespace(tree, 0, it->end, ls->close_start))
            return fail("Protected markup in list");
        if (xml_attr(ls, T("continue-list")) || xml_attr(ls, T("continue-numbering")) ||
            xml_attr(it, T("start-value")))
            return struct_list_level(doc, tree, block, -1, out);
        return struct_list_unwrap(tree, i, out);
    }
    return tree_replace(tree, 0, it->start, it->end, NULL, 0, out);
}

/* Move only ordinary list items. Wrapper scope is safe to remove or copy
 * when it has no local bindings (or only our standard text binding). */
static int safe_wrapper(XmlTree *tree, size_t i, const char *a)
{
    XmlNode *node = &tree->n[i];
    char *op, *p;
    int safe;
    if (!only_attrs(node, a, NULL) || selfclose(node))
        return 0;
    if (!local_ns(tree, i))
        return 1;
    op = xn(tree->raw[0] + node->start, node->open_end - node->start);
    p = strstr(op, "xmlns:text=\"" NS_TXT "\"");
    safe = p && !strstr(p + strlen("xmlns:text=\"" NS_TXT "\""), "xmlns") && strstr(op, "xmlns") == p;
    free(op);
    return safe;
}

/* Check whether a list container has the supported structure. */
static int simple_list(XmlTree *tree, size_t i)
{
    size_t j, p;
    XmlNode *node;
    if (!tree_is(tree, i, T("list")) || !safe_wrapper(tree, i, T("style-name")))
        return 0;
    node = &tree->n[i];
    p = node->open_end;
    for (j = node->first; j != NO_NODE; j = tree->n[j].next) {
        if (!tree_is(tree, j, T("list-item")) || !tree_whitespace(tree, 0, p, tree->n[j].start))
            return 0;
        p = tree->n[j].end;
    }
    return tree_whitespace(tree, 0, p, node->close_start);
}

/* Check whether a list item has the supported structure. */
static int simple_item(XmlTree *tree, size_t i, size_t *p)
{
    XmlNode *node;
    size_t j;
    if (!tree_is(tree, i, T("list-item")) || !safe_wrapper(tree, i, NULL))
        return 0;
    node = &tree->n[i];
    j = node->first;
    if (j == NO_NODE || !tree_is(tree, j, T("p")) || !plain(tree, j) || tree->n[j].next != NO_NODE ||
        !tree_whitespace(tree, 0, node->open_end, tree->n[j].start) ||
        !tree_whitespace(tree, 0, tree->n[j].end, node->close_start))
        return 0;
    *p = j;
    return 1;
}

/* Append the original bytes of a source range. */
static void range_raw(Buf *buffer, XmlTree *tree, size_t a, size_t z)
{
    add(buffer, tree->raw[0] + a, z - a);
}

/* Append a list opening tag from the source. */
static void list_open(Buf *buffer, XmlTree *tree, size_t i)
{
    range_raw(buffer, tree, tree->n[i].start, tree->n[i].open_end);
}

/* Append the matching list closing tag. */
static void list_close(Buf *buffer, XmlTree *tree, size_t i)
{
    range_raw(buffer, tree, tree->n[i].close_start, tree->n[i].end);
}

/* Indent below the preceding sibling, or promote to the parent list. When
 * promoting a middle item, its following siblings become its children so
 * document order is preserved. At level one, remove just its bullet. */
int struct_list_level(Doc *doc, XmlTree *tree, size_t block, int dir, Buf *out)
{
    size_t p = tree_block_node(tree, block), item, list, prev, next, parent, outer, q, k, tail;
    XmlNode *node, *ls, *pr, *pa;
    Buf buffer = {0};
    int ok = 0;
    if (p == NO_NODE || doc->b[block].ro || tree->limited)
        return fail("Protected list paragraph");
    item = tree->n[p].parent;
    /* Leaving an empty final numbered item must not duplicate the list's
     * continuation attributes or ID by copying its wrapper. Keep the
     * original list whole, and write a fresh ordinary paragraph. */
    if (dir < 0 && !doc->b[block].n && !doc->b[block].empty_path &&
        tree_is(tree, item, T("list-item")) && only_attrs(&tree->n[item], T("start-value"), NULL) &&
        tree->n[item].first == p && tree->n[p].next == NO_NODE && tree->n[item].next == NO_NODE && plain(tree,
            p) &&
        tree_whitespace(tree, 0, tree->n[item].open_end, tree->n[p].start) &&
        tree_whitespace(tree, 0, tree->n[p].end, tree->n[item].close_start)) {
        size_t l = tree->n[item].parent;
        if (tree_is(tree, l, T("list")) && para_container(tree, tree->n[l].parent) &&
            (xml_attr(&tree->n[l], T("continue-list")) || xml_attr(&tree->n[l], T("continue-numbering")) ||
                xml_attr(&tree->n[l], X(NS_XML, "id")) || xml_attr(&tree->n[item], T("start-value")))) {
            int rest = tree->n[l].first != item;
            size_t ai;
            for (ai = 0; ai < tree->n[l].na; ai++) {
                const char *key = tree->n[l].a[ai].name;
                if (strcmp(key, T("style-name")) && strcmp(key, T("continue-list")) &&
                    strcmp(key, T("continue-numbering")) && strcmp(key, X(NS_XML, "id")) && strcmp(key,
                        T("id")))
                    return fail("Complex list wrapper protected");
            }
            if (!tree_whitespace(tree, 0, tree->n[item].end, tree->n[l].close_start))
                return fail("Protected list ending");
            if (!rest && (xml_attr(&tree->n[l], X(NS_XML, "id")) || xml_attr(&tree->n[l], T("id"))))
                return fail("Cannot remove the last item of a referenced list");
            if (rest) {
                range_raw(&buffer, tree, tree->n[l].start, tree->n[item].start);
                list_close(&buffer, tree, l);
            }
            str(&buffer, "<text:p xmlns:text=\"" NS_TXT "\"");
            if (*doc->b[block].style) {
                str(&buffer, " text:style-name=\"");
                escxml(&buffer, doc->b[block].style);
                str(&buffer, "\"");
            }
            str(&buffer, "/>");
            ok = tree_replace(tree, 0, tree->n[l].start, tree->n[l].end, buffer.s, buffer.n, out);
            free(buffer.s);
            return ok;
        }
    }
    if (!simple_item(tree, item, &q) || p != q)
        return fail("Only single-paragraph list items can be moved");
    node = &tree->n[item];
    list = node->parent;
    if (!simple_list(tree, list))
        return fail("Complex list wrapper protected");
    ls = &tree->n[list];
    prev = tree_prev(tree, item);
    next = node->next;
    if (dir > 0) {
        const char *a, *b;
        if (doc->b[block].list_level >= 10)
            return fail("Maximum list depth is 10");
        if (prev == NO_NODE || !safe_wrapper(tree, prev, NULL))
            return fail("Indent requires a preceding ordinary list item");
        pr = &tree->n[prev];
        tail = pr->last;
        if (tail == NO_NODE)
            return fail("Empty preceding item");
        /* Existing sublist must be the last child, with the same style (or
         * inherited style). Do not merge differently styled list groups. */
        if (tree_is(tree, tail, T("list"))) {
            a = xml_attr(ls, T("style-name"));
            b = xml_attr(&tree->n[tail], T("style-name"));
            if (!simple_list(tree, tail) || (b && (!a || strcmp(a, b))))
                return fail("Preceding item has a different or complex sublist");
            if (!tree_whitespace(tree, 0, tree->n[tail].end, pr->close_start))
                return fail("Protected preceding item");
            range_raw(&buffer, tree, pr->start, tree->n[tail].close_start);
            raw(&buffer, tree, item);
            range_raw(&buffer, tree, tree->n[tail].close_start, node->start);
        } else {
            if (!simple_item(tree, prev, &q))
                return fail("Complex preceding list item");
            range_raw(&buffer, tree, pr->start, pr->close_start);
            list_open(&buffer, tree, list);
            raw(&buffer, tree, item);
            list_close(&buffer, tree, list);
            range_raw(&buffer, tree, pr->close_start, node->start);
        }
        ok = tree_replace(tree, 0, pr->start, node->end, buffer.s, buffer.n, out);
    } else {
        parent = ls->parent;
        if (para_container(tree, parent)) {
            if (prev != NO_NODE) {
                range_raw(&buffer, tree, ls->start, node->start);
                list_close(&buffer, tree, list);
            }
            raw(&buffer, tree, p);
            if (next != NO_NODE) {
                list_open(&buffer, tree, list);
                range_raw(&buffer, tree, node->end, ls->end);
            }
            ok = tree_replace(tree, 0, ls->start, ls->end, buffer.s, buffer.n, out);
        } else {
            if (!tree_is(tree, parent, T("list-item")) || !safe_wrapper(tree, parent, NULL))
                return fail("Complex parent item protected");
            pa = &tree->n[parent];
            outer = pa->parent;
            if (!simple_list(tree, outer) || pa->last != list || !tree_whitespace(tree, 0, ls->end,
                    pa->close_start))
                return fail("Sublist must end its parent item");
            /* Require ordinary paragraph(s) before the sublist. */
            for (k = pa->first; k != list; k = tree->n[k].next)
                if (k == NO_NODE || !plain(tree, k))
                    return fail("Complex parent item protected");
            if (pa->first == list)
                return fail("Parent item has no paragraph");
            range_raw(&buffer, tree, pa->start, ls->start);
            if (prev != NO_NODE) {
                range_raw(&buffer, tree, ls->start, node->start);
                list_close(&buffer, tree, list);
            }
            range_raw(&buffer, tree, ls->end, pa->end);
            if (next == NO_NODE)
                raw(&buffer, tree, item);
            else {
                range_raw(&buffer, tree, node->start, node->close_start);
                list_open(&buffer, tree, list);
                range_raw(&buffer, tree, node->end, ls->end);
                list_close(&buffer, tree, item);
            }
            ok = tree_replace(tree, 0, pa->start, pa->end, buffer.s, buffer.n, out);
        }
    }
    free(buffer.s);
    return ok;
}

/* Join adjacent ordinary list items only when their paragraph styles agree.
 * The first item keeps its wrapper; no unrelated list markup is rewritten. */
int struct_list_join(Doc *doc, XmlTree *tree, size_t first, size_t second, Buf *out)
{
    size_t a = tree_block_node(tree, first), z = tree_block_node(tree, second), i, j, p, q;
    Block block;
    Buf buffer = {0};
    int ok;
    if (a == NO_NODE || z == NO_NODE || doc->b[first].ro || doc->b[second].ro || !doc->b[second].join_safe ||
        strcmp(doc->b[first].style, doc->b[second].style))
        return fail("List items have differing styles or protected content");
    i = tree->n[a].parent;
    j = tree->n[z].parent;
    if (!simple_item(tree, i, &p) || !simple_item(tree, j, &q) || p != a || q != z ||
        tree->n[i].next != j || tree->n[i].parent != tree->n[j].parent ||
        !simple_list(tree, tree->n[i].parent) || !tree_whitespace(tree, 0, tree->n[i].end, tree->n[j].start))
        return fail("Only adjacent ordinary items in the same list can be joined");
    block = block_copy(&doc->b[first]);
    glyph_insert(&block, block.n, doc->b[second].g, doc->b[second].n);
    block.changed = 1;
    range_raw(&buffer, tree, tree->n[i].start, tree->n[a].start);
    doc_emit_block(doc, &buffer, &block);
    range_raw(&buffer, tree, tree->n[a].end, tree->n[i].end);
    range_raw(&buffer, tree, tree->n[i].end, tree->n[j].start);
    ok = tree_replace(tree, 0, tree->n[i].start, tree->n[j].end, buffer.s, buffer.n, out);
    block_free(&block);
    free(buffer.s);
    return ok;
}

/* Different automatic names can describe the same generated list style.
 * Compare complete definitions, not merely their visible bullet or number. */
static int equal_except_value(const char *, size_t, size_t, const XmlAttr *, size_t, size_t, const XmlAttr *);

/* Check compatibility of two list style references. */
static int same_list_style(XmlTree *tree, size_t a, size_t b)
{
    const char *x = xml_attr(&tree->n[a], T("style-name"));
    const char *y = xml_attr(&tree->n[b], T("style-name"));
    const XmlNode *node = NULL, *sy = NULL;
    const XmlAttr *attribute = NULL, *ky = NULL;
    size_t i, j;
    if (!x || !y)
        return !x && !y;
    if (!strcmp(x, y))
        return 1;
    if (strncmp(x, "Oddtext_List_", 13) || strncmp(y, "Oddtext_List_", 13))
        return 0;
    for (i = 0; i < tree->count; i++) {
        const XmlNode *n = &tree->n[i];
        const char *name;
        if (n->part != 0 || !tree_is(tree, i, T("list-style")) ||
            !tree_is(tree, n->parent, O("automatic-styles")))
            continue;
        name = xml_attr(n, S("name"));
        if (!name)
            continue;
        if (strcmp(name, x) && strcmp(name, y))
            continue;
        for (j = 0; j < n->na; j++)
            if (!strcmp(n->a[j].name, S("name")))
                break;
        if (j == n->na)
            return 0;
        if (!strcmp(name, x)) {
            if (node)
                return 0;
            node = n;
            attribute = &n->a[j];
        } else {
            if (sy)
                return 0;
            sy = n;
            ky = &n->a[j];
        }
    }
    return node && sy && node->parent == sy->parent &&
        equal_except_value(tree->raw[0], node->start, node->end, attribute, sy->start, sy->end, ky);
}

/* Reindex after each lexical attribute patch. An attribute change never
 * changes node order, so source node indices remain valid. */
static int number_attr(XmlTree *work, size_t node, const char *key, const char *value)
{
    Buf xml = {0};
    XmlTree next = {0};
    int ok = 0;
    if (!value && !xml_attr(&work->n[node], key))
        return 1;
    if (tree_patch_attribute(work, node, key, value, &xml) &&
        tree_parse(&next, 0, "list numbering", xml.s, xml.n) && !next.limited) {
        tree_free(work);
        *work = next;
        memset(&next, 0, sizeof next);
        ok = 1;
    }
    tree_free(&next);
    free(xml.s);
    return ok;
}

int struct_list_numbering(Doc *doc, XmlTree *tree, size_t block, int mode, int number, Buf *out)
{
    size_t p = tree_block_node(tree, block), item, list, first, prev = NO_NODE, k;
    XmlTree work = {0};
    char num[24], id[80], *ref = NULL;
    const char *existing;
    int ok = 0;
    err("Cannot safely change list numbering");
    if (p == NO_NODE || tree->limited || doc->tracked || doc->b[block].ro || !doc->b[block].list_ordered)
        return fail("Select an editable numbered list item");
    item = tree_ancestor(tree, p, T("list-item"));
    list = tree_ancestor(tree, p, T("list"));
    if (item == NO_NODE || list == NO_NODE || tree->n[item].parent != list)
        return fail("Select an ordinary numbered list item");
    for (first = tree->n[list].first; first != NO_NODE && !tree_is(tree, first,
            T("list-item")); first = tree->n[first].next);
    if (first == NO_NODE)
        return fail("List has no numbered items");
    if (!tree_parse(&work, 0, "list numbering", tree->raw[0], tree->len[0]) || work.limited)
        goto done;
    if (mode == 0) {
        if (number < 1 || number >= 1000000) {
            err("Choose a number from 1 to 999999");
            goto done;
        }
        snprintf(num, sizeof num, "%d", number);
        ok = number_attr(&work, item, T("start-value"), num);
    } else if (mode == 1) {
        ok = number_attr(&work, item, T("start-value"), NULL);
    } else if (mode == 2) {
        /* Only choose a preceding sibling with compatible list style.
         * The explicit ID reference also survives intervening paragraphs. */
        for (k = tree->n[tree->n[list].parent].first; k != list && k != NO_NODE; k = tree->n[k].next)
            if (tree_is(tree, k, T("list")) && same_list_style(tree, k, list))
                prev = k;
        if (prev == NO_NODE) {
            err("No earlier compatible numbered list in this container");
            goto done;
        }
        existing = xml_attr(&work.n[prev], X(NS_XML, "id"));
        if (!existing)
            existing = xml_attr(&work.n[prev], T("id"));
        if (existing && *existing) {
            size_t hits = 0;
            for (k = 0; k < work.count; k++) {
                const char *x = xml_attr(&work.n[k], X(NS_XML, "id")), *y = xml_attr(&work.n[k], T("id"));
                if ((x && !strcmp(x, existing)) || (y && !strcmp(y, existing)))
                    hits++;
            }
            if (hits != 1) {
                err("Earlier list ID is ambiguous");
                goto done;
            }
            ref = xs(existing);
        } else {
            do {
                snprintf(id, sizeof id, "Oddtext_List_Id_%u", ++doc->serial);
            } while (strstr(work.raw[0], id));
            ref = xs(id);
            if (!number_attr(&work, prev, X(NS_XML, "id"), ref))
                goto done;
        }
        ok = number_attr(&work, list, T("continue-list"), ref) &&
            number_attr(&work, list, T("continue-numbering"), "true") &&
            number_attr(&work, first, T("start-value"), NULL);
    } else if (mode == 3) {
        ok = number_attr(&work, list, T("continue-list"), NULL) &&
            number_attr(&work, list, T("continue-numbering"), NULL) &&
            number_attr(&work, first, T("start-value"), "1");
    }
    if (ok)
        add(out, work.raw[0], work.len[0]);
done:
    free(ref);
    tree_free(&work);
    return ok;
}

/* A gap is disposable only if it is an ordinary, genuinely empty paragraph.
 * IDs, comments, bookmarks, spans and other XML are never thrown away. */
static int empty_list_gap(XmlTree *tree, size_t p)
{
    return tree_is(tree, p, T("p")) && only_attrs(&tree->n[p], T("style-name"), NULL) &&
        tree->n[p].first == NO_NODE &&
        (selfclose(&tree->n[p]) || tree->n[p].open_end == tree->n[p].close_start);
}

/* Join adjacent list containers without changing any item or paragraph.
 * From a gap, join the surrounding lists; from an item, join its list
 * with the following one (optionally across one empty paragraph). */
int struct_list_groups_join(Doc *doc, XmlTree *tree, size_t block, Buf *out)
{
    size_t p = tree_block_node(tree, block), a, b, gap = NO_NODE, parent;
    XmlNode *node, *y;
    Buf buffer = {0};
    int ok;
    if (p == NO_NODE || tree->limited || doc->b[block].ro)
        return fail("Protected list structure");
    a = tree_ancestor(tree, p, T("list"));
    if (a == NO_NODE) {
        if (!empty_list_gap(tree, p))
            return fail("Place cursor in first list or empty paragraph between lists");
        gap = p;
        a = tree_prev(tree, p);
        b = tree->n[p].next;
    } else {
        b = tree->n[a].next;
        if (empty_list_gap(tree, b)) {
            gap = b;
            b = tree->n[b].next;
        }
    }
    if (!tree_is(tree, a, T("list")) || !tree_is(tree, b, T("list")))
        return fail("No adjacent lists to join");
    node = &tree->n[a];
    y = &tree->n[b];
    parent = node->parent;
    if (parent != y->parent || !para_container(tree, parent) || !simple_list(tree, a) || !simple_list(tree,
            b) ||
        (local_ns(tree, a) != local_ns(tree, b)))
        return fail("Complex or nested list containers protected");
    if (!same_list_style(tree, a, b))
        return fail("Lists have different styles; not joined");
    if (gap != NO_NODE) {
        if (!tree_whitespace(tree, 0, node->end, tree->n[gap].start) ||
            !tree_whitespace(tree, 0, tree->n[gap].end, y->start))
            return fail("Protected markup between lists");
    } else if (!tree_whitespace(tree, 0, node->end, y->start))
        return fail("Protected markup between lists");
    range_raw(&buffer, tree, node->start, node->close_start);
    if (gap != NO_NODE) {
        range_raw(&buffer, tree, node->end, tree->n[gap].start);
        range_raw(&buffer, tree, tree->n[gap].end, y->start);
    } else
        range_raw(&buffer, tree, node->end, y->start);
    range_raw(&buffer, tree, y->open_end, y->close_start);
    list_close(&buffer, tree, a);
    ok = tree_replace(tree, 0, node->start, y->end, buffer.s, buffer.n, out);
    free(buffer.s);
    return ok;
}

/* Check whether a cell can participate in a structural table edit. */
static int cell_ok(XmlTree *tree, size_t i)
{
    XmlNode *node = &tree->n[i];
    const char *type = xml_attr(node, O("value-type"));
    size_t j;
    if (!tree_is(tree, i, A("table-cell")) || !only_attrs(node, A("style-name"), O("value-type")) || (type &&
            strcmp(type,
                "string")) || node->first == NO_NODE)
        return 0;
    for (j = node->first; j != NO_NODE; j = tree->n[j].next)
        if (!ispara(tree, j))
            return 0;
    return 1;
}

/* Determine the dimensions of a supported table. */
int struct_table_shape(XmlTree *tree, size_t table, int *rows, int *cols)
{
    size_t i, j;
    int r = 0, c = 0;
    if (!tree_is(tree, table, A("table")))
        return 0;
    for (i = tree->n[table].first; i != NO_NODE; i = tree->n[i].next) {
        int n = 0;
        if (tree_is(tree, i, A("table-column")))
            continue;
        if (!tree_is(tree, i, A("table-row")) || !only_attrs(&tree->n[i], A("style-name"), NULL))
            return 0;
        for (j = tree->n[i].first; j != NO_NODE; j = tree->n[j].next) {
            if (!cell_ok(tree, j))
                return 0;
            n++;
        }
        if (!n || (c && c != n))
            return 0;
        c = n;
        r++;
    }
    if (!r || !c)
        return 0;
    *rows = r;
    *cols = c;
    return 1;
}

/* Locate a cell in a supported table. */
size_t struct_table_cell(XmlTree *tree, size_t table, int row, int col)
{
    size_t i, j;
    for (i = tree->n[table].first; i != NO_NODE; i = tree->n[i].next)
        if (tree_is(tree, i, A("table-row")) && !--row) {
            for (j = tree->n[i].first; j != NO_NODE; j = tree->n[j].next)
                if (tree_is(tree, j, A("table-cell")) && !--col)
                    return j;
            break;
        }
    return NO_NODE;
}

/* Emit XML for an empty table cell. */
static void empty_cell(Buf *buffer)
{
    str(buffer, "<table:table-cell xmlns:table=\"" NS_TABLE "\" xmlns:office=\"" NS_OFF "\" office:value-type=\"string\"><text:p xmlns:text=\"" NS_TXT "\"/></table:table-cell>");
}

/* Emit XML for a row of empty cells. */
static void empty_row(Buf *buffer, int cols)
{
    int c;
    str(buffer, "<table:table-row xmlns:table=\"" NS_TABLE "\">");
    for (c = 0; c < cols; c++)
        empty_cell(buffer);
    str(buffer, "</table:table-row>");
}

/* Insert a new rectangular table after a body paragraph. */
int struct_table_insert(Doc *doc, XmlTree *tree, size_t block, int rows, int cols, Buf *out)
{
    size_t i = tree_block_node(tree, block), at;
    Buf buffer = {0};
    char name[64];
    int r, c, ok;
    if (i == NO_NODE || !bodypara(tree, i) || rows < 1 || rows > 30 || cols < 1 || cols > 20)
        return fail("Insert a 1-30 row, 1-20 column table after a body paragraph");
    do {
        snprintf(name, sizeof name, "Oddtext_Table_%u", ++doc->serial);
    } while (strstr(tree->raw[0], name));
    fmt(&buffer, "<table:table xmlns:table=\"" NS_TABLE "\" table:name=\"%s\">", name);
    for (c = 0; c < cols; c++)
        str(&buffer, "<table:table-column/>");
    for (r = 0; r < rows; r++)
        empty_row(&buffer, cols);
    str(&buffer, "</table:table>");
    at = tree->n[i].end;
    ok = tree_replace(tree, 0, at, at, buffer.s, buffer.n, out);
    free(buffer.s);
    return ok;
}

/* Only explicit rectangular tables; reject formulas, spans, repeated cells,
 * unusual table attributes, and destructive removal of nonempty cells. */
static int empty(XmlTree *tree, size_t cell)
{
    size_t j, k;
    for (j = tree->n[cell].first; j != NO_NODE; j = tree->n[j].next) {
        if (!plain(tree, j))
            return 0;
        for (k = tree->n[j].first; k != NO_NODE; k = tree->n[k].next) {
            if (tree->n[k].kind != XN_TEXT || *tree->n[k].value)
                return 0;
        }
    }
    return 1;
}

/* A bounded explicit grid is required for merge/split. Covered repeats
 * are permitted, but repeated anchors/rows, holes and overlapping spans
 * are ambiguous and therefore never edited. */
static int span_grid(const TableMap *map)
{
    int active[256] = {0};
    size_t i, j;
    int k, end;
    if (map->cols < 1 || map->cols > 256 || map->nr > 10000)
        return 0;
    for (i = 0; i < map->nr; i++) {
        const TableRow *r = &map->row[i];
        if (r->repeat != 1 || r->cols != map->cols)
            return 0;
        for (j = r->first; j < r->first + r->count; j++) {
            const TableCell *c = &map->cell[j];
            end = c->col - 1 + (c->covered ? c->repeat : c->cspan);
            if (end > map->cols)
                return 0;
            if (c->covered) {
                if (c->rspan != 1 || c->cspan != 1)
                    return 0;
                for (k = c->col - 1; k < end; k++)
                    if (active[k] <= (int) i)
                        return 0;
            } else {
                if (c->repeat != 1 || i + c->rspan > map->nr)
                    return 0;
                for (k = c->col - 1; k < end; k++) {
                    if (active[k] > (int) i)
                        return 0;
                    active[k] = (int) i + c->rspan;
                }
            }
        }
    }
    return 1;
}

/* Only ordinary text cell attributes may change identity. The selected
 * anchor's content remains opaque and exact; the other cells must be
 * explicitly empty (including any covered-cell content on a split). */
static int span_attrs(const XmlNode *n)
{
    size_t i;
    const char *type = xml_attr(n, O("value-type"));
    if (type && strcmp(type, "string"))
        return 0;
    for (i = 0; i < n->na; i++) {
        const char *key = n->a[i].name;
        if (strcmp(key, A("style-name")) && strcmp(key, O("value-type")) &&
            strcmp(key, A("number-columns-spanned")) &&
            strcmp(key, A("number-rows-spanned")) &&
            strcmp(key, A("number-columns-repeated")))
            return 0;
    }
    return 1;
}

/* Rewrite only the cell container name and span/repeat attributes. Retain
 * namespace declarations and the entire original child range verbatim.
 * A split of an imported empty covered cell supplies a real paragraph. */
static int rewrite_cell(XmlTree *tree, const XmlNode *n, Buf *out,
    int covered, int rows, int cols, const char *fallback)
{
    const char *src = tree->raw[0], *name = covered ? "covered-table-cell" : "table-cell";
    size_t a = n->start + 1, z = a, prefix = 0, p, q, end, i;
    char ns[48];
    unsigned serial = 0;
    while (z < n->open_end && !isspace((unsigned char) src[z]) &&
        src[z] != '/' && src[z] != '>') {
        if (src[z] == ':')
            prefix = z - a + 1;
        z++;
    }
    if (z == a || n->open_end <= z)
        return 0;
    str(out, "<");
    add(out, src + a, prefix);
    str(out, name);
    p = z;
    end = n->open_end - 1;
    if (selfclose((XmlNode *) n))
        end--;
    /* The XML index stores each non-namespace attribute's quoted value
       interval. Remove span/repeat attributes including their names. */
    for (i = 0; i < n->na; i++) {
        const XmlAttr *at = &n->a[i];
        if (strcmp(at->name, A("number-columns-spanned")) &&
            strcmp(at->name, A("number-rows-spanned")) &&
            strcmp(at->name, A("number-columns-repeated")))
            continue;
        if (at->start == NO_NODE || at->start <= p || at->end >= end)
            return 0;
        q = at->start - 1;
        if (src[q] != '"' && src[q] != '\'')
            return 0;
        while (q > p && isspace((unsigned char) src[q - 1]))
            q--;
        if (q <= p || src[--q] != '=')
            return 0;
        while (q > p && isspace((unsigned char) src[q - 1]))
            q--;
        while (q > p && !isspace((unsigned char) src[q - 1]))
            q--;
        add(out, src + p, q - p);
        p = at->end + 1;
    }
    add(out, src + p, end - p);
    if (rows > 1 || cols > 1 || (fallback && !xml_attr(n, A("style-name")))) {
        do {
            snprintf(ns, sizeof ns, "oddspan%u", serial++);
        }
        while (strstr(src, ns));
        fmt(out, " xmlns:%s=\"" NS_TABLE "\"", ns);
        if (rows > 1)
            fmt(out, " %s:number-rows-spanned=\"%d\"", ns, rows);
        if (cols > 1)
            fmt(out, " %s:number-columns-spanned=\"%d\"", ns, cols);
        if (fallback && !xml_attr(n, A("style-name"))) {
            fmt(out, " %s:style-name=\"", ns);
            escxml(out, fallback);
            str(out, "\"");
        }
    }
    if (covered && selfclose((XmlNode *) n)) {
        str(out, "/>");
        return 1;
    }
    str(out, ">");
    if (!selfclose((XmlNode *) n))
        range_raw(out, tree, n->open_end, n->close_start);
    if (!covered && n->first == NO_NODE)
        str(out, "<text:p xmlns:text=\"" NS_TXT "\"/>");
    str(out, "</");
    add(out, src + a, prefix);
    str(out, name);
    str(out, ">");
    return 1;
}

/* Merge a rectangular region from its upper-left coordinate, or split
 * the existing anchor under a coordinate (including a covered slot).
 * No text is deleted; the original empty paragraph/style remains inside
 * each converted covered slot, so a subsequent split is reversible. */
int struct_table_span(XmlTree *tree, size_t table, int row, int col,
    int nr, int nc, int split, Buf *out)
{
    TableMap map;
    const TableCell *anchor;
    const TableRow *ar;
    size_t i, j, p = 0;
    int r, c, ok = 0;
    const char *fallback;
    Buf buffer = {0};
    for (i = 0; i < tree->count; i++)
        if (tree->n[i].part == 0 && (xml_attr(&tree->n[i], A("formula")) ||
                xml_attr(&tree->n[i], T("formula"))))
            return fail("Formula references may depend on table geometry");
    if (!table_map_build(tree, table, &map))
        return fail("Table geometry unavailable");
    if (!span_grid(&map) || !only_attrs(&tree->n[table], A("name"), A("style-name"))) {
        err("Merge/split requires an explicit, unprotected rectangular grid");
        goto done;
    }
    anchor = table_map_anchor(&map, row, col, &ar);
    if (!anchor || anchor->covered || anchor->ro || !ar ||
        !span_attrs(&tree->n[anchor->node])) {
        err("Select an editable ordinary table cell");
        goto done;
    }
    if (split) {
        row = ar->row;
        col = anchor->col;
        nr = anchor->rspan;
        nc = anchor->cspan;
        if (nr == 1 && nc == 1) {
            err("Selected cell is not merged");
            goto done;
        }
    } else if (row != ar->row || col != anchor->col || anchor->rspan != 1 ||
        anchor->cspan != 1 || nr < 1 || nc < 1 || (nr == 1 && nc == 1)) {
        err("Select the top-left unmerged cell and a rectangle of at least two cells");
        goto done;
    }
    if (nr > 64 || nc > 64 || row > map.rows - nr + 1 || col > map.cols - nc + 1) {
        err("Rectangle must fit the table (maximum 64 x 64)");
        goto done;
    }
    fallback = xml_attr(&tree->n[anchor->node], A("style-name"));
    for (r = row; r < row + nr; r++) {
        const TableRow *rr = NULL;
        const TableCell *cell = table_map_slot(&map, r, col, &rr);
        if (!cell || !rr || rr->ro || (!split &&
                tree->n[rr->node].parent != tree->n[ar->node].parent)) {
            err("Protected row or header/body boundary");
            goto done;
        }
        for (c = col; c < col + nc;) {
            const XmlNode *n;
            cell = table_map_slot(&map, r, c, NULL);
            if (!cell || cell->col != c || c + cell->repeat > col + nc) {
                err("Repeated or ambiguous cell in rectangle");
                goto done;
            }
            n = &tree->n[cell->node];
            if (!span_attrs(n)) {
                err("Protected cell attributes");
                goto done;
            }
            if (cell != anchor) {
                if (split) {
                    if (!cell->covered || table_map_anchor(&map, r, c, NULL) != anchor ||
                        !empty(tree, cell->node)) {
                        err("Covered cell contains protected or nonempty content");
                        goto done;
                    }
                } else if (cell->covered || cell->ro || cell->rspan != 1 ||
                    cell->cspan != 1 || cell->repeat != 1 || !empty(tree, cell->node)) {
                    err("Merge requires empty, unmerged cells except the top-left");
                    goto done;
                }
            }
            c += cell->repeat;
        }
    }
    /* Walk physical cells in lexical order, preserving every gap and
       every unrelated byte in content.xml. */
    for (i = 0; i < map.nr; i++) {
        const TableRow *rr = &map.row[i];
        if (rr->row < row || rr->row >= row + nr)
            continue;
        for (j = rr->first; j < rr->first + rr->count; j++) {
            const TableCell *cell = &map.cell[j];
            const XmlNode *n = &tree->n[cell->node];
            int repeat;
            if (cell->col < col || cell->col >= col + nc)
                continue;
            range_raw(&buffer, tree, p, n->start);
            repeat = split ? cell->repeat : 1;
            while (repeat--)
                if (!rewrite_cell(tree, n, &buffer, !split && cell != anchor,
                        !split && cell == anchor ? nr : 1,
                        !split && cell == anchor ? nc : 1,
                        split && cell != anchor && selfclose((XmlNode *) n) ? fallback : NULL)) {
                    err("Cannot safely rewrite cell markup");
                    goto done;
                }
            p = n->end;
        }
    }
    range_raw(&buffer, tree, p, tree->len[0]);
    if (buffer.n > MAX_XML || !doc_validate_xml(buffer.s, buffer.n)) {
        err("Merged/split table exceeds XML limits or is invalid");
        goto done;
    }
    *out = buffer;
    buffer.s = NULL;
    ok = 1;
done:
    free(buffer.s);
    table_map_free(&map);
    return ok;
}

/* Inserting/deleting a regular row is safe even if other rows have
 * horizontal merges. Do not change any vertical spanning/repeated grid,
 * formula-dependent table, or ambiguous/malformed geometry. */
static int regular_row_change(XmlTree *tree, size_t table, int op, int row, Buf *out)
{
    TableMap table_map;
    const TableRow *r = NULL;
    size_t i, j;
    Buf buffer = {0};
    int ok = 0;
    if (!table_map_build(tree, table, &table_map))
        return fail("Table geometry unavailable");
    if (!only_attrs(&tree->n[table], A("name"), A("style-name"))) {
        err("Protected table attributes");
        goto done;
    }
    for (i = 0; i < table_map.nr; i++) {
        const TableRow *p = &table_map.row[i];
        int remaining = 0;
        if (p->repeat != 1 || p->cols != table_map.cols || p->ro) {
            err("Repeated, ragged or protected rows cannot be resized");
            goto done;
        }
        if (p->row == row)
            r = p;
        for (j = p->first; j < p->first + p->count; j++) {
            const TableCell *c = &table_map.cell[j];
            if (c->repeat != 1 || c->rspan != 1) {
                err("Repeated cells or vertical spans prevent row changes");
                goto done;
            }
            if (remaining) {
                if (!c->covered) {
                    err("Ambiguous merged geometry");
                    goto done;
                }
                remaining--;
            } else {
                if (c->covered) {
                    err("Orphan covered cell");
                    goto done;
                }
                remaining = c->cspan - 1;
            }
        }
        if (remaining) {
            err("Incomplete merged row");
            goto done;
        }
    }
    if (!r) {
        err("Select a regular row");
        goto done;
    }
    if (!only_attrs(&tree->n[r->node], A("style-name"), A("default-cell-style-name"))) {
        err("Protected row attributes");
        goto done;
    }
    for (j = r->first; j < r->first + r->count; j++) {
        const TableCell *c = &table_map.cell[j];
        if (c->covered || c->cspan != 1 || c->ro) {
            err("Select an unmerged, ordinary text row");
            goto done;
        }
        if (!only_attrs(&tree->n[c->node], A("style-name"), O("value-type"))) {
            err("Protected cell attributes");
            goto done;
        }
    }
    if (op == 'd') {
        if (table_map.rows == 1) {
            err("Cannot delete last row");
            goto done;
        }
        /* No comments, layout hints, or unknown objects are deleted with
           the row: explicitly empty paragraphs only. */
        for (j = tree->n[r->node].first; j != NO_NODE; j = tree->n[j].next)
            if (!tree_is(tree, j, A("table-cell")) || !empty(tree, j)) {
                err("Empty the row before deleting it");
                goto done;
            }
        ok = tree_replace(tree, 0, tree->n[r->node].start, tree->n[r->node].end, NULL, 0, out);
        goto done;
    }
    /* New row inherits the selected row, cell and first paragraph style
       references. No content, IDs, bookmarks or formulas are cloned. */
    {
        const char *s = xml_attr(&tree->n[r->node], A("style-name")), *def = xml_attr(&tree->n[r->node],
            A("default-cell-style-name"));
        str(&buffer, "<table:table-row xmlns:table=\"" NS_TABLE "\" xmlns:office=\"" NS_OFF "\" xmlns:text=\"" NS_TXT "\"");
        if (s) {
            str(&buffer, " table:style-name=\"");
            escxml(&buffer, s);
            str(&buffer, "\"");
        }
        if (def) {
            str(&buffer, " table:default-cell-style-name=\"");
            escxml(&buffer, def);
            str(&buffer, "\"");
        }
        str(&buffer, ">");
        for (j = r->first; j < r->first + r->count; j++) {
            const TableCell *c = &table_map.cell[j];
            size_t p;
            const char *cs = xml_attr(&tree->n[c->node], A("style-name")), *ps = NULL;
            for (p = tree->n[c->node].first; p != NO_NODE; p = tree->n[p].next)
                if (tree_is(tree, p, T("p"))) {
                    ps = xml_attr(&tree->n[p], T("style-name"));
                    break;
                }
            str(&buffer, "<table:table-cell office:value-type=\"string\"");
            if (cs) {
                str(&buffer, " table:style-name=\"");
                escxml(&buffer, cs);
                str(&buffer, "\"");
            }
            str(&buffer, "><text:p");
            if (ps) {
                str(&buffer, " text:style-name=\"");
                escxml(&buffer, ps);
                str(&buffer, "\"");
            }
            str(&buffer, "/></table:table-cell>");
        }
        str(&buffer, "</table:table-row>");
        ok = tree_replace(tree, 0, tree->n[r->node].end, tree->n[r->node].end, buffer.s, buffer.n, out);
    }
done:
    table_map_free(&table_map);
    free(buffer.s);
    return ok;
}

/* Apply a guarded row or column insertion/deletion. */
int struct_table_change(XmlTree *tree, size_t node, int op, int row, int col, Buf *out)
{
    size_t table = tree_ancestor(tree, node, A("table")), i, p = 0;
    int nr, nc, r, decl = 0, ok = 0;
    Buf buffer = {0}, e = {0};
    for (i = 0; i < tree->count; i++)
        if (tree->n[i].part == 0 && (xml_attr(&tree->n[i], A("formula")) || xml_attr(&tree->n[i],
                    T("formula"))))
            return fail("Formula references may depend on table dimensions");
    if (table == NO_NODE)
        return fail("No table at cursor");
    if (op == 'r' || op == 'd')
        return regular_row_change(tree, table, op, row, out);
    if (!struct_table_shape(tree, table, &nr, &nc) || row < 1 || row > nr || col < 1 || col > nc)
        return fail("Column changes require a simple rectangular table");
    if (!only_attrs(&tree->n[table], A("name"), A("style-name")))
        return fail("Protected table attributes");
    if (op != 'c' && op != 'x')
        goto done;
    if (op == 'x' && nc <= 1) {
        err("Cannot delete last column");
        goto done;
    }
    for (i = tree->n[table].first; i != NO_NODE; i = tree->n[i].next)
        if (tree_is(tree, i, A("table-column"))) {
            decl++;
            if (!only_attrs(&tree->n[i], A("style-name"), NULL) || tree->n[i].first != NO_NODE) {
                err("Repeated or complex column declarations protected");
                goto done;
            }
        }
    if (decl && decl != nc) {
        err("Column declaration count mismatch");
        goto done;
    }
    if (op == 'x')
        for (r = 1; r <= nr; r++)
            if (!empty(tree, struct_table_cell(tree, table, r, col))) {
                err("Empty the column before deleting it");
                goto done;
            }
    if (decl) {
        int c = 0;
        for (i = tree->n[table].first; i != NO_NODE; i = tree->n[i].next)
            if (tree_is(tree, i, A("table-column")) && ++c == col) {
                XmlNode *n = &tree->n[i];
                add(&buffer, tree->raw[0], op == 'c' ? n->end : n->start);
                if (op == 'c')
                    str(&buffer, "<table:table-column xmlns:table=\"" NS_TABLE "\"/>");
                p = n->end;
                break;
            }
    }
    for (r = 1; r <= nr; r++) {
        XmlNode *n = &tree->n[struct_table_cell(tree, table, r, col)];
        size_t at = op == 'c' ? n->end : n->start;
        add(&buffer, tree->raw[0] + p, at - p);
        if (op == 'c')
            empty_cell(&buffer);
        p = n->end;
    }
    add(&buffer, tree->raw[0] + p, tree->len[0] - p);
    *out = buffer;
    buffer.s = NULL;
    ok = 1;
done:
    free(buffer.s);
    free(e.s);
    return ok;
}

/* Insert a supported node through the XML inspector. */
int struct_node_insert(XmlTree *tree, size_t node, Buf *out)
{
    const char *p = "<text:p xmlns:text=\"" NS_TXT "\"/>";
    if (!bodypara(tree, node))
        return fail("Insert supported after a body paragraph");
    return tree_replace(tree, 0, tree->n[node].end, tree->n[node].end, p, strlen(p), out);
}

/* Delete a supported node through the XML inspector. */
int struct_node_delete(XmlTree *tree, size_t node, Buf *out)
{
    if (!bodypara(tree, node) || !plain(tree, node))
        return fail("Delete supported for simple body paragraphs only");
    return tree_replace(tree, 0, tree->n[node].start, tree->n[node].end, NULL, 0, out);
}

/* Move a supported node through the XML inspector. */
int struct_node_move(XmlTree *tree, size_t node, int dir, Buf *out)
{
    size_t other = dir < 0 ? tree_prev(tree, node) : tree->n[node].next, a, z;
    Buf buffer = {0};
    int ok;
    if (!bodypara(tree, node) || other == NO_NODE || !bodypara(tree, other) || !plain(tree, node) ||
        !plain(tree,
            other))
        return fail("Move supported between adjacent simple body paragraphs");
    a = dir < 0 ? other : node;
    z = dir < 0 ? node : other;
    if (!tree_whitespace(tree, 0, tree->n[a].end, tree->n[z].start))
        return fail("Protected intervening markup");
    raw(&buffer, tree, z);
    add(&buffer, tree->raw[0] + tree->n[a].end, tree->n[z].start - tree->n[a].end);
    raw(&buffer, tree, a);
    ok = tree_replace(tree, 0, tree->n[a].start, tree->n[z].end, buffer.s, buffer.n, out);
    free(buffer.s);
    return ok;
}

/* Edit a supported XML attribute. */
int struct_attribute(Doc *doc, XmlTree *tree, size_t node, const char *key, const char *value, Buf *out)
{
    XmlNode *n = &tree->n[node];
    int i;
    if (n->kind != XN_ELEMENT || n->part > 1 || n->part < 0 || !xml_attr(n, key))
        return fail("Choose an existing supported attribute");
    if (n->part == 0 && tree_is(tree, node, T("a")) && !strcmp(key, X(NS_XLINK, "href")) && *value)
        return tree_patch_attribute(tree, node, key, value, out);
    if (n->part == 0 && ispara(tree, node) && (n->block >= doc->n || doc->b[n->block].ro))
        return fail("Protected paragraph");
    if (n->part == 0 && ispara(tree, node) && !strcmp(key, T("outline-level")) && tree_is(tree, node, T("h"))) {
        char *e;
        long l = strtol(value, &e, 10);
        if (*e || l < 1 || l > 10)
            return fail("Outline level must be 1-10");
        return tree_patch_attribute(tree, node, key, value, out);
    }
    if (n->part == 0 && ispara(tree, node) && !strcmp(key, T("style-name"))) {
        if (!style_find(doc, value, "paragraph"))
            return fail("Unknown paragraph style");
        return tree_patch_attribute(tree, node, key, value, out);
    }
    if (n->part == 1 && tree_is(tree, node, S("page-layout-properties"))) {
        if (!strcmp(key, S("print-orientation"))) {
            if (strcmp(value, "portrait") && strcmp(value, "landscape"))
                return fail("Use portrait or landscape");
            return tree_patch_attribute(tree, node, key, value, out);
        }
        if (!strcmp(key, X(NS_FO, "page-width")) || !strcmp(key, X(NS_FO, "page-height")) || !strcmp(key,
                X(NS_FO,
                    "margin")) || !strcmp(key, X(NS_FO, "margin-left")) || !strcmp(key, X(NS_FO, "margin-right")) ||
            !strcmp(key,
                X(NS_FO, "margin-top")) || !strcmp(key, X(NS_FO, "margin-bottom"))) {
            char *e;
            double x = strtod(value, &e);
            if (e == value || !(x >= 0 && x < 100000) || ((!strcmp(key, X(NS_FO, "page-width")) || !strcmp(key,
                            X(NS_FO,
                                "page-height"))) && x == 0) || !(strcmp(e, "cm") == 0 || strcmp(e, "mm") == 0 || strcmp(e,
                        "in") == 0 || strcmp(e,
                        "pt") == 0))
                return fail("Use a nonnegative physical length, e.g. 2cm");
            return tree_patch_attribute(tree, node, key, value, out);
        }
    }
    if (n->part == 0 && tree_ancestor(tree, node, O("automatic-styles")) != NO_NODE)
        for (i = 0; i < P_N; i++)
            if (!strcmp(n->name, propdefs[i].element) && !strcmp(key, propdefs[i].key) && i != P_FONT &&
                style_value_valid(i,
                    value))
                return tree_patch_attribute(tree, node, key, value, out);
    return fail("Attribute is preserved but not editable by this version");
}

/* A style definition is eligible only if it is a simple automatic text
 * style in content.xml. Compare its complete lexical XML except the name,
 * including every property (not just the terminal's supported subset).
 * Unknown root attributes or nested property structures are left alone. */
static const XmlNode *canonical_style(XmlTree *tree, const char *name, const XmlAttr **key)
{
    size_t i, j, k;
    const XmlNode *found = NULL;
    for (i = 0; i < tree->count; i++) {
        const XmlNode *node = &tree->n[i];
        const char *s, *family;
        if (node->part != 0 || !tree_is(tree, i, S("style")) || !tree_is(tree, node->parent,
                O("automatic-styles")))
            continue;
        s = xml_attr(node, S("name"));
        family = xml_attr(node, S("family"));
        if (!s || strcmp(s, name) || !family || strcmp(family, "text"))
            continue;
        if (found)
            return NULL;
        /* ambiguous name */
        for (j = 0; j < node->na; j++) {
            if (!strcmp(node->a[j].name, S("name")))
                *key = &node->a[j];
            else if (strcmp(node->a[j].name, S("family")) && strcmp(node->a[j].name, S("parent-style-name")))
                return NULL;
        }
        for (k = node->first; k != NO_NODE; k = tree->n[k].next) {
            if (tree->n[k].kind == XN_TEXT && tree_whitespace(tree, 0, tree->n[k].start, tree->n[k].end))
                continue;
            if (!tree_is(tree, k, S("text-properties")) || tree->n[k].first != NO_NODE)
                return NULL;
        }
        found = node;
    }
    return found;
}

/* Compare tags or definitions with one attribute's value elided. Keeping
 * lexical namespace bindings in the comparison avoids conflating prefixes
 * or unknown extension properties with distinct meanings. */
static int equal_except_value(const char *xml, size_t a, size_t az, const XmlAttr *attribute,
    size_t b, size_t bz, const XmlAttr *bk)
{
    size_t left = attribute->start - a, right = az - attribute->end;
    return left == bk->start - b && right == bz - bk->end &&
        !memcmp(xml + a, xml + b, left) && !memcmp(xml + attribute->end, xml + bk->end, right);
}

/* Only nonempty, text-only spans with one style-name attribute qualify.
 * No links, bookmarks, nested spans, line breaks, IDs, comments, etc.
 * Literal newline recovery in broken ODF producers is boundary-sensitive. */
static int canonical_span(XmlTree *tree, size_t i)
{
    XmlNode *node = &tree->n[i];
    size_t j;
    if (!tree_is(tree, i, T("span")) || node->na != 1 || strcmp(node->a[0].name, T("style-name")) ||
        node->first == NO_NODE || selfclose(node) || !*node->a[0].value)
        return 0;
    for (j = node->first; j != NO_NODE; j = tree->n[j].next) {
        XmlNode *c = &tree->n[j];
        if (c->kind != XN_TEXT || c->truncated || strchr(c->value, '\n') || strchr(c->value, '\r'))
            return 0;
    }
    return 1;
}

/* Test whether two spans have equivalent formatting definitions. */
static int canonical_equal(XmlTree *tree, size_t a, size_t b)
{
    XmlNode *node = &tree->n[a], *y = &tree->n[b];
    const XmlAttr *attribute = NULL, *ky = NULL;
    const XmlNode *sx, *sy;
    const char *xml = tree->raw[0];
    if (!equal_except_value(xml, node->start, node->open_end, &node->a[0], y->start, y->open_end, &y->a[0]))
        return 0;
    if (!strcmp(node->a[0].value, y->a[0].value))
        return 1;
    sx = canonical_style(tree, node->a[0].value, &attribute);
    sy = canonical_style(tree, y->a[0].value, &ky);
    return sx && sy && attribute && ky && sx->parent == sy->parent &&
        equal_except_value(xml, sx->start, sx->end, attribute, sy->start, sy->end, ky);
}

/* Remove adjacent equivalent span boundaries in selected paragraphs,
 * copying every other byte unchanged. Keep style definitions themselves:
 * references elsewhere (including extensions) must remain valid. */
size_t struct_canonicalize(Doc *doc, XmlTree *tree, size_t first, size_t last, Buf *out)
{
    size_t i, j, k, prev = 0, merged = 0;
    const char *xml = tree->raw[0];
    if (tree->limited || doc->tracked)
        return 0;
    for (i = 0; i < tree->count; i++) {
        XmlNode *node = &tree->n[i];
        if (node->part != 0 || node->block == NO_NODE || node->block < first || node->block > last ||
            !ispara(tree, i) || doc->b[node->block].ro)
            continue;
        for (j = node->first; j != NO_NODE; j = k) {
            k = tree->n[j].next;
            if (!canonical_span(tree, j))
                continue;
            while (k != NO_NODE && tree->n[j].end == tree->n[k].start && canonical_span(tree, k) &&
                canonical_equal(tree,
                    j, k)) {
                if (out)
                    add(out, xml + prev, tree->n[j].close_start - prev);
                prev = tree->n[k].open_end;
                merged++;
                j = k;
                k = tree->n[j].next;
            }
        }
    }
    if (merged && out)
        add(out, xml + prev, tree->len[0] - prev);
    return merged;
}
