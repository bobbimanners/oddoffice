/*
 * Restricted, non-validating UTF-8 XML 1.0 reader for ODF.
 *
 * The input is immutable. Decoded names/values are an index over its bytes;
 * surgical edits use the original lexical offsets, never a regenerated tree.
 * No DTD, general entities, external resolution, or non-UTF-8 encodings.
 * The same scanner is used for tree construction and save-time validation.
 */
#include "oddtext.h"

#define DEPTH_LIMIT 256u
#define ATTR_LIMIT 1024u
#define NS_LIMIT 1024u
#define NAME_LIMIT 4096u
#define VALUE_LIMIT (1024u*1024u)
#define DECODE_LIMIT (64u*1024u*1024u)
#define XML_NS "http://www.w3.org/XML/1998/namespace"
#define XMLNS_NS "http://www.w3.org/2000/xmlns/"

typedef struct {
    char *prefix, *uri;
} Binding;
typedef struct {
    char *raw, *name, *value;
    size_t start, end;
    int declaration;
} Attr;
typedef struct {
    size_t start, len, node, nsmark;
    int keepws;
} Frame;
typedef struct {
    const char *src, *reason;
    size_t len, p, error_at, root, count, bytes, depth, nn;
    int part, limited, seen_root;
    XmlTree *tree;
    Frame stack[DEPTH_LIMIT];
    Binding ns[NS_LIMIT];
    Buf pending;
    size_t text_start, text_end;
    int text_active, nonspace, truncated;
} Scan;

/* Record the first parse error and its byte offset. */
static int fail(Scan *scan, const char *reason)
{
    if (!scan->reason) {
        scan->reason = reason;
        scan->error_at = scan->p;
    }
    return 0;
}

/* Record a resource-limit error and stop parsing. */
static int limit(Scan *scan, const char *reason)
{
    scan->limited = 1;
    return fail(scan, reason);
}

/* Recognize the four XML whitespace characters. */
static int ws(uint32_t codepoint)
{
    return codepoint == 32 || codepoint == 9 || codepoint == 10 || codepoint == 13;
}

/* Check whether a code point is permitted by XML 1.0. */
static int xmlchar(uint32_t codepoint)
{
    return codepoint == 9 || codepoint == 10 || codepoint == 13 || (codepoint >= 32 && codepoint <= 0xd7ff) ||
        (codepoint >= 0xe000 && codepoint <= 0xfffd) || (codepoint >= 0x10000 && codepoint <= 0x10ffff);
}

/* Compare two strings for exact equality. */
static int same(const char *a, const char *b)
{
    return !strcmp(a, b);
}

/* Compare two strings case-insensitively in ASCII. */
static int ascii_equal(const char *a, const char *b)
{
    while (*a && *b) {
        unsigned x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (x >= 'A' && x <= 'Z')
            x += 32;
        if (y >= 'A' && y <= 'Z')
            y += 32;
        if (x != y)
            return 0;
    }
    return *a == *b;
}

/* Check for a literal prefix at the scanner's current offset. */
static int starts(Scan *scan, const char *prefix)
{
    size_t length = strlen(prefix);
    return length <= scan->len - scan->p && !memcmp(scan->src + scan->p, prefix, length);
}

/* Consume a literal prefix when present. */
static int take(Scan *scan, const char *prefix)
{
    if (!starts(scan, prefix))
        return 0;
    scan->p += strlen(prefix);
    return 1;
}

/* Consume XML whitespace and report whether any was found. */
static int spaces(Scan *scan)
{
    size_t start = scan->p;
    while (scan->p < scan->len && ws((unsigned char) scan->src[scan->p]))
        scan->p++;
    return scan->p != start;
}

/* Strict decoding: never replace a broken sequence with a valid character. */
static int decode(const char *src, size_t len, size_t *at, uint32_t *out)
{
    size_t cursor = *at;
    unsigned continuations, index, byte;
    uint32_t codepoint;
    if (cursor >= len)
        return 0;
    byte = (unsigned char) src[cursor++];
    if (byte < 128) {
        *out = byte;
        *at = cursor;
        return 1;
    }
    if (byte >= 0xc2 && byte <= 0xdf) {
        continuations = 1;
        codepoint = byte & 31;
    }
    else if (byte >= 0xe0 && byte <= 0xef) {
        continuations = 2;
        codepoint = byte & 15;
    }
    else if (byte >= 0xf0 && byte <= 0xf4) {
        continuations = 3;
        codepoint = byte & 7;
    }
    else
        return 0;
    if (len - cursor < continuations)
        return 0;
    for (index = 0; index < continuations; index++) {
        byte = (unsigned char) src[cursor++];
        if ((byte & 0xc0) != 0x80)
            return 0;
        codepoint = (codepoint << 6) | (byte & 63);
    }
    if ((continuations == 2 && codepoint < 0x800) || (continuations == 3 && codepoint < 0x10000) || codepoint > 0x10ffff
            || (codepoint >= 0xd800 && codepoint <= 0xdfff))
        return 0;
    *out = codepoint;
    *at = cursor;
    return 1;
}

/* Decode a literal XML character and normalize line endings. */
static int literal(Scan *scan, uint32_t *codepoint)
{
    size_t cursor = scan->p;
    if (!decode(scan->src, scan->len, &cursor, codepoint) || !xmlchar(*codepoint))
        return fail(scan, "Invalid UTF-8 or XML character");
    if (*codepoint == 13) {
        if (cursor < scan->len && scan->src[cursor] == 10)
            cursor++;
        *codepoint = 10;
    }
    scan->p = cursor;
    return 1;
}

/* Recognize an XML NameStartChar code point. */
static int namestart(uint32_t c)
{
    return c == ':' || c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= 0xc0 && c <= 0xd6) || (c >= 0xd8 && c <= 0xf6) || (c >= 0xf8 && c <= 0x2ff) ||
        (c >= 0x370 && c <= 0x37d) || (c >= 0x37f && c <= 0x1fff) ||
        (c >= 0x200c && c <= 0x200d) || (c >= 0x2070 && c <= 0x218f) ||
        (c >= 0x2c00 && c <= 0x2fef) || (c >= 0x3001 && c <= 0xd7ff) ||
        (c >= 0xf900 && c <= 0xfdcf) || (c >= 0xfdf0 && c <= 0xfffd) ||
        (c >= 0x10000 && c <= 0xeffff);
}

/* Recognize an XML NameChar code point. */
static int namechar(uint32_t c)
{
    return namestart(c) || c == '-' || c == '.' || (c >= '0' && c <= '9') ||
        c == 0xb7 || (c >= 0x300 && c <= 0x36f) || (c >= 0x203f && c <= 0x2040);
}

/* Validate and locate the byte range of an XML name. */
static int name_range(Scan *scan, size_t *start, size_t *len, int qname)
{
    size_t p = scan->p;
    uint32_t c;
    int colon = 0, needstart = 1;
    *start = p;
    while (p < scan->len) {
        size_t next = p;
        if (!decode(scan->src, scan->len, &next, &c))
            return fail(scan, "Invalid UTF-8 in XML name");
        if (!namechar(c))
            break;
        if (needstart && !namestart(c))
            return fail(scan, "Invalid XML name");
        if (qname && c == ':') {
            if (needstart || colon)
                return fail(scan, "Invalid namespace-qualified name");
            colon = 1;
            needstart = 1;
        } else
            needstart = 0;
        p = next;
        scan->p = p;
        if (p - *start > NAME_LIMIT)
            return limit(scan, "XML name too long");
    }
    if (needstart)
        return fail(scan, "Expected XML name");
    *len = p - *start;
    return 1;
}

/* Read an XML name into owned storage. */
static char *readname(Scan *scan, int qname)
{
    size_t a, n;
    if (!name_range(scan, &a, &n, qname))
        return NULL;
    return xn(scan->src + a, n);
}

/* Decode a permitted XML character or predefined entity reference. */
static int reference(Scan *scan, uint32_t *c)
{
    unsigned base = 10, digit;
    uint32_t v = 0;
    size_t n = 0;
    scan->p++;
    if (take(scan, "amp;"))
        *c = '&';
    else if (take(scan, "lt;"))
        *c = '<';
    else if (take(scan, "gt;"))
        *c = '>';
    else if (take(scan, "quot;"))
        *c = '"';
    else if (take(scan, "apos;"))
        *c = '\'';
    else if (take(scan, "#")) {
        if (take(scan, "x"))
            base = 16;
        while (scan->p < scan->len) {
            unsigned ch = (unsigned char) scan->src[scan->p];
            if (ch >= '0' && ch <= '9')
                digit = ch - '0';
            else if (base == 16 && ch >= 'a' && ch <= 'f')
                digit = ch - 'a' + 10;
            else if (base == 16 && ch >= 'A' && ch <= 'F')
                digit = ch - 'A' + 10;
            else
                break;
            if (v > (0x10ffffu - digit) / base)
                return fail(scan, "Character reference out of range");
            v = v * base + digit;
            scan->p++;
            n++;
        }
        if (!n || !take(scan, ";") || !xmlchar(v))
            return fail(scan, "Invalid character reference");
        *c = v;
    } else
        return fail(scan, "Unknown or malformed entity reference");
    return 1;
}

/* Cap decoded previews at character boundaries, never truncate attributes. */
static int append(Scan *scan, Buf *buffer, uint32_t c, int *trunc)
{
    size_t n = c < 128 ? 1 : c < 2048 ? 2 : c < 65536 ? 3 : 4;
    if (trunc && *trunc)
        return 1;
    if (buffer->n > VALUE_LIMIT - n) {
        if (!trunc)
            return limit(scan, "XML attribute value too long");
        *trunc = 1;
        return 1;
    }
    utfput(buffer, c);
    return 1;
}

/* Read and normalize a quoted XML attribute value. */
static char *attribute_value(Scan *scan, size_t *start, size_t *end, int decl)
{
    Buf buffer = {0};
    uint32_t c;
    char q;
    if (scan->p == scan->len || (scan->src[scan->p] != '\'' && scan->src[scan->p] != '"')) {
        fail(scan, "Expected quoted attribute value");
        return NULL;
    }
    q = scan->src[scan->p++];
    *start = scan->p;
    while (scan->p < scan->len && scan->src[scan->p] != q) {
        if (starts(scan, "<")) {
            fail(scan, "Literal < in attribute value");
            goto bad;
        }
        if (starts(scan, "&")) {
            if (decl) {
                fail(scan, "Entity in XML declaration");
                goto bad;
            }
            if (!reference(scan, &c))
                goto bad;
        } else {
            if (!literal(scan, &c))
                goto bad;
            if (ws(c))
                c = 32;
        }
        if (!append(scan, &buffer, c, NULL))
            goto bad;
    }
    if (scan->p == scan->len) {
        fail(scan, "Unterminated attribute value");
        goto bad;
    }
    *end = scan->p++;
    return buffer.s ? buffer.s : xs("");
bad:
    free(buffer.s);
    return NULL;
}

/* Enforce the parser's decoded-data resource budget. */
static int budget(Scan *scan, size_t n)
{
    if (n > DECODE_LIMIT - scan->bytes)
        return limit(scan, "Decoded XML size limit exceeded");
    scan->bytes += n;
    return 1;
}

/* Return the current parent node index. */
static size_t parent(Scan *scan)
{
    return scan->depth ? scan->stack[scan->depth - 1].node : scan->root;
}

/* Emit a parsed node into the XML tree when indexing is enabled. */
static int emit(Scan *scan, int kind, const char *name, const char *value, size_t *out)
{
    if (scan->count >= XML_TREE_LIMIT ||
            (scan->tree && scan->tree->count >= XML_TREE_LIMIT))
        return limit(scan, "XML tree node limit exceeded");
    if (!budget(scan, strlen(name) + strlen(value) + 2))
        return 0;
    scan->count++;
    *out = scan->tree ? tree_add_node(scan->tree, kind, scan->part, parent(scan), name, value) : scan->count - 1;
    if (*out == NO_NODE)
        return limit(scan, "XML tree node limit exceeded");
    return 1;
}

/* Discard namespace bindings introduced by a closed element. */
static void pop_ns(Scan *scan, size_t mark)
{
    while (scan->nn > mark) {
        Binding *binding = &scan->ns[--scan->nn];
        free(binding->prefix);
        free(binding->uri);
    }
}

/* Resolve an in-scope namespace prefix. */
static const char *lookup(Scan *scan, const char *prefix, size_t n)
{
    size_t i = scan->nn;
    if (n == 3 && !memcmp(prefix, "xml", 3))
        return XML_NS;
    while (i) {
        Binding *binding = &scan->ns[--i];
        if (strlen(binding->prefix) == n && !memcmp(binding->prefix, prefix, n))
            return binding->uri;
    }
    return n ? NULL : "";
}

/* Add a namespace binding to the current scope. */
static int bind(Scan *scan, const char *prefix, const char *uri)
{
    Binding *b;
    if (same(prefix, "xmlns") || same(uri, XMLNS_NS) ||
            (same(prefix, "xml") && !same(uri, XML_NS)) ||
            (!same(prefix, "xml") && same(uri, XML_NS)) || (*prefix && !*uri))
        return fail(scan, "Invalid reserved namespace binding or prefix undeclaration");
    if (strchr(uri, '|'))
        return fail(scan, "Namespace URI contains reserved separator");
    if (strlen(uri) > NAME_LIMIT || scan->nn >= NS_LIMIT)
        return limit(scan, "XML namespace limit exceeded");
    b = &scan->ns[scan->nn++];
    b->prefix = xs(prefix);
    b->uri = xs(uri);
    return 1;
}

/* Expand a qualified XML name to its namespace-qualified representation. */
static char *expand(Scan *scan, const char *raw, int attr)
{
    const char *colon = strchr(raw, ':'), *local = colon ? colon + 1 : raw, *uri;
    Buf buffer = {0};
    uri = colon ? lookup(scan, raw, (size_t)(colon - raw)) : attr ? "" : lookup(scan, "", 0);
    if (!uri) {
        fail(scan, "Undeclared namespace prefix");
        return NULL;
    }
    if (*uri) {
        str(&buffer, uri);
        str(&buffer, "|");
    }
    str(&buffer, local);
    return buffer.s;
}

/* Release temporary parsed attributes. */
static void free_attrs(Attr *attribute, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        free(attribute[i].raw);
        free(attribute[i].name);
        free(attribute[i].value);
    }
    free(attribute);
}

/* Compare attributes by their lexical names. */
static int cmp_raw(const void *a, const void *b)
{
    const Attr *const *attribute = a, *const *y = b;
    return strcmp((*attribute)->raw, (*y)->raw);
}

/* Compare attributes by their expanded names. */
static int cmp_name(const void *a, const void *b)
{
    const Attr *const *attribute = a, *const *y = b;
    return strcmp((*attribute)->name, (*y)->name);
}

/* Determine the whitespace-preservation state of the element. */
static int keepws(const char *name)
{
    return same(name, NS_TXT "|p") || same(name, NS_TXT "|h") ||
        same(name, NS_TXT "|span") || same(name, NS_TXT "|a");
}

/* Parse an opening tag and establish its namespace scope. */
static int open_element(Scan *scan)
{
    size_t start = scan->p++, a, n, na = 0, cap = 0, nn = scan->nn, i, j, node = NO_NODE;
    Attr *attrs = NULL, *v, **order = NULL;
    char *raw = NULL, *name = NULL;
    int self = 0, ok = 0, need;
    Frame *frame;
    if (scan->depth >= DEPTH_LIMIT)
        return limit(scan, "XML nesting limit exceeded");
    if (!scan->depth && scan->seen_root)
        return fail(scan, "Multiple document elements");
    if (!name_range(scan, &a, &n, 1))
        goto done;
    raw = xn(scan->src + a, n);
    for (;;) {
        need = spaces(scan);
        if (take(scan, "/>")) {
            self = 1;
            break;
        }
        if (take(scan, ">"))
            break;
        if (!need) {
            fail(scan, "Expected whitespace or end of start tag");
            goto done;
        }
        if (na >= ATTR_LIMIT) {
            limit(scan, "Too many attributes on XML element");
            goto done;
        }
        if (na == cap) {
            cap = cap ? cap * 2 : 8;
            attrs = xrealloc(attrs, cap * sizeof *attrs);
        }
        v = &attrs[na++];
        memset(v, 0, sizeof *v);
        v->raw = readname(scan, 1);
        if (!v->raw)
            goto done;
        spaces(scan);
        if (!take(scan, "=")) {
            fail(scan, "Expected = after attribute name");
            goto done;
        }
        spaces(scan);
        v->value = attribute_value(scan, &v->start, &v->end, 0);
        if (!v->value)
            goto done;
        v->declaration = same(v->raw, "xmlns") || !strncmp(v->raw, "xmlns:", 6);
    }
    if (na) {
        order = xmalloc(na * sizeof *order);
        for (i = 0; i < na; i++)
            order[i] = &attrs[i];
        qsort(order, na, sizeof *order, cmp_raw);
        for (i = 1; i < na; i++)
            if (same(order[i - 1]->raw, order[i]->raw)) {
                fail(scan, "Duplicate attribute");
                goto done;
            }
        for (i = 0; i < na; i++)
            if (attrs[i].declaration && !bind(scan, same(attrs[i].raw, "xmlns") ? "" : attrs[i].raw + 6, attrs[i].value))
                goto done;
    }
    name = expand(scan, raw, 0);
    if (!name)
        goto done;
    j = 0;
    for (i = 0; i < na; i++)
        if (!attrs[i].declaration) {
            attrs[i].name = expand(scan, attrs[i].raw, 1);
            if (!attrs[i].name || !budget(scan, strlen(attrs[i].name) + strlen(attrs[i].value) + 2 + sizeof (XmlAttr)))
                goto done;
            order[j++] = &attrs[i];
        }
    if (j > 1) {
        qsort(order, j, sizeof *order, cmp_name);
        for (i = 1; i < j; i++)
            if (same(order[i - 1]->name, order[i]->name)) {
                fail(scan, "Duplicate expanded attribute name");
                goto done;
            }
    }
    if (!emit(scan, XN_ELEMENT, name, "", &node))
        goto done;
    if (scan->tree) {
        XmlNode *x = &scan->tree->n[node];
        x->start = start;
        x->open_end = scan->p;
        x->na = j;
        if (j)
            x->a = xmalloc(j * sizeof *x->a);
        j = 0;
        for (i = 0; i < na; i++)
            if (!attrs[i].declaration) {
                XmlAttr *b = &x->a[j++];
                b->name = attrs[i].name;
                b->value = attrs[i].value;
                b->start = attrs[i].start;
                b->end = attrs[i].end;
                attrs[i].name = attrs[i].value = NULL;
            }
        if (self) {
            x->close_start = scan->p - 2;
            x->end = scan->p;
        }
    }
    if (!scan->depth)
        scan->seen_root = 1;
    if (!self) {
        frame = &scan->stack[scan->depth++];
        frame->start = a;
        frame->len = n;
        frame->node = node;
        frame->nsmark = nn;
        frame->keepws = keepws(name);
    }
    ok = 1;
done:
    if (!ok || self)
        pop_ns(scan, nn);
    free(raw);
    free(name);
    free(order);
    free_attrs(attrs, na);
    return ok;
}

/* Parse a closing tag and verify its matching opening element. */
static int close_element(Scan *scan)
{
    size_t start = scan->p, a, n;
    Frame *frame;
    scan->p += 2;
    if (!scan->depth)
        return fail(scan, "Unexpected closing tag");
    if (!name_range(scan, &a, &n, 1))
        return 0;
    frame = &scan->stack[scan->depth - 1];
    if (n != frame->len || memcmp(scan->src + a, scan->src + frame->start, n))
        return fail(scan, "Mismatched closing tag");
    spaces(scan);
    if (!take(scan, ">"))
        return fail(scan, "Expected end of closing tag");
    if (scan->tree) {
        XmlNode *x = &scan->tree->n[frame->node];
        x->close_start = start;
        x->end = scan->p;
    }
    pop_ns(scan, frame->nsmark);
    scan->depth--;
    return 1;
}

/* Accumulate a decoded character in a pending text node. */
static int textchar(Scan *scan, uint32_t c)
{
    if (!ws(c))
        scan->nonspace = 1;
    return append(scan, &scan->pending, c, &scan->truncated);
}

/* Emit and reset the pending text node. */
static int flush_text(Scan *scan)
{
    size_t node;
    if (!scan->text_active)
        return 1;
    if (scan->pending.n && (scan->nonspace || (scan->depth && scan->stack[scan->depth - 1].keepws))) {
        if (!emit(scan, XN_TEXT, "#text", scan->pending.s, &node))
            return 0;
        if (scan->tree) {
            XmlNode *x = &scan->tree->n[node];
            x->start = scan->text_start;
            x->end = scan->text_end;
            x->truncated = scan->truncated;
        }
    }
    scan->text_active = scan->nonspace = scan->truncated = 0;
    scan->pending.n = 0;
    if (scan->pending.s)
        scan->pending.s[0] = 0;
    return 1;
}

/* Scan character data between markup constructs. */
static int read_text(Scan *scan, int cdata)
{
    uint32_t c;
    if (!scan->text_active) {
        scan->text_active = 1;
        scan->text_start = scan->p;
        scan->text_end = scan->p;
    }
    if (cdata)
        scan->p += 9;
    while (scan->p < scan->len) {
        if (cdata && take(scan, "]]>")) {
            scan->text_end = scan->p;
            return 1;
        }
        if (!cdata && starts(scan, "<"))
            return 1;
        if (!cdata && starts(scan, "]]>"))
            return fail(scan, "Literal ]]> in character data");
        if (!cdata && starts(scan, "&")) {
            if (!reference(scan, &c))
                return 0;
        }
        else if (!literal(scan, &c))
            return 0;
        if (!textchar(scan, c))
            return 0;
        scan->text_end = scan->p;
    }
    return cdata ? fail(scan, "Unterminated CDATA section") : 1;
}

/* Read an XML comment or processing instruction. */
static int comment_or_pi(Scan *scan, int pi)
{
    size_t start = scan->p, node;
    char *target = NULL;
    Buf buffer = {0};
    uint32_t c;
    int trunc = 0, ok = 0;
    scan->p += pi ? 2 : 4;
    if (pi) {
        target = readname(scan, 0);
        if (!target)
            goto done;
        if (ascii_equal(target, "xml")) {
            fail(scan, "Misplaced or invalid XML declaration");
            goto done;
        }
        if (!starts(scan, "?>") && !spaces(scan)) {
            fail(scan, "Expected whitespace after PI target");
            goto done;
        }
    }
    while (scan->p < scan->len) {
        if (take(scan, pi ? "?>" : "-->")) {
            if (!emit(scan, pi ? XN_PI : XN_COMMENT, pi ? target : "#comment", buffer.s ? buffer.s : "", &node))
                goto done;
            if (scan->tree) {
                XmlNode *x = &scan->tree->n[node];
                x->start = start;
                x->end = scan->p;
                x->truncated = trunc;
            }
            ok = 1;
            goto done;
        }
        if (!pi && starts(scan, "--")) {
            fail(scan, "Double hyphen inside XML comment");
            goto done;
        }
        if (!literal(scan, &c) || !append(scan, &buffer, c, &trunc))
            goto done;
    }
    fail(scan, pi ? "Unterminated processing instruction" : "Unterminated XML comment");
done:
    free(target);
    free(buffer.s);
    return ok;
}

/* Validate the optional XML declaration. */
static int xml_decl(Scan *scan)
{
    int field = 0, ok = 0;
    char *name = NULL, *value = NULL;
    size_t a, z;
    scan->p += 5;
    for (;;) {
        int spaced = spaces(scan);
        if (take(scan, "?>")) {
            if (field) {
                ok = 1;
                break;
            }
            fail(scan, "Missing XML version");
            break;
        }
        if (!spaced) {
            fail(scan, "Expected whitespace in XML declaration");
            break;
        }
        name = readname(scan, 0);
        if (!name)
            break;
        spaces(scan);
        if (!take(scan, "=")) {
            fail(scan, "Expected = in XML declaration");
            break;
        }
        spaces(scan);
        value = attribute_value(scan, &a, &z, 1);
        if (!value)
            break;
        if (field == 0 && same(name, "version")) {
            if (!same(value, "1.0")) {
                fail(scan, "Only XML version 1.0 is supported");
                break;
            }
            field = 1;
        } else if (field == 1 && same(name, "encoding")) {
            if (!ascii_equal(value, "UTF-8") && !ascii_equal(value, "UTF8")) {
                fail(scan, "Only UTF-8 XML is supported");
                break;
            }
            field = 2;
        } else if ((field == 1 || field == 2) && same(name, "standalone")) {
            if (!same(value, "yes") && !same(value, "no")) {
                fail(scan, "Invalid standalone value");
                break;
            }
            field = 3;
        } else {
            fail(scan, "Invalid XML declaration field or order");
            break;
        }
        free(name);
        name = NULL;
        free(value);
        value = NULL;
    }
    free(name);
    free(value);
    return ok;
}

/* Scan the XML input, dispatching each markup or text construct. */
static int scan(Scan *s)
{
    if (s->len > MAX_XML)
        return limit(s, "XML member exceeds 32 MiB limit");
    if (take(s, "\xef\xbb\xbf")) {
    }
    if (starts(s, "<?xml") && s->len - s->p > 5 && ws((unsigned char) s->src[s->p + 5]))
        if (!xml_decl(s))
            return 0;
    while (s->p < s->len && !s->reason) {
        if (s->depth && (!starts(s, "<") || starts(s, "<![CDATA["))) {
            if (!read_text(s, starts(s, "<![CDATA[")))
                break;
            continue;
        }
        if (!flush_text(s))
            break;
        if (starts(s, "<!--")) {
            if (!comment_or_pi(s, 0))
                break;
        }
        else if (starts(s, "<?")) {
            if (!comment_or_pi(s, 1))
                break;
        }
        else if (starts(s, "</")) {
            if (!close_element(s))
                break;
        }
        else if (starts(s, "<!")) {
            fail(s, "DTD or unsupported markup declaration");
            break;
        }
        else if (starts(s, "<")) {
            if (!open_element(s))
                break;
        }
        else if (!s->depth && spaces(s)) {
        }
        else {
            fail(s, "Character data outside document element");
            break;
        }
    }
    /* A diagnostic/recovery tree retains successfully decoded prefix text. */
    if (s->text_active && !s->limited)
        flush_text(s);
    if (s->reason)
        return 0;
    if (s->depth)
        return fail(s, "Unclosed XML element");
    if (!s->seen_root)
        return fail(s, "Missing document element");
    return 1;
}

/* Initialise a scanner, parse XML and report success or failure. */
static int parse(XmlTree *t, int part, const char *member, const char *xml, size_t len)
{
    Scan *s = xmalloc(sizeof *s);
    int ok;
    size_t i, line = 1, col = 1, root = 0;
    memset(s, 0, sizeof *s);
    s->src = xml;
    s->len = len;
    s->tree = t;
    s->part = part;
    s->count = 1;
    if (t) {
        if (part < 0 || part >= 5 || t->raw[part]) {
            free(s);
            err("Invalid XML member index");
            return 0;
        }
        root = tree_add_node(t, XN_PART, part, NO_NODE, member, "");
        if (root == NO_NODE) {
            free(s);
            err("XML tree node limit exceeded");
            return 0;
        }
        if (len <= MAX_XML) {
            t->raw[part] = xn(xml, len);
            t->len[part] = len;
        }
    }
    s->root = root;
    ok = scan(s);
    if (!ok) {
        for (i = 0; i < s->error_at && i < len; i++) {
            if (xml[i] == '\r') {
                line++;
                col = 1;
                if (i + 1 < s->error_at && xml[i + 1] == '\n')
                    i++;
            }
            else if (xml[i] == '\n') {
                line++;
                col = 1;
            } else
                col++;
        }
        err("%s: line %lu, byte %lu (column %lu): %s", member, (unsigned long) line,
                (unsigned long) s->error_at, (unsigned long) col, s->reason ? s->reason : "Invalid XML");
        if (t) {
            t->limited |= s->limited;
            tree_add_node(t, XN_ERROR, part, root, "[XML error]", error_msg);
        }
    }
    free(s->pending.s);
    pop_ns(s, 0);
    free(s);
    return ok;
}

/* Parse an XML package part and append its indexed nodes. */
int tree_parse(XmlTree *tree, int part, const char *member, const char *xml, size_t len)
{
    return parse(tree, part, member, xml, len);
}

/* Validate an XML byte sequence without retaining a tree. */
int xml_validate(const char *xml, size_t len)
{
    return parse(NULL, 0, "Generated XML", xml, len);
}
