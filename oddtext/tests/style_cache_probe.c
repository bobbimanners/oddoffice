/* Exercise catalogue precedence, immutable revision switches, borrowed
 * property lifetimes, and reuse of the same Doc address. Run both with and
 * without ODDTEXT_NOSTYLECACHE to check the original algorithm too. */
#include "oddtext.h"
#include <assert.h>

static Style *make(Doc *d, const char *name, const char *parent, int part,
    const char *family, size_t version, size_t source)
{
    Style *s = style_make(d, name, parent, family);
    s->part = part;
    s->version = version;
    s->source = source;
    return s;
}

static void prop(Style *s, int id, const char *v)
{
    style_property(s, propdefs[id].element, propdefs[id].key, v);
}

static void check(Doc *d, Block *b, unsigned path, int id, const char *value)
{
    int i;
    for (i = 0; i < 3; i++) {
        Resolved r = style_resolve(d, b, path, id);
        assert(value ? r.value && !strcmp(r.value, value) : !r.value);
    }
}

int main(void)
{
    Doc d = {0}, other = {0};
    Block b = {0};
    Style *s;
    Buf a = {0}, z = {0};
    unsigned path;
    Resolved r;
    size_t i;
    b.style = "Body";
    d.paths = xmalloc(8 * sizeof *d.paths);
    d.cp = 8;
    d.np = 1;
    memset(d.paths, 0, sizeof *d.paths);
    d.versions = xmalloc(2 * sizeof *d.versions);
    memset(d.versions, 0, 2 * sizeof *d.versions);
    d.nv = d.cv = 2;
    /* Two sibling revisions, each based on version zero. */
    s = make(&d, "", "", 1, "paragraph", 0, 0);
    prop(s, P_SIZE, "12pt");
    prop(s, P_ALIGN, "left");
    s = make(&d, "Base", "", 1, "paragraph", 0, 0);
    prop(s, P_ALIGN, "center");
    s = make(&d, "Body", "Base", 1, "paragraph", 0, 0);
    prop(s, P_WEIGHT, "bold");
    s = make(&d, "Body", "Base", 0, "paragraph", 0, 1);
    prop(s, P_WEIGHT, "normal");
    s = make(&d, "Base", "", 1, "paragraph", 1, 0);
    prop(s, P_ALIGN, "right");
    s = make(&d, "Base", "", 1, "paragraph", 2, 0);
    prop(s, P_ALIGN, "justify");
    s = make(&d, "Span", "", 1, "text", 0, 0);
    prop(s, P_SIZE, "150%");
    prop(s, P_FONT, "Face");
    path = pathadd(&d, 0, "<text:span>", "</text:span>", "Span");
    face_add(&d, "Face", "'Courier'", 1, 0);
    check(&d, &b, 0, P_ALIGN, "center");
    check(&d, &b, 0, P_WEIGHT, "bold");
    check(&d, &b, path, P_FONT, "'Courier'");
    r = style_resolve(&d, &b, path, P_SIZE);
    assert(r.absolute && r.points == 18 && !strcmp(r.display, "18pt"));
    /* A new face overrides the old one without changing the style count. */
    face_add(&d, "Face", "'Helvetica'", 1, 0);
    check(&d, &b, path, P_FONT, "'Helvetica'");
    d.version = 1;
    check(&d, &b, 0, P_ALIGN, "right");
    d.version = 2;
    check(&d, &b, 0, P_ALIGN, "justify");
    d.version = 0;
    check(&d, &b, 0, P_ALIGN, "center");
    d.source = 1;
    check(&d, &b, 0, P_WEIGHT, "normal");
    d.source = 0;
    check(&d, &b, 0, P_WEIGHT, "bold");
    /* A tombstone must not fall through to an older shared definition. */
    s = make(&d, "Body", "", 1, "paragraph", 1, 0);
    s->deleted = 1;
    d.version = 1;
    assert(!style_find(&d, "Body", "paragraph"));
    check(&d, &b, 0, P_WEIGHT, NULL);
    assert(style_resolve(&d, &b, 0, P_WEIGHT).unresolved);
    d.version = 0;
    check(&d, &b, 0, P_WEIGHT, "bold");
    s = style_find(&d, "Body", "paragraph");
    prop(s, P_WEIGHT, "normal");
    check(&d, &b, 0, P_WEIGHT, "normal");
    /* Force style-array relocation after a cached resolution. */
    for (i = 0; i < 200; i++) {
        char name[32];
        snprintf(name, sizeof name, "Extra%lu", (unsigned long)i);
        make(&d, name, "", 1, "paragraph", 0, 0);
    }
    check(&d, &b, path, P_FONT, "'Helvetica'");
    r = style_resolve(&d, &b, 0, P_WEIGHT);
    assert(r.source == style_find(&d, "Body", "paragraph"));
    str(&a, "prefix");
    style_summary(&d, &b, path, &a, 1);
    str(&z, "prefix");
    style_summary(&d, &b, path, &z, 1);
    assert(!strcmp(a.s, z.s));
    free(a.s);
    free(z.s);
    s = make(&other, "Body", "", 1, "paragraph", 0, 0);
    prop(s, P_ALIGN, "right");
    check(&other, &b, 0, P_ALIGN, "right");
    check(&d, &b, 0, P_ALIGN, "center");
    doc_free(&other);
    doc_free(&d);
    s = make(&d, "Body", "", 1, "paragraph", 0, 0);
    prop(s, P_ALIGN, "justify");
    check(&d, &b, 0, P_ALIGN, "justify");
    doc_free(&d);
    puts("Style cache revision, lifetime and inheritance checks passed");
    return 0;
}
