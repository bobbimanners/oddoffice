/* XML tree index, source-range patching and diagnostics. */
#include "oddtext.h"
#include <strings.h>
#include "tabs.h"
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
    static const char *pairs[][2] = {{NS_OFF, "office"}, {NS_TXT, "text"}, {NS_STY, "style"}, {NS_FO, "fo"}, {NS_SVG,
        "svg"}, {NS_DRAW, "draw"}, {NS_TABLE, "table"}, {NS_XLINK, "xlink"}, {NS_MAN, "manifest"}, {"http://www.w3.org/XML/1998/namespace",
            "xml"}, {"urn:oasis:names:tc:opendocument:xmlns:meta:1.0", "meta"}, {"http://purl.org/dc/elements/1.1/", "dc"},
        {"urn:oasis:names:tc:opendocument:xmlns:config:1.0", "config"}, {"urn:oasis:names:tc:opendocument:xmlns:number:1.0",
                                                                            "number"}, {NULL, NULL}};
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

/* Append a node to the XML index. */
size_t tree_add_node(XmlTree *tree, int kind, int part, size_t parent, const char *name, const char *value)
{
    size_t i = tree->count;
    XmlNode *node;
    if (i >= XML_TREE_LIMIT) {
        tree->limited = 1;
        return NO_NODE;
    }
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

/* Check whether a node has a recognized XML name. */
static int known(const char *s)
{
    return same(s, "content.xml") || same(s, "styles.xml") || same(s, "meta.xml") || same(s, "settings.xml") || same(s,
            "META-INF/manifest.xml");
}

/* Build an index of the current ODF package's XML parts. */
int tree_build(Doc *doc, XmlTree *tree, int all)
{
    const char *names[] = {"content.xml", "styles.xml", "META-INF/manifest.xml", "meta.xml", "settings.xml"};
    int i, ok = 1;
    size_t j, b = 0;
    Buf list = {0};
    memset(tree, 0, sizeof *tree);
    for (i = 0; i < (all ? 5 : 2); i++) {
        Buf xml = {0};
        if (package_member(doc, names[i], &xml)) {
            if (!tree_parse(tree, i, names[i], xml.s, xml.n))
                ok = 0;
        } else if (i < 2)
            ok = 0;
        free(xml.s);
    }
    /* Each leaf projection records its exact output offset while assembling
       XML. This maps nested paragraphs and opaque subtrees without guessing. */
    for (j = 0; j < tree->count; j++) {
        XmlNode *node = &tree->n[j];
        if (node->part != 0 || node->kind != XN_ELEMENT)
            continue;
        while (b < doc->n && (doc->b[b].hidden || doc->b[b].out_start < node->start))
            b++;
        if (b < doc->n && doc->b[b].out_start == node->start)
            node->block = b++;
    }
    if (all && package_list(doc, &list)) {
        size_t root = tree_add_node(tree, XN_PART, -1, NO_NODE, "Other package members", "");
        char *p = list.s;
        while (p && *p) {
            char *e = strchr(p, '\n');
            if (e)
                *e = 0;
            if (!known(p))
                tree_add_node(tree, XN_FILE, -1, root, p, "");
            p = e ? e + 1 : NULL;
        }
        free(list.s);
    }
    return ok;
}

/* Release all allocations owned by an XML tree. */
void tree_free(XmlTree *tree)
{
    size_t i, j;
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

/* Determine the display category of an XML node. */
static void shown(Buf *buffer, const char *s, size_t max)
{
    size_t i = 0;
    while (*s && i < max) {
        unsigned char c = (unsigned char)*s++;
        if (c == '\n')
            str(buffer, "\\n");
        else if (c == '\r')
            str(buffer, "\\r");
        else if (c == '\t')
            str(buffer, "\\t");
        else if (c < 32 || c == 127)
            str(buffer, "?");
        else
            add(buffer, (const char *)&c, 1);
        i++;
    }
    if (*s)
        str(buffer, "...");
}

/* Format a readable label for a node in the structure inspector. */
void tree_label(const XmlNode *node, Buf *out, int full)
{
    Buf tmp = {0};
    size_t i;
    const char *s = xml_short(node->name, &tmp);
    str(out, s);
    free(tmp.s);
    if (node->kind == XN_ELEMENT) {
        for (i = 0; i < node->na; i++) {
            const char *key = node->a[i].name;
            if (!full && !(same(key, X(NS_STY, "name")) || same(key, X(NS_STY, "family")) || same(key, X(NS_TXT, "style-name"))
                        || same(key, X(NS_TXT, "outline-level")) || same(key, X(NS_MAN, "full-path")) || same(key, X(NS_XLINK, "href"))
                        || same(key, X(NS_TABLE, "name"))))
                continue;
            memset(&tmp, 0, sizeof tmp);
            str(out, " ");
            str(out, xml_short(key, &tmp));
            str(out, "=\"");
            shown(out, node->a[i].value, full ? 4096 : 100);
            str(out, "\"");
            free(tmp.s);
        }
    }
    else if (*node->value) {
        str(out, " ");
        shown(out, node->value, full ? 4096 : 110);
    }
}

/* Print the XML tree for command-line inspection. */
void tree_print(const XmlTree *tree, FILE *stream)
{
    size_t i, j;
    for (i = 0; i < tree->count; i++) {
        Buf buffer = {0};
        for (j = 0; j < tree->n[i].depth; j++)
            fputs("  ", stream);
        tree_label(&tree->n[i], &buffer, 1);
        fprintf(stream, "%s\n", buffer.s ? buffer.s : "");
        free(buffer.s);
    }
}

/* Byte-range patching for automatic style copies. No unsupported children
 * are reconstructed. Namespaces for newly inserted attributes are local. */
static void value_escape(Buf *buffer, const char *s)
{
    for (; * s; s++)
        if (*s == '\'')
            str(buffer, "&apos;");
        else {
            char c[2] = { * s, 0};
            escxml(buffer, c);
        }
}

/* Locate an attribute index in an XML node. */
static size_t attridx(const XmlNode *node, const char *key)
{
    size_t i;
    for (i = 0; i < node->na; i++)
        if (same(node->a[i].name, key))
            return i;
    return NO_NODE;
}

/* Construct an XML attribute replacement. */
static int patchattr(Buf *out, const char *src, const XmlNode *node, const char *key, const char *value)
{
    size_t a = attridx(node, key), at = node->open_end - 1;
    const char *local = strrchr(key, '|');
    char prefix[32];
    unsigned k = 0;
    if (a != NO_NODE) {
        if (node->a[a].start == NO_NODE)
            return 0;
        add(out, src + node->start, node->a[a].start - node->start);
        value_escape(out, value);
        add(out, src + node->a[a].end, node->open_end - node->a[a].end);
        return 1;
    }
    if (!local)
        return 0;
    if (src[at - 1] == '/')
        at--;
    if(!strcmp(key,NS_XML "|id")) {
        add(out,src+node->start,at-node->start);
        str(out," xml:id=\"");value_escape(out,value);str(out,"\"");
        add(out,src+at,node->open_end-at);
        return 1;
    }
    do {
        snprintf(prefix, sizeof prefix, "rwattr%u", k++);
    } while (strstr(src + node->start, prefix) && k < 10000);
    /* avoid collisions; src is NUL terminated */
    add(out, src + node->start, at - node->start);
    fmt(out, " xmlns:%s=\"", prefix);
    add(out, key, (size_t)(local - key));
    fmt(out, "\" %s:%s=\"", prefix, local + 1);
    value_escape(out, value);
    str(out, "\"");
    add(out, src + at, node->open_end - at);
    return 1;
}

/* Find the XML node associated with a projected block. */
size_t tree_block_node(XmlTree *tree, size_t block)
{
    size_t i;
    for (i = 0; i < tree->count; i++)
        if (tree->n[i].part == 0 && tree->n[i].block == block)
            return i;
    return NO_NODE;
}

/* Test whether a node has the supplied expanded name. */
int tree_is(XmlTree *tree, size_t node, const char *name)
{
    return node != NO_NODE && node < tree->count && tree->n[node].kind == XN_ELEMENT && same(tree->n[node].name,
            name);
}

/* Find an ancestor matching the supplied expanded name. */
size_t tree_ancestor(XmlTree *tree, size_t node, const char *name)
{
    while (node != NO_NODE) {
        if (tree_is(tree, node, name))
            return node;
        node = tree->n[node].parent;
    }
    return NO_NODE;
}

/* Find the preceding sibling in the XML index. */
size_t tree_prev(XmlTree *tree, size_t node)
{
    size_t i, prev = NO_NODE;
    if (node == NO_NODE || tree->n[node].parent == NO_NODE)
        return NO_NODE;
    for (i = tree->n[tree->n[node].parent].first; i != NO_NODE && i != node; i = tree->n[i].next)
        prev = i;
    return prev;
}

/* Check whether a source range contains only XML whitespace. */
int tree_whitespace(XmlTree *t, int part, size_t a, size_t z)
{
    size_t i;
    if (part < 0 || part >= 5 || a > z || z > t->len[part])
        return 0;
    for (i = a; i < z; i++)
        if (!isspace((unsigned char) t->raw[part][i]))
            return 0;
    return 1;
}

/* Construct a new XML part by replacing an exact source byte range. */
int tree_replace(XmlTree *tree, int part, size_t a, size_t z, const char *data, size_t len, Buf *out)
{
    if (part < 0 || part >= 5 || !tree->raw[part] || a > z || z > tree->len[part] || len > MAX_XML || tree->len[part] - (z - a) + len > MAX_XML) {
        err("Invalid or oversized structural edit");
        return 0;
    }
    add(out, tree->raw[part], a);
    if (len)
        add(out, data, len);
    add(out, tree->raw[part] + z, tree->len[part] - z);
    return 1;
}

static int reset_attr(Buf *,const char *,const XmlNode *,const char *);

/* Patch an attribute within the original XML source. */
int tree_patch_attribute(XmlTree *tree, size_t node, const char *key, const char *value, Buf *out)
{
    Buf tag = {0};
    XmlNode *n;
    int ok;
    if (node >= tree->count || tree->n[node].kind != XN_ELEMENT)
        return 0;
    n = &tree->n[node];
    if (!(value?patchattr(&tag, tree->raw[n->part], n, key, value):reset_attr(&tag,tree->raw[n->part],n,key))) {
        free(tag.s);
        err("Cannot patch attribute safely");
        return 0;
    }
    ok = tree_replace(tree, n->part, n->start, n->open_end, tag.s, tag.n, out);
    free(tag.s);
    return ok;
}

/* Construct a new style property element. */
static void newprop(Buf *out, const char *elem, const char *key, const char *value)
{
    Buf buffer = {0}, b = {0};
    const char *e = xml_short(elem, &buffer), *k = xml_short(key, &b);
    if (!strcmp(key, TAB_KEY)) {
        fmt(out, "<%s xmlns:style=\"" NS_STY "\">", e);
        tabs_emit(out, value);
        fmt(out, "</%s>", e);
        free(buffer.s);
        free(b.s);
        return;
    }
    fmt(out, "<%s xmlns:style=\"" NS_STY "\" xmlns:fo=\"" NS_FO "\"", e);
    if (!strncmp(key, NS_TABLE "|", sizeof(NS_TABLE)))
        str(out, " xmlns:table=\"" NS_TABLE "\"");
    fmt(out, " %s=\"", k);
    value_escape(out, value);
    str(out, "\"/>");
    free(buffer.s);
    free(b.s);
}

/* Patch just the tab-set child of an existing paragraph property node.
 * Refuse complex/ambiguous tab sets rather than erasing unrecognised XML. */
static int tab_fragment(XmlTree *tree, size_t node, const char *value, Buf *out)
{
    XmlNode *p = &tree->n[node];
    const char *src = tree->raw[p->part];
    size_t k, existing = NO_NODE;
    for (k = p->first; k != NO_NODE; k = tree->n[k].next) {
        if (tree_is(tree, k, TAB_KEY)) {
            Buf spec = {0};
            int valid = tabs_read(tree, k, &spec);
            free(spec.s);
            if (!valid || existing != NO_NODE)
                return 0;
            existing = k;
        }
    }
    if (p->close_start < p->open_end) {
        size_t a = p->start + 1, z = a;
        while (src[z] && !isspace((unsigned char)src[z]) && src[z] != '/' && src[z] != '>')
            z++;
        if (p->open_end < 2 || src[p->open_end - 2] != '/')
            return 0;
        add(out, src + p->start, p->open_end - p->start - 2);
        str(out, ">");
        if (!tabs_emit(out, value)) return 0;
        str(out, "</");
        add(out, src + a, z-a);
        str(out, ">");
    } else {
        size_t a = existing == NO_NODE ? p->open_end : tree->n[existing].start;
        size_t z = existing == NO_NODE ? a : tree->n[existing].end;
        add(out, src + p->start, a-p->start);
        if (!tabs_emit(out, value)) return 0;
        add(out, src + z, p->end-z);
    }
    return 1;
}

/* For direct table-width and whole-cell border edits, remove competing
 * local properties rather than leaving a newer value shadowed by an older
 * relative width or side-specific border. Other lexical attributes stay. */
static int table_prop_patch(Buf *out, const char *src, const XmlNode *node,
        const char *key, const char *value)
{
    size_t base=out->n, old=node->open_end-node->start, i;
    size_t updated=attridx(node,key);
    long delta;
    if (!patchattr(out,src,node,key,value)) return 0;
    delta=(long)(out->n-base)-(long)old;
    for (i=node->na;i--;) {
        const XmlAttr *a=&node->a[i];
        int drop=(!strcmp(key,X(NS_STY,"column-width")) && !strcmp(a->name,X(NS_STY,"rel-column-width"))) ||
            (!strcmp(key,X(NS_STY,"width")) && !strcmp(a->name,X(NS_STY,"rel-width"))) ||
            (!strcmp(key,X(NS_STY,"rel-width")) && !strcmp(a->name,X(NS_STY,"width"))) ||
            (!strcmp(key,X(NS_FO,"border")) &&
            (!strcmp(a->name,X(NS_FO,"border-left")) || !strcmp(a->name,X(NS_FO,"border-right")) ||
             !strcmp(a->name,X(NS_FO,"border-top")) || !strcmp(a->name,X(NS_FO,"border-bottom")))) ||
            (!strcmp(key,X(NS_FO,"padding")) &&
            (!strcmp(a->name,X(NS_FO,"padding-left")) || !strcmp(a->name,X(NS_FO,"padding-right")) ||
             !strcmp(a->name,X(NS_FO,"padding-top")) || !strcmp(a->name,X(NS_FO,"padding-bottom"))));
        size_t q, start, end;
        long shift=0;
        if (!drop) continue;
        if (a->start==NO_NODE || a->start<=node->start || a->end>=node->open_end)
            return 0;
        q=a->start-1;
        if (src[q]!='"' && src[q]!='\'') return 0;
        while(q>node->start && isspace((unsigned char)src[q-1])) q--;
        if (q<=node->start || src[--q]!='=') return 0;
        while(q>node->start && isspace((unsigned char)src[q-1])) q--;
        while(q>node->start && !isspace((unsigned char)src[q-1])) q--;
        if (updated!=NO_NODE && node->a[updated].start<a->start) shift=delta;
        start=base+q-node->start+shift;
        end=base+a->end+1-node->start+shift;
        if (end>out->n || start>end) return 0;
        memmove(out->s+start,out->s+end,out->n-end+1);
        out->n-=end-start;
    }
    return 1;
}

/* Locate and remove only the selected lexical attribute(s). Font family
 * has two ODF encodings; removing just one would expose the other. */
static int reset_attr(Buf *out,const char *src,const XmlNode *node,const char *key)
{
    size_t i,at=node->start;
    for(i=0;i<node->na;i++) {
        const XmlAttr *a=&node->a[i];
        size_t q;
        if(strcmp(a->name,key) &&
                (strcmp(key,X(NS_STY,"font-name")) || strcmp(a->name,X(NS_FO,"font-family"))))
            continue;
        if(a->start==NO_NODE||a->start<=node->start||a->end>=node->open_end) return 0;
        q=a->start-1;
        if(src[q]!='"' && src[q]!='\'') return 0;
        while(q>node->start&&isspace((unsigned char)src[q-1])) q--;
        if(q<=node->start||src[--q]!='=') return 0;
        while(q>node->start&&isspace((unsigned char)src[q-1])) q--;
        while(q>node->start&&!isspace((unsigned char)src[q-1])) q--;
        if(q<at||a->end+1>node->open_end) return 0;
        add(out,src+at,q-at);
        at=a->end+1;
    }
    add(out,src+at,node->open_end-at);
    return 1;
}

/* Clone or edit a style with one property physically absent, not set to a
 * guessed default. Unknown attributes/children remain exactly as supplied. */
static int reset_style_fragment(XmlTree *tree,size_t i,const char *newname,
        const char *elem,const char *key,Buf *out)
{
    XmlNode *node=&tree->n[i],*p;
    const char *src=tree->raw[node->part];
    size_t k,j=NO_NODE,tab=NO_NODE;
    for(k=node->first;k!=NO_NODE;k=tree->n[k].next)
        if(tree_is(tree,k,elem)) {
            if(j!=NO_NODE) return 0;
            j=k;
        }
    if(newname) {
        if(!patchattr(out,src,node,X(NS_STY,"name"),newname)) return 0;
    } else add(out,src+node->start,node->open_end-node->start);
    if(j==NO_NODE) {
        add(out,src+node->open_end,node->end-node->open_end);
        return 1;
    }
    p=&tree->n[j];
    if(!strcmp(key,TAB_KEY)) {
        /* Do not silently destroy an unrecognised imported tab set. */
        for(k=p->first;k!=NO_NODE;k=tree->n[k].next) if(tree_is(tree,k,TAB_KEY)) {
            Buf spec={0};
            int valid=tabs_read(tree,k,&spec);
            free(spec.s);
            if(!valid||tab!=NO_NODE) return 0;
            tab=k;
        }
        if(tab!=NO_NODE) {
            add(out,src+node->open_end,tree->n[tab].start-node->open_end);
            add(out,src+tree->n[tab].end,node->end-tree->n[tab].end);
            return 1;
        }
        add(out,src+node->open_end,node->end-node->open_end);
    } else {
        add(out,src+node->open_end,p->start-node->open_end);
        if(!reset_attr(out,src,p,key)) return 0;
        add(out,src+p->open_end,node->end-p->open_end);
    }
    return 1;
}

/* Reuse the same lexical edit for style copies and shared named styles. */
static int style_fragment(XmlTree *tree, size_t i, const char *newname, const char *elem, const char *key,
        const char *value, Buf *out)
{
    XmlNode *node = &tree->n[i];
    const char *src = tree->raw[node->part];
    size_t j = NO_NODE, k;
    if(!value) return reset_style_fragment(tree,i,newname,elem,key,out);
    for (k = node->first; k != NO_NODE; k = tree->n[k].next)
        if (same(tree->n[k].name, elem)) {
            j = k;
            break;
        }
    if (newname) {
        if (!patchattr(out, src, node, X(NS_STY, "name"), newname))
            return 0;
    }
    else
        add(out, src + node->start, node->open_end - node->start);
    if (j != NO_NODE) {
        XmlNode *p = &tree->n[j];
        add(out, src + node->open_end, p->start - node->open_end);
        if (!strcmp(key, TAB_KEY)) {
            if (!tab_fragment(tree, j, value, out))
                return 0;
            add(out, src + p->end, node->end - p->end);
        } else {
            if (!table_prop_patch(out, src, p, key, value))
                return 0;
            add(out, src + p->open_end, node->end - p->open_end);
        }
    }
    else if (node->close_start < node->open_end) {
        size_t start = node->start + 1, z = start;
        while (src[z] && !isspace((unsigned char) src[z]) && src[z] != '/' && src[z] != '>')
            z++;
        if (out->n < 2 || out->s[out->n - 2] != '/')
            return 0;
        out->n -= 2;
        out->s[out->n] = 0;
        str(out, ">");
        newprop(out, elem, key, value);
        str(out, "</");
        add(out, src + start, z - start);
        str(out, ">");
    }
    else {
        add(out, src + node->open_end, node->close_start - node->open_end);
        newprop(out, elem, key, value);
        add(out, src + node->close_start, node->end - node->close_start);
    }
    return 1;
}

/* Only simple local automatic definitions qualify for reuse. Unknown
 * attributes or children may carry identity or application-specific meaning. */
static int simple_auto_style(XmlTree *tree, size_t index)
{
    XmlNode *node = &tree->n[index];
    size_t i, j;
    const char *family = xml_attr(node, X(NS_STY, "family"));
    if (node->part != 0 || !tree_is(tree, index, X(NS_STY, "style")) ||
            !tree_is(tree, node->parent, X(NS_OFF, "automatic-styles")) || !family ||
            (strcmp(family,"paragraph") && strcmp(family,"text")))
        return 0;
    for (i=0; i<node->na; i++)
        if (strcmp(node->a[i].name, X(NS_STY,"name")) &&
            strcmp(node->a[i].name, X(NS_STY,"family")) &&
            strcmp(node->a[i].name, X(NS_STY,"parent-style-name"))) return 0;
    for (i=node->first; i!=NO_NODE; i=tree->n[i].next) {
        XmlNode *child = &tree->n[i];
        if (child->kind == XN_TEXT && tree_whitespace(tree, 0, child->start, child->end)) continue;
        if ((!tree_is(tree,i,X(NS_STY,"paragraph-properties")) &&
             !tree_is(tree,i,X(NS_STY,"text-properties"))) || child->first != NO_NODE) return 0;
        for (j=0; j<child->na; j++)
            if (strncmp(child->a[j].name, NS_STY "|", sizeof(NS_STY)) &&
                strncmp(child->a[j].name, NS_FO "|", sizeof(NS_FO))) return 0;
    }
    return 1;
}

/* Clone an automatic style, reusing an existing safe Oddtext definition
 * if its complete lexical subtree differs only in the style name. */
int tree_clone_style(Doc *doc, const char *old, const char *style_family, const char *newname, const char *elem, const char *key, const char *value,
        Buf *out, char **reuse)
{
    XmlTree tree;
    size_t i, j, found = NO_NODE;
    int ok = 0;
    *reuse = NULL;
    memset(&tree, 0, sizeof tree);
    if (!tree_build(doc, &tree, 0) || tree.limited)
        goto done;
    for (i = 0; i < tree.count; i++) {
        XmlNode *node = &tree.n[i];
        const char *name = xml_attr(node, X(NS_STY, "name"));
        const char *family = xml_attr(node, X(NS_STY,"family"));
        if (node->part == 0 && same(node->name, X(NS_STY, "style")) && name && same(name, old) && family &&
                same(family,style_family) && node->parent != NO_NODE &&
                same(tree.n[node->parent].name, X(NS_OFF, "automatic-styles"))) {
            if (found != NO_NODE) goto done;
            found = i;
        }
    }
    i = found;
    if (i != NO_NODE) {
        ok = style_fragment(&tree, i, newname, elem, key, value, out);
        if (ok && !tree.limited && simple_auto_style(&tree, i)) {
            for (j=0; j<tree.count; j++) {
                XmlNode *node = &tree.n[j];
                const char *name, *family;
                Buf renamed = {0};
                if (node->parent != tree.n[i].parent || !simple_auto_style(&tree,j)) continue;
                name = xml_attr(node,X(NS_STY,"name"));
                family = xml_attr(node,X(NS_STY,"family"));
                if (!name || (strcmp(name,old) && strncmp(name,"Oddtext_",8)) ||
                    strcmp(family,xml_attr(&tree.n[i],X(NS_STY,"family")))) continue;
                if (patchattr(&renamed,tree.raw[0],node,X(NS_STY,"name"),newname)) {
                    add(&renamed,tree.raw[0]+node->open_end,node->end-node->open_end);
                    if (renamed.n == out->n && !memcmp(renamed.s,out->s,out->n)) {
                        /* Reject ambiguous names, even in malformed imports. */
                        size_t k; int duplicates=0;
                        for (k=0; k<tree.count; k++) {
                            const char *n, *f;
                            if (tree.n[k].part != 0 || !tree_is(&tree,k,X(NS_STY,"style"))) continue;
                            n=xml_attr(&tree.n[k],X(NS_STY,"name"));
                            f=xml_attr(&tree.n[k],X(NS_STY,"family"));
                            if (n && f && same(n,name) && same(f,family)) duplicates++;
                        }
                        if (duplicates == 1) *reuse = xs(name);
                    }
                }
                free(renamed.s);
                if (*reuse) break;
            }
        }
    }
done:
    tree_free(&tree);
    if (!ok) {
        free(out->s);
        memset(out, 0, sizeof *out);
        err("Cannot safely clone automatic style");
    }
    return ok;
}

/* Apply a table-family property to only the selected table, row or cell.
 * Clone a local automatic style (including unfamiliar XML) or create
 * a fresh automatic definition. Never change a shared original style. */
int tree_set_table_style(Doc *doc, XmlTree *tree, size_t node,
        const char *family, const char *elem, const char *key,
        const char *value, Buf *out)
{
    const char *old, *name;
    char unique[80], *reuse=NULL;
    Style *st;
    Buf style={0}, patched={0}, inserted={0};
    size_t i, group=NO_NODE, body=NO_NODE, a,z;
    int ok=0;
    if (tree->limited || node>=tree->count || tree->n[node].part!=0) {
        err("Table style index unavailable");
        return 0;
    }
    old=xml_attr(&tree->n[node],X(NS_TABLE,"style-name"));
    do {
        snprintf(unique,sizeof unique,"Oddtext_TableStyle_%u",++doc->serial);
    } while (strstr(tree->raw[0],unique) ||
            (tree->raw[1] && strstr(tree->raw[1],unique)));
    name=unique;
    if (old && *old) {
        st=style_find(doc,old,family);
        if (!st || !st->automatic || st->part!=0) {
            err("Only local automatic table styles can be safely edited");
            goto done;
        }
        if (!tree_clone_style(doc,old,family,unique,elem,key,value,&style,&reuse))
            goto done;
        if (reuse) name=reuse;
    } else {
        fmt(&style,"<style:style xmlns:style=\"" NS_STY "\" xmlns:fo=\"" NS_FO
                "\" xmlns:table=\"" NS_TABLE "\" style:name=\"%s\" style:family=\"%s\">",unique,family);
        newprop(&style,elem,key,value);
        str(&style,"</style:style>");
    }
    if (!tree_patch_attribute(tree,node,X(NS_TABLE,"style-name"),name,&patched))
        goto done;
    if (reuse) {
        *out=patched;
        patched.s=NULL;
        ok=1;
        goto done;
    }
    for (i=0;i<tree->count;i++) {
        if (tree->n[i].part!=0 || !tree_is(tree,tree->n[i].parent,X(NS_OFF,"document-content")))
            continue;
        if (tree_is(tree,i,X(NS_OFF,"automatic-styles"))) group=i;
        if (tree_is(tree,i,X(NS_OFF,"body"))) body=i;
    }
    if (body==NO_NODE) {err("No document body"); goto done;}
    if (group==NO_NODE || tree->n[group].close_start<tree->n[group].open_end) {
        a=group==NO_NODE ? tree->n[body].start : tree->n[group].start;
        z=group==NO_NODE ? a : tree->n[group].end;
        if (group!=NO_NODE && tree->n[group].na) {
            err("Protected automatic-styles container");
            goto done;
        }
        str(&inserted,"<office:automatic-styles xmlns:office=\"" NS_OFF "\">");
        str(&inserted,style.s);
        str(&inserted,"</office:automatic-styles>");
    } else {
        a=z=tree->n[group].close_start;
        str(&inserted,style.s);
    }
    if (z>tree->n[node].start || patched.n+inserted.n-(z-a)>MAX_XML) {
        err("Invalid table style insertion");goto done;
    }
    add(out,patched.s,a);
    str(out,inserted.s);
    add(out,patched.s+z,patched.n-z);
    ok=1;
done:
    free(style.s);free(patched.s);free(inserted.s);free(reuse);
    return ok;
}

/* Patch the XML for an existing shared style. */
int tree_edit_named(Doc *doc, const char *name, const char *family, const char *elem, const char *key, const char *value,
        Buf *out)
{
    XmlTree tree;
    size_t i, len, group = NO_NODE, found=NO_NODE;
    const char *src = style_xml(doc, &len);
    int ok = 0;
    memset(&tree, 0, sizeof tree);
    if (!tree_parse(&tree, 1, "styles.xml", src, len) || tree.limited)
        goto done;
    for (i = 0; i < tree.count; i++) {
        XmlNode *node = &tree.n[i];
        const char *nn = xml_attr(node, X(NS_STY, "name")), *ff = xml_attr(node, X(NS_STY, "family"));
        if (tree_is(&tree, i, X(NS_OFF, "styles")))
            group = i;
        if (ff && same(ff, family) && node->parent != NO_NODE && tree_is(&tree, node->parent, X(NS_OFF, "styles")) &&
                ((*name && tree_is(&tree, i, X(NS_STY, "style")) && nn && same(nn, name)) || (!*name && tree_is(&tree, i, X(NS_STY,
                            "default-style")))))
            { if(found!=NO_NODE) goto done; found=i; }
    }
    i=found;
    if (i != NO_NODE) {
        XmlNode *n = &tree.n[i];
        Buf part = {0};
        if (style_fragment(&tree, i, NULL, elem, key, value, &part)) {
            add(out, src, n->start);
            str(out, part.s);
            add(out, src + n->end, len - n->end);
            ok = 1;
        }
        free(part.s);
    }
    else if (value && !*name && same(family, "paragraph") && group != NO_NODE) {
        XmlNode *n = &tree.n[group];
        Buf part = {0};
        str(&part, "<style:default-style xmlns:style=\"" NS_STY "\" style:family=\"paragraph\">");
        newprop(&part, elem, key, value);
        str(&part, "</style:default-style>");
        if (n->close_start < n->open_end) {
            size_t a = n->start + 1, z = a;
            while (src[z] && !isspace((unsigned char) src[z]) && src[z] != '/' && src[z] != '>')
                z++;
            add(out, src, n->close_start);
            str(out, ">");
            str(out, part.s);
            str(out, "</");
            add(out, src + a, z - a);
            str(out, ">");
            add(out, src + n->end, len - n->end);
            ok = 1;
        } else
            ok = tree_replace(&tree, 1, n->open_end, n->open_end, part.s, part.n, out);
        free(part.s);
    }
done:
    tree_free(&tree);
    if (!ok)
        err("Cannot safely edit shared style in styles.xml");
    return ok;
}

/* Match possible style-name references, including extension attributes
 * and space-separated text:class-names. Conservative on unknown markup. */
static int style_reference(const char *value,const char *name)
{
    size_t n=strlen(name);
    const char *p=value;
    if(!strcmp(value,name)) return 1;
    while(*p) {
        const char *q;
        while(*p&&isspace((unsigned char)*p)) p++;
        q=p;
        while(*q&&!isspace((unsigned char)*q)) q++;
        if((size_t)(q-p)==n&&!memcmp(p,name,n)) return 1;
        p=q;
    }
    return 0;
}

/* Inspect additional XML/RDF members too (Writer commonly adds
 * manifest.rdf). A parse failure or possible reference blocks deletion. */
static int extra_style_reference(Doc *doc,const char *member,const char *name)
{
    XmlTree tree={0};
    Buf xml={0};
    size_t i,j;
    int blocked=1;
    if(!package_member(doc,member,&xml)||!tree_parse(&tree,0,member,xml.s,xml.n)||tree.limited)
        goto done;
    for(i=0;i<tree.count;i++) {
        XmlNode *n=&tree.n[i];
        if(n->truncated||((n->kind==XN_TEXT||n->kind==XN_PI)&&style_reference(n->value,name))) goto done;
        for(j=0;j<n->na;j++) if(style_reference(n->a[j].value,name)) goto done;
    }
    blocked=0;
done:
    tree_free(&tree);free(xml.s);
    return blocked;
}

/* A rename is a display-name change, deliberately not a new XML identity.
 * Deletion is only allowed when the complete known package has no possible
 * references to the internal name. Additional XML parts must be readable. */
int tree_manage_named(Doc *doc,const char *name,const char *family,const char *label,Buf *out)
{
    XmlTree tree={0};
    size_t i,j,found=NO_NODE;
    Buf members={0};
    int ok=0;
    if(!*name||!tree_build(doc,&tree,label?0:1)||tree.limited) {
        err("Cannot safely inspect document styles");
        goto done;
    }
    for(i=0;i<tree.count;i++) {
        XmlNode *n=&tree.n[i];
        const char *nn,*ff;
        if(n->part!=1||!tree_is(&tree,i,X(NS_STY,"style"))||
                !tree_is(&tree,n->parent,X(NS_OFF,"styles"))) continue;
        nn=xml_attr(n,X(NS_STY,"name"));
        ff=xml_attr(n,X(NS_STY,"family"));
        if(nn&&ff&&!strcmp(nn,name)&&!strcmp(ff,family)) {
            if(found!=NO_NODE) {err("Ambiguous named style");goto done;}
            found=i;
        }
    }
    if(found==NO_NODE) {err("Named style not found");goto done;}
    if(label) {
        ok=tree_patch_attribute(&tree,found,X(NS_STY,"display-name"),label,out);
        goto done;
    }
    if(!doc->plain) {
        /* tree_build() is also used for a best-effort browser. Deletion
         * is stricter: ensure the package list and listed XML were read. */
        char *p,*e;
        const char *const mainparts[]={"content.xml","styles.xml","META-INF/manifest.xml","meta.xml","settings.xml"};
        if(!package_list(doc,&members)) {err("Cannot read package member list");goto done;}
        for(p=members.s;p&&*p;p=e?e+1:NULL) {
            size_t len;
            e=strchr(p,'\n');if(e)*e=0;
            for(j=0;j<5;j++) if(!strcmp(p,mainparts[j])) break;
            if(j<5) {
                if(!tree.raw[j]) {err("Could not inspect package XML");goto done;}
                continue;
            }
            len=strlen(p);
            if(len>=4&&(!strcasecmp(p+len-4,".xml")||!strcasecmp(p+len-4,".rdf"))&&
                    extra_style_reference(doc,p,name)) {
                err("Possible style reference or unreadable additional XML; deletion refused");
                goto done;
            }
        }
    }
    for(i=0;i<tree.count;i++) {
        XmlNode *n=&tree.n[i];
        size_t k=i;
        while(k!=NO_NODE&&k!=found) k=tree.n[k].parent;
        if(k==found) continue;
        for(j=0;j<n->na;j++)
            if(style_reference(n->a[j].value,name)) {
                err("Style is in use or referenced; deletion refused");
                goto done;
            }
        if((n->kind==XN_TEXT||n->kind==XN_PI)&&n->part>=2&&(n->truncated||style_reference(n->value,name))) {
            err("Possible style reference in package metadata; deletion refused");
            goto done;
        }
    }
    ok=tree_replace(&tree,1,tree.n[found].start,tree.n[found].end,NULL,0,out);
done:
    tree_free(&tree);free(members.s);
    return ok;
}

/* Insert a font-face declaration into the appropriate XML container. */
int tree_insert_face(Buf *xml, const char *name, const char *family)
{
    XmlTree tree;
    size_t i, root = NO_NODE, face = NO_NODE, at = NO_NODE;
    Buf out = {0}, decl = {0};
    int ok = 0;
    memset(&tree, 0, sizeof tree);
    if (!tree_parse(&tree, 1, "styles.xml", xml->s, xml->n))
        goto done;
    for (i = 0; i < tree.count; i++)
        if (same(tree.n[i].name, X(NS_OFF, "document-styles"))) {
            root = i;
            break;
        }
    if (root == NO_NODE)
        goto done;
    for (i = tree.n[root].first; i != NO_NODE; i = tree.n[i].next) {
        if (same(tree.n[i].name, X(NS_OFF, "font-face-decls"))) {
            face = i;
            break;
        }
        if (at == NO_NODE && (same(tree.n[i].name, X(NS_OFF, "styles")) || same(tree.n[i].name, X(NS_OFF, "automatic-styles"))
                    || same(tree.n[i].name, X(NS_OFF, "master-styles"))))
            at = tree.n[i].start;
    }
    str(&decl, "<style:font-face xmlns:style=\"" NS_STY "\" xmlns:svg=\"" NS_SVG "\" style:name=\"");
    escxml(&decl, name);
    str(&decl, "\" svg:font-family=\"");
    escxml(&decl, family);
    str(&decl, "\"/>");
    if (face != NO_NODE) {
        XmlNode *node = &tree.n[face];
        if (node->close_start < node->open_end) {
            size_t a = node->start + 1, z = a;
            while (xml->s[z] && !isspace((unsigned char) xml->s[z]) && xml->s[z] != '/' && xml->s[z] != '>')
                z++;
            add(&out, xml->s, node->close_start);
            str(&out, ">");
            str(&out, decl.s);
            str(&out, "</");
            add(&out, xml->s + a, z - a);
            str(&out, ">");
            add(&out, xml->s + node->end, xml->n - node->end);
        }
        else {
            add(&out, xml->s, node->close_start);
            str(&out, decl.s);
            add(&out, xml->s + node->close_start, xml->n - node->close_start);
        }
    }
    else {
        if (at == NO_NODE)
            at = tree.n[root].close_start;
        add(&out, xml->s, at);
        str(&out, "<office:font-face-decls xmlns:office=\"" NS_OFF "\">");
        str(&out, decl.s);
        str(&out, "</office:font-face-decls>");
        add(&out, xml->s + at, xml->n - at);
    }
    free(xml->s);
    *xml = out;
    memset(&out, 0, sizeof out);
    ok = 1;
done:
    free(out.s);
    free(decl.s);
    tree_free(&tree);
    return ok;
}

/* Diagnostics intentionally validate known reference families, not the entire
 * ODF RelaxNG schema. Package inspection is independent of editor load. */
static int entry_exists(const char *entries, const char *name)
{
    const char *p = entries;
    size_t n = strlen(name);
    while (p && *p) {
        const char *e = strchr(p, '\n');
        size_t k = e ? (size_t)(e - p) : strlen(p);
        if ((k == n || (n && name[n - 1] == '/' && k >= n)) && !strncmp(p, name, n))
            return 1;
        p = e ? e + 1 : NULL;
    }
    return 0;
}

/* Check whether a referenced style or definition is present. */
static int definition(XmlTree *tree, size_t *defs, size_t nd, const char *type, const char *name, const char *family,
        int part)
{
    size_t i;
    for (i = 0; i < nd; i++) {
        XmlNode *node = &tree->n[defs[i]];
        const char *nn = xml_attr(node, X(NS_STY, "name")), *ff = xml_attr(node, X(NS_STY, "family"));
        if (node->part != part && node->part != 1)
            continue;
        if (same(node->name, type) && nn && same(nn, name) && (!family || (ff && same(ff, family))))
            return 1;
    }
    return 0;
}

/* Check whether a package member appears in the manifest. */
static int manifest_has(XmlTree *tree, const char *path)
{
    size_t i;
    for (i = 0; i < tree->count; i++)
        if (tree->n[i].part == 2 && same(tree->n[i].name, X(NS_MAN, "file-entry"))) {
            const char *p = xml_attr(&tree->n[i], X(NS_MAN, "full-path"));
            if (p && same(p, path))
                return 1;
        }
    return 0;
}

/* Report supported structural and reference diagnostics. */
int tree_diagnose(XmlTree *tree, const char *entries, FILE *out)
{
    size_t i, nd = 0, *defs = xmalloc((tree->count + 1)*sizeof *defs);
    int problems = 0, manifest_root = 0;
    const char *names[] = {"content.xml", "styles.xml", "META-INF/manifest.xml", "meta.xml", "settings.xml"};
    const char *roots[] = {X(NS_OFF, "document-content"), X(NS_OFF, "document-styles"), X(NS_MAN, "manifest"),
        X(NS_OFF, "document-meta"), X(NS_OFF, "document-settings")};
    for (i = 0; i < tree->count; i++) {
        XmlNode *node = &tree->n[i];
        if (node->kind == XN_ELEMENT && node->part >= 0 && node->part < 5 && node->parent != NO_NODE && tree->n[node->parent].kind == XN_PART
                && !same(node->name, roots[node->part])) {
            fprintf(out, "ERROR %s: unexpected XML root\n", names[node->part]);
            problems++;
        }
        if (node->kind == XN_ERROR) {
            fprintf(out, "ERROR %s: %s\n", node->part >= 0 && node->part < 5 ? names[node->part] : "XML", node->value);
            problems++;
        }
        if (node->kind == XN_ELEMENT && xml_attr(node, X(NS_STY, "name")))
            defs[nd++] = i;
    }
    for (i = 0; i < tree->count; i++) {
        XmlNode *n = &tree->n[i];
        const char *ref = NULL, *family = NULL, *type = X(NS_STY, "style"), *k = NULL, *parent = NULL, *href;
        if (n->kind != XN_ELEMENT)
            continue;
        if (n->part == 2 && same(n->name, X(NS_MAN, "file-entry"))) {
            const char *p = xml_attr(n, X(NS_MAN, "full-path"));
            if (p && same(p, "/")) {
                const char *mt = xml_attr(n, X(NS_MAN, "media-type"));
                manifest_root = 1;
                if (!mt || !same(mt, MIME)) {
                    fprintf(out, "ERROR manifest root media type is not ODT\n");
                    problems++;
                }
            } else if (p && !entry_exists(entries, p)) {
                fprintf(out, "WARNING manifest entry missing from archive: %s\n", p);
                problems++;
            }
            continue;
        }
        if (n->part != 0 && n->part != 1)
            continue;
        if (same(n->name, X(NS_TXT, "p")) || same(n->name, X(NS_TXT, "h")))
            family = "paragraph";
        else if (same(n->name, X(NS_TXT, "span")) || same(n->name, X(NS_TXT, "a")))
            family = "text";
        else if (same(n->name, X(NS_TXT, "section")))
            family = "section";
        else if (same(n->name, X(NS_TXT, "list")))
            type = X(NS_TXT, "list-style");
        if (family || same(n->name, X(NS_TXT, "list")))
            ref = xml_attr(n, X(NS_TXT, "style-name"));
        else if (same(n->name, X(NS_TABLE, "table"))) {
            ref = xml_attr(n, X(NS_TABLE, "style-name"));
            family = "table";
        }
        else if (same(n->name, X(NS_TABLE, "table-row"))) {
            ref = xml_attr(n, X(NS_TABLE, "style-name"));
            family = "table-row";
        }
        else if (same(n->name, X(NS_TABLE, "table-cell"))) {
            ref = xml_attr(n, X(NS_TABLE, "style-name"));
            family = "table-cell";
        }
        else if (same(n->name, X(NS_TABLE, "table-column"))) {
            ref = xml_attr(n, X(NS_TABLE, "style-name"));
            family = "table-column";
        }
        if (ref && *ref && !definition(tree, defs, nd, type, ref, family, n->part)) {
            Buf tmp = {0};
            fprintf(out, "WARNING %s offset %lu <%s>: missing %s style '%s'\n", names[n->part], (unsigned long) n->start,
                    xml_short(n->name, &tmp), family ? family : "list", ref);
            free(tmp.s);
            problems++;
        }
        if (same(n->name, X(NS_STY, "style"))) {
            parent = xml_attr(n, X(NS_STY, "parent-style-name"));
            k = xml_attr(n, X(NS_STY, "family"));
            if (parent && *parent && k && !definition(tree, defs, nd, X(NS_STY, "style"), parent, k, n->part)) {
                fprintf(out, "WARNING %s: missing parent style '%s'\n", names[n->part], parent);
                problems++;
            }
        }
        {
            const char *keys[] = {X(NS_STY, "font-name"), X(NS_STY, "font-name-asian"), X(NS_STY, "font-name-complex")};
            int j;
            for (j = 0; j < 3; j++) {
                ref = xml_attr(n, keys[j]);
                if (ref && *ref && !definition(tree, defs, nd, X(NS_STY, "font-face"), ref, NULL, n->part)) {
                    fprintf(out, "WARNING %s offset %lu: missing font face '%s'\n", names[n->part], (unsigned long) n->start, ref);
                    problems++;
                }
            }
        }
        href = xml_attr(n, X(NS_XLINK, "href"));
        if (href && (!strncmp(href, "Pictures/", 9) || !strncmp(href, "./Pictures/", 11) || !strncmp(href, "Object",
                        6) || !strncmp(href, "./Object", 8))) {
            const char *p = !strncmp(href, "./", 2) ? href + 2 : href;
            Buf dir = {0};
            fmt(&dir, "%s/", p);
            if (!entry_exists(entries, p) && !entry_exists(entries, dir.s)) {
                fprintf(out, "WARNING unresolved package resource '%s'\n", href);
                problems++;
            }
            free(dir.s);
        }
    }
    if (!manifest_root) {
        fputs("ERROR manifest has no root file-entry\n", out);
        problems++;
    }
    if (entries) {
        const char *p = entries;
        while (*p) {
            const char *e = strchr(p, '\n');
            size_t k = e ? (size_t)(e - p) : strlen(p);
            char *v = xn(p, k);
            if (k && v[k - 1] != '/' && strcmp(v, "mimetype") && strncmp(v, "META-INF/", 9) && !manifest_has(tree, v)) {
                fprintf(out, "WARNING archive member absent from manifest: %s\n", v);
                problems++;
            }
            free(v);
            if (!e)
                break;
            p = e + 1;
        }
    }
    if (tree->limited) {
        fputs("WARNING structure inspection limit reached\n", out);
        problems++;
    }
    free(defs);
    return problems;
}
