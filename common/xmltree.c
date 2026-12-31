/* XML tree index, source-range patching and diagnostics. */
#include "odf.h"
#include <strings.h>
#include <ctype.h>
#define X(ns,tag) ns "|" tag

/* Compare two strings for exact equality. */
static int same(const char *a, const char *b)
{
    return !strcmp(a, b);
}

/* Look up an attribute by its expanded XML name. */
const char *xml_attr(const XmlNode *node, const char *key)
{
    size_t i;
    for (i = 0; i < node->na; i++)
        if (same(node->a[i].name, key))
            return node->a[i].value;
    return NULL;
}

/* Return a compact display name for a known namespace. */
const char *xml_short(const char *name, Buf *tmp)
{
    const char *p = strrchr(name, '|');
    size_t ns;
    const char *prefix = NULL;
    static const char *pairs[][2] = {
        {NS_OFF, "office"},
        {NS_TXT, "text"},
        {NS_STY, "style"},
        {NS_FO, "fo"},
        {NS_SVG, "svg"},
        {NS_DRAW, "draw"},
        {NS_TABLE, "table"},
        {NS_XLINK, "xlink"},
        {NS_MAN, "manifest"},
        {"http://www.w3.org/XML/1998/namespace", "xml"},
        {"urn:oasis:names:tc:opendocument:xmlns:meta:1.0", "meta"},
        {"http://purl.org/dc/elements/1.1/", "dc"},
        {"urn:oasis:names:tc:opendocument:xmlns:config:1.0", "config"},
        {"urn:oasis:names:tc:opendocument:xmlns:number:1.0", "number"},
        {NULL, NULL}
    };
    int i;
    if (!p)
        return name;
    ns = (size_t)(p - name);
    for (i = 0; pairs[i][0]; i++)
        if (strlen(pairs[i][0]) == ns && !strncmp(name, pairs[i][0], ns)) {
            prefix = pairs[i][1];
            break;
        }
    if (prefix)
        fmt(tmp, "%s:%s", prefix, p + 1);
    else {
        str(tmp, "{");
        add(tmp, name, ns);
        str(tmp, "}");
        str(tmp, p + 1);
    }
    return tmp->s;
}

unsigned long xml_tree_generation = 1;

/* Append a node to the XML index. */
size_t tree_add_node(XmlTree *tree, int kind, int part, size_t parent, const char *name, const char *value)
{
    size_t i = tree->count;
    XmlNode *node;
    if (i >= XML_TREE_LIMIT) {
        tree->limited = 1;
        return NO_NODE;
    }
    ++xml_tree_generation;
    if (i == tree->cap) {
        tree->cap = tree->cap ? tree->cap * 2 : 256;
        tree->n = xrealloc(tree->n, tree->cap * sizeof *tree->n);
    }
    node = &tree->n[tree->count++];
    memset(node, 0, sizeof *node);
    node->kind = kind;
    node->part = part;
    node->name = xs(name);
    node->value = xs(value ? value : "");
    node->parent = parent;
    node->first = node->last = node->next = node->block = NO_NODE;
    if (parent != NO_NODE) {
        XmlNode *p = &tree->n[parent];
        node->depth = p->depth + 1;
        if (p->last != NO_NODE)
            tree->n[p->last].next = i;
        else
            p->first = i;
        p->last = i;
    }
    return i;
}

void tree_free(XmlTree *tree)
{
    size_t i, j;
    ++xml_tree_generation;
    for (i = 0; i < tree->count; i++) {
        XmlNode *node = &tree->n[i];
        free(node->name);
        free(node->value);
        for (j = 0; j < node->na; j++) {
            free(node->a[j].name);
            free(node->a[j].value);
        }
        free(node->a);
    }
    for (i = 0; i < 5; i++)
        free(tree->raw[i]);
    free(tree->n);
    memset(tree, 0, sizeof *tree);
}
