/* Read-only formatting diagnostics for the live document. Counts are based
 * on current serialized XML, never on historical undo/style allocations. */
#include "oddtext.h"
#define X(ns,tag) ns "|" tag

typedef struct {
    const char *name;
    int referenced;
} StyleRef;

static int compare_refs(const void *a, const void *b)
{
    return strcmp(((const StyleRef *) a)->name, ((const StyleRef *) b)->name);
}

/* Mark every style definition sharing a name. Treat ANY matching XML
 * attribute as a possible reference, not only known ODF attributes. */
static void note_reference(StyleRef *refs, size_t n, const char *name)
{
    size_t a = 0, b = n;
    while (a < b) {
        size_t middle = a + (b - a) / 2;
        if (strcmp(refs[middle].name, name) < 0)
            a = middle + 1;
        else
            b = middle;
    }
    while (a < n && !strcmp(refs[a].name, name))
        refs[a++].referenced = 1;
}

/* Inspect, but never modify, formatting and structure. A style with no
 * matching attributes in these two XML parts is only a review candidate:
 * external resources, settings, extension data or text may still refer to it. */
int doc_diagnostics(Doc *doc, Buf *out)
{
    XmlTree tree;
    StyleRef *refs = NULL;
    size_t i, j, count = 0, cap = 0, named = 0, defaults = 0, ap = 0, ac = 0, other = 0;
    size_t paragraphs = 0, headings = 0, empty = 0, direct = 0, spans = 0, locked = 0, inline_locked = 0;
    size_t unreferenced = 0, unresolved = 0, mergeable = 0;
    int bounded;
    if (!tree_build(doc, &tree, 0)) {
        tree_free(&tree);
        err("Cannot inspect current XML");
        return 0;
    }
    for (i = 0; i < tree.count; i++) {
        XmlNode *node = &tree.n[i];
        const char *name, *family;
        if (node->kind != XN_ELEMENT)
            continue;
        if (node->part == 0 && tree_is(&tree, i, X(NS_TXT, "span")))
            spans++;
        if (tree_is(&tree, node->parent, X(NS_OFF, "styles"))) {
            if (tree_is(&tree, i, X(NS_STY, "default-style")))
                defaults++;
            else if (xml_attr(node, X(NS_STY, "name")))
                named++;
        }
        if (!tree_is(&tree, node->parent, X(NS_OFF, "automatic-styles")))
            continue;
        name = xml_attr(node, X(NS_STY, "name"));
        family = xml_attr(node, X(NS_STY, "family"));
        if (family && !strcmp(family, "paragraph"))
            ap++;
        else if (family && !strcmp(family, "text"))
            ac++;
        else
            other++;
        if (!name || !*name)
            continue;
        if (count == cap) {
            cap = cap ? cap*2 : 64;
            refs = xrealloc(refs, cap * sizeof *refs);
        }
        refs[count].name = name;
        refs[count].referenced = 0;
        count++;
    }
    if (count)
        qsort(refs, count, sizeof *refs, compare_refs);
    for (i = 0; i < tree.count; i++) {
        XmlNode *node = &tree.n[i];
        int definition = tree_is(&tree, node->parent, X(NS_OFF, "automatic-styles")) ||
            tree_is(&tree, node->parent, X(NS_OFF, "styles"));
        for (j = 0; j < node->na; j++) {
            if (definition && !strcmp(node->a[j].name, X(NS_STY, "name")))
                continue;
            note_reference(refs, count, node->a[j].value);
        }
    }
    for (i = 0; i < count; i++)
        if (!refs[i].referenced)
            unreferenced++;
    free(refs);
    for (i = 0; i < doc->n; i++) {
        Block *b = &doc->b[i];
        Style *s;
        if (b->hidden || b->invisible)
            continue;
        if (b->inline_edit)
            inline_locked++;
        else if (b->ro)
            locked++;
        if (!b->heading && strcmp(b->label, "p"))
            continue;
        paragraphs++;
        if (b->heading)
            headings++;
        if (!b->n)
            empty++;
        if (*b->style) {
            s = style_find(doc, b->style, "paragraph");
            if (!s)
                unresolved++;
            else if (s->automatic)
                direct++;
        }
    }
    /* Avoid a quadratic scan of pathological documents on small machines.
     * Diagnostics are explicitly incomplete when the XML index is limited. */
    bounded = tree.limited || tree.count > 30000;
    if (!bounded && !doc->tracked && doc->n)
        mergeable = struct_canonicalize(doc, &tree, 0, doc->n - 1, NULL);
    str(out, "Document formatting diagnostics (read only)\n\n");
    fmt(out, "Paragraphs: %lu (headings: %lu)\n", (unsigned long) paragraphs, (unsigned long) headings);
    fmt(out, "Empty paragraphs: %lu\n", (unsigned long) empty);
    fmt(out, "Paragraphs using automatic styles: %lu\n", (unsigned long) direct);
    fmt(out, "Named styles: %lu\nDefault styles: %lu\n", (unsigned long) named, (unsigned long) defaults);
    fmt(out, "Automatic paragraph styles: %lu\nAutomatic text styles: %lu\nOther automatic styles: %lu\n",
        (unsigned long) ap, (unsigned long) ac, (unsigned long) other);
    fmt(out, "Formatting spans: %lu\n", (unsigned long) spans);
    if (bounded || doc->tracked)
        str(out, "Safely mergeable spans: scan skipped (size/protection)\n");
    else
        fmt(out, "Safely mergeable spans: %lu\n", (unsigned long) mergeable);
    fmt(out, "Auto styles with no matching XML attribute: %lu\n", (unsigned long) unreferenced);
    fmt(out, "Unresolved projected paragraph styles: %lu\n", (unsigned long) unresolved);
    fmt(out, "Protected blocks: %lu (inline-only locks: %lu)\n", (unsigned long) locked,
        (unsigned long) inline_locked);
    str(out, "\nCounts describe the current buffer, not document quality.\n"
        "Style references scanned in content.xml and styles.xml only.\n"
        "No matching attribute does NOT establish a style is unused.\n"
        "Canonicalize (Alt-Z) merges only proven equivalent spans.\n"
        "No formatting or XML has been changed.\n");
    if (tree.limited)
        str(out, "WARNING: XML index limit reached; counts are incomplete.\n");
    tree_free(&tree);
    return 1;
}
