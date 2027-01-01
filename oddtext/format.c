/* ODF style indexing, inheritance, resolution and property editing. */
#include "oddtext.h"
#include "tabs.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>
#define X(ns,tag) ns "|" tag
#define TP X(NS_STY,"text-properties")
#define PP X(NS_STY,"paragraph-properties")
enum {
    V_FONT,
    V_SIZE,
    V_WEIGHT,
    V_ITALIC,
    V_UNDER,
    V_COLOUR,
    V_ALIGN,
    V_LENGTH,
    V_LINE,
    V_BREAK,
    V_KEEP,
    V_COUNT,
    V_TABS,
    V_POSITION
};
const PropDef propdefs[P_N] = {
    {"Font family", TP, X(NS_STY, "font-name"), V_FONT, 0},
    {"Font size", TP, X(NS_FO, "font-size"), V_SIZE, 0},
    {"Weight", TP, X(NS_FO, "font-weight"), V_WEIGHT, 0},
    {"Font style", TP, X(NS_FO, "font-style"), V_ITALIC, 0},
    {"Underline", TP, X(NS_STY, "text-underline-style"), V_UNDER, 0},
    {"Text colour", TP, X(NS_FO, "color"), V_COLOUR, 0},
    {"Background", TP, X(NS_FO, "background-color"), V_COLOUR, 0},
    {"Alignment", PP, X(NS_FO, "text-align"), V_ALIGN, 1},
    {"Left margin", PP, X(NS_FO, "margin-left"), V_LENGTH, 1},
    {"Right margin", PP, X(NS_FO, "margin-right"), V_LENGTH, 1},
    {"First-line indent", PP, X(NS_FO, "text-indent"), V_LENGTH, 1},
    {"Space before", PP, X(NS_FO, "margin-top"), V_LENGTH, 1},
    {"Space after", PP, X(NS_FO, "margin-bottom"), V_LENGTH, 1},
    {"Line spacing", PP, X(NS_FO, "line-height"), V_LINE, 1},
    {"Break before", PP, X(NS_FO, "break-before"), V_BREAK, 1},
    {"Break after", PP, X(NS_FO, "break-after"), V_BREAK, 1},
    {"Keep with next", PP, X(NS_FO, "keep-with-next"), V_KEEP, 1},
    {"Keep together", PP, X(NS_FO, "keep-together"), V_KEEP, 1},
    {"Orphan lines", PP, X(NS_FO, "orphans"), V_COUNT, 1},
    {"Widow lines", PP, X(NS_FO, "widows"), V_COUNT, 1},
    {"Tab interval", PP, X(NS_STY, "tab-stop-distance"), V_LENGTH, 1},
    {"Tab stops", PP, TAB_KEY, V_TABS, 1},
    {"Strikethrough", TP, X(NS_STY, "text-line-through-style"), V_UNDER, 0},
    {"Text position", TP, X(NS_STY, "text-position"), V_POSITION, 0}
};

/* Compare two non-null strings for equality. */
static int eq(const char *a, const char *b)
{
    return !strcmp(a, b);
}

/* Check whether a style belongs to the active source revision. */
int style_in_source(Doc *doc, const Style *style)
{
    return (style->part != 0 || style->generated || style->source == doc->source) && style_active(doc,
        style->version);
}

/* Check whether a font face belongs to the active source revision. */
int face_in_source(Doc *doc, const Face *face)
{
    return (face->part != 0 || face->generated || face->source == doc->source) && style_active(doc,
        face->version);
}

/* Test whether a style is visible in the current revision. */
int style_active(Doc *doc, size_t version)
{
    size_t v = doc->version;
    if (!version)
        return 1;
    while (v) {
        if (v == version)
            return 1;
        v = doc->versions[v - 1].prev;
    }
    return 0;
}

/* Return the active styles.xml buffer and its length. */
const char *style_xml(Doc *doc, size_t *len)
{
    if (doc->version) {
        StyleVersion *v = &doc->versions[doc->version - 1];
        *len = v->len;
        return v->xml;
    }
    *len = doc->styles_len;
    return doc->styles_xml;
}

/* Index only the active catalogue, never the authoritative XML or history.
 * Entries hold one-based catalogue indices, including deletion tombstones.
 * A single active-document cache suffices for the single-threaded editor;
 * switching to a clipboard document simply discards the previous index. */
#define STYLE_INDEX_MAX 8192
#define RESOLVE_SLOTS 256
#define SUMMARY_SLOTS 32
#define SUMMARY_BYTES 512
typedef struct {
    size_t part[2];
} StyleSlot;
typedef struct {
    size_t paragraph;
    unsigned path;
    int id, valid;
    Resolved value;
} ResolveSlot;
typedef struct {
    size_t paragraph;
    unsigned path;
    int heading, detail, valid;
    size_t len;
    char text[SUMMARY_BYTES];
} SummarySlot;
static Doc *cache_doc;
static size_t cache_ns, cache_nf, cache_source, cache_version;
static int cache_dirty = 1, cache_enabled = -1;
static StyleSlot *style_index;
static size_t index_cap, index_size;
static ResolveSlot resolved_cache[RESOLVE_SLOTS];
static SummarySlot summary_cache[SUMMARY_SLOTS];

/* Called at document lifetime boundaries (including reuse of a Doc address). */
void style_cache_forget(Doc *doc)
{
    if (cache_doc == doc) {
        free(style_index);
        style_index = NULL;
        index_cap = index_size = 0;
        cache_doc = NULL;
        cache_dirty = 1;
    }
}

static unsigned style_hash(const char *name, const char *family)
{
    unsigned h = 2166136261u;
    while (*name)
        h = (h ^ (unsigned char)*name++) * 16777619u;
    h *= 16777619u;
    while (*family)
        h = (h ^ (unsigned char)*family++) * 16777619u;
    return h;
}

static StyleSlot *index_slot(Doc *doc, const char *name, const char *family)
{
    size_t at = style_hash(name, family) & (index_size - 1);
    for (;;) {
        StyleSlot *slot = &style_index[at];
        size_t i = slot->part[0] ? slot->part[0] : slot->part[1];
        if (!i || (eq(doc->styles[i - 1].name, name) &&
                   eq(doc->styles[i - 1].family, family)))
            return slot;
        at = (at + 1) & (index_size - 1);
    }
}

/* The catalogue is append-only; a revision or source switch changes which
 * records are visible. Property and face changes can invalidate borrowed
 * pointers. Existing inline paths are immutable even when their array grows. */
static int cache_prepare(Doc *doc)
{
    size_t i, cap = 16;
    if (cache_enabled < 0) {
        const char *no_cache = getenv("ODDTEXT_NOSTYLECACHE");
        cache_enabled = !(no_cache && *no_cache && strcmp(no_cache, "0"));
    }
    if (!cache_enabled)
        return 0;
    if (!cache_dirty && cache_doc == doc && cache_ns == doc->ns &&
        cache_nf == doc->nf && cache_source == doc->source &&
        cache_version == doc->version)
        return index_size != 0;
    cache_doc = doc;
    cache_ns = doc->ns;
    cache_nf = doc->nf;
    cache_source = doc->source;
    cache_version = doc->version;
    cache_dirty = 0;
    index_size = 0;
    memset(resolved_cache, 0, sizeof resolved_cache);
    memset(summary_cache, 0, sizeof summary_cache);
    /* Bound memory use on small machines; large catalogues retain the
     * original linear implementation rather than exhausting memory. */
    if (doc->ns > STYLE_INDEX_MAX / 2)
        return 0;
    while (cap < doc->ns * 2)
        cap *= 2;
    if (cap > index_cap) {
        StyleSlot *p = realloc(style_index, cap * sizeof *p);
        if (!p)
            return 0;
        style_index = p;
        index_cap = cap;
    }
    index_size = cap;
    memset(style_index, 0, cap * sizeof *style_index);
    for (i = 0; i < doc->ns; i++) {
        Style *s = &doc->styles[i];
        if (!style_in_source(doc, s))
            continue;
        if (s->part < 0 || s->part > 1) {
            index_size = 0;
            return 0;
        }
        index_slot(doc, s->name, s->family)->part[s->part] = i + 1;
    }
    return 1;
}

/* Locate the most recent definition (or tombstone) in a specific part. */
static Style *find_part_linear(Doc *doc, const char *name, const char *family, int part)
{
    size_t i = doc->ns;
    Style *fallback = NULL;
    int shared_seen = 0;
    while (i--) {
        Style *style = &doc->styles[i];
        if (!style_in_source(doc, style) || !eq(style->name, name) || !eq(style->family, family))
            continue;
        if (style->part == part)
            return style->deleted ? NULL : style;
        if (!shared_seen) {
            shared_seen = 1;
            if (!style->deleted)
                fallback = style;
        }
    }
    return part == 0 ? fallback : NULL;
}


/* Content definitions shadow shared ones, even when the newest matching
 * definition is a tombstone. Part-specific requests do not cross parts. */
static Style *find_part(Doc *doc, const char *name, const char *family, int part)
{
    size_t i;
    StyleSlot *slot;
    if (part < 0 || part > 1 || !cache_prepare(doc))
        return find_part_linear(doc, name, family, part);
    slot = index_slot(doc, name, family);
    i = slot->part[part];
    if (!i && part == 0)
        i = slot->part[1];
    return i && !doc->styles[i - 1].deleted ? &doc->styles[i - 1] : NULL;
}

Style *style_find(Doc *doc, const char *name, const char *family)
{
    return find_part(doc, name, family, 0);
}

/* Create and initialise a style record in the document index. */
Style *style_make(Doc *doc, const char *name, const char *parent, const char *family)
{
    Style *style;
    cache_dirty = 1;
    if (doc->ns == doc->cs) {
        doc->cs = doc->cs ? doc->cs * 2 : 32;
        doc->styles = xrealloc(doc->styles, doc->cs * sizeof *doc->styles);
    }
    style = &doc->styles[doc->ns++];
    memset(style, 0, sizeof *style);
    style->name = xs(name);
    style->parent = xs(parent);
    style->family = xs(family);
    style->display = xs("");
    style->align = -1;
    return style;
}

/* Map a formatting property to its display bit when applicable. */
static void bit(Style *style, unsigned b, int on)
{
    style->mask |= b;
    if (on)
        style->bits |= b;
    else
        style->bits &= ~b;
}

/* Record a property in a style definition. */
void style_property(Style *style, const char *elem, const char *key, const char *v)
{
    size_t i;
    Property *property;
    cache_dirty = 1;
    for (i = 0; i < style->nprop; i++)
        if (eq(style->prop[i].element, elem) && eq(style->prop[i].key, key))
            break;
    if (i == style->nprop) {
        if (style->nprop == style->cprop) {
            style->cprop = style->cprop ? style->cprop * 2 : 8;
            style->prop = xrealloc(style->prop, style->cprop * sizeof *style->prop);
        }
        property = &style->prop[style->nprop++];
        property->element = xs(elem);
        property->key = xs(key);
        property->value = NULL;
    } else
        property = &style->prop[i];
    free(property->value);
    property->value = xs(v);
    if (eq(elem, TP)) {
        if (eq(key, propdefs[P_WEIGHT].key))
            bit(style, BOLD, eq(v, "bold") || atoi(v) >= 600);
        else if (eq(key, propdefs[P_ITALIC].key))
            bit(style, ITALIC, eq(v, "italic") || eq(v, "oblique"));
        else if (eq(key, propdefs[P_UNDER].key))
            bit(style, UNDER, !eq(v, "none"));
        else if (eq(key, propdefs[P_STRIKE].key))
            bit(style, STRIKE, !eq(v, "none"));
    } else if (eq(elem, PP) && eq(key, propdefs[P_ALIGN].key))
        style->align = eq(v, "center") ? 1 : eq(v, "end") || eq(v, "right") ? 2 : eq(v, "justify") ? 3 : 0;
}

/* Record a font-face declaration in the document index. */
void face_add(Doc *doc, const char *name, const char *family, int part, int generated)
{
    Face *face;
    cache_dirty = 1;
    if (doc->nf == doc->cf) {
        doc->cf = doc->cf ? doc->cf * 2 : 16;
        doc->faces = xrealloc(doc->faces, doc->cf * sizeof *doc->faces);
    }
    face = &doc->faces[doc->nf++];
    face->name = xs(name);
    face->family = xs(family);
    face->part = part;
    face->generated = generated;
    face->version = 0;
    face->source = part == 0 && !generated ? doc->source : 0;
}

/* Resolve a font face name to its declared family. */
const char *face_family(Doc *doc, const char *name, int part)
{
    size_t i = doc->nf;
    const char *v = NULL;
    while (i--) {
        Face *face = &doc->faces[i];
        if (face_in_source(doc, face) && eq(face->name, name)) {
            if (face->part == part)
                return *face->family ? face->family : name;
            if (!v)
                v = *face->family ? face->family : name;
        }
    }
    return part == 0 ? v : NULL;
}

/* Find a property in a style definition. */
static Property *property(Style *style, const char *elem, const char *key)
{
    size_t i;
    for (i = 0; i < style->nprop; i++)
        if (eq(style->prop[i].element, elem) && eq(style->prop[i].key, key))
            return &style->prop[i];
    return NULL;
}

/* Reset the exact local property, including its alternate font-family
 * encoding, rather than replacing it with an application default. */
static int property_matches(const Property *p, int id)
{
    return eq(p->element, propdefs[id].element) &&
        (eq(p->key, propdefs[id].key) || (id == P_FONT && eq(p->key, X(NS_FO, "font-family"))));
}

int style_has_local(const Style *style, int id)
{
    size_t i;
    if (!style || id < 0 || id >= P_N)
        return 0;
    for (i = 0; i < style->nprop; i++)
        if (property_matches(&style->prop[i], id))
            return 1;
    return 0;
}

/* Convert a supported font-size value to points. */
static double points(const char *s, int *ok)
{
    char *e;
    double v = strtod(s, &e);
    *ok = 1;
    if (e == s || !isfinite(v)) {
        *ok = 0;
        return 0;
    }
    if (eq(e, "pt"))
        return v;
    if (eq(e, "in"))
        return v * 72;
    if (eq(e, "cm"))
        return v * 72 / 2.54;
    if (eq(e, "mm"))
        return v * 72 / 25.4;
    if (eq(e, "pc"))
        return v * 12;
    *ok = 0;
    return 0;
}

/* Resolve a property through a style's inheritance chain. */
static void apply(Doc *doc, Style *style, int id, Resolved *resolved, int depth)
{
    Property *p;
    if (!style || depth > 64) {
        if (depth > 64)
            resolved->unresolved = 1;
        return;
    }
    if (*style->parent) {
        Style *parent = find_part(doc, style->parent, style->family, style->part);
        if (parent && parent != style)
            apply(doc, parent, id, resolved, depth + 1);
        else
            resolved->unresolved = 1;
    }
    p = property(style, propdefs[id].element, propdefs[id].key);
    if (!p && id == P_FONT)
        p = property(style, TP, X(NS_FO, "font-family"));
    if (!p)
        return;
    resolved->source = style;
    resolved->property = p;
    resolved->value = p->value;
    if (id == P_FONT && eq(p->key, X(NS_STY, "font-name"))) {
        const char *f = face_family(doc, p->value, style->part);
        if (f)
            resolved->value = f;
        else
            resolved->unresolved = 1;
    }
    if (id == P_FONT && resolved->value) {
        size_t n = strlen(resolved->value);
        if (n >= 2 && ((resolved->value[0] == '\'' && resolved->value[n - 1] == '\'') || (resolved->value[0] == '"' &&
                    resolved->value[n - 1] == '"'))
            && n - 2 < sizeof resolved->display) {
            memcpy(resolved->display, resolved->value + 1, n - 2);
            resolved->display[n - 2] = 0;
        } else
            resolved->display[0] = 0;
    }
    if (id == P_SIZE) {
        int ok = 0;
        double pnt = points(p->value, &ok);
        char *e;
        double v = strtod(p->value, &e);
        if (ok) {
            resolved->absolute = 1;
            resolved->points = pnt;
        } else if (e != p->value && eq(e, "%") && resolved->absolute)
            resolved->points *= v / 100;
        else
            resolved->absolute = 0;
    }
}

/* Resolve a property through nested inline formatting paths. */
static void apply_path(Doc *doc, unsigned path, int id, Resolved *resolved, int depth)
{
    if (!path || depth > 256)
        return;
    apply_path(doc, doc->paths[path].parent, id, resolved, depth + 1);
    {
        Style *style = style_find(doc, doc->paths[path].name, "text");
        if (style)
            apply(doc, style, id, resolved, 0);
        else if (*doc->paths[path].name)
            resolved->unresolved = 1;
    }
}

/* Resolve effective formatting for a block and inline path. */
Resolved style_resolve(Doc *doc, const Block *block, unsigned path, int id)
{
    Resolved resolved;
    Style *s, *paragraph;
    ResolveSlot *slot = NULL;
    size_t key = 0;
    if (id < 0 || id >= P_N) {
        memset(&resolved, 0, sizeof resolved);
        return resolved;
    }
    paragraph = *block->style ? style_find(doc, block->style, "paragraph") : NULL;
    if (cache_prepare(doc)) {
        /* All absent nonempty paragraph names resolve identically (including
         * the unresolved flag). The default paragraph is a different key. */
        key = paragraph ? (size_t)(paragraph - doc->styles) + 1 :
            *block->style ? NO_NODE : 0;
        if (propdefs[id].para)
            path = 0;
        slot = &resolved_cache[(key * 67u + path * 31u + (unsigned)id)
            & (RESOLVE_SLOTS - 1)];
        if (slot->valid && slot->paragraph == key && slot->path == path && slot->id == id)
            return slot->value;
    }
    memset(&resolved, 0, sizeof resolved);
    if (!propdefs[id].para) {
        s = style_find(doc, "", "text");
        if (s)
            apply(doc, s, id, &resolved, 0);
    }
    s = style_find(doc, "", "paragraph");
    if (s)
        apply(doc, s, id, &resolved, 0);
    if (*block->style) {
        if (paragraph)
            apply(doc, paragraph, id, &resolved, 0);
        else
            resolved.unresolved = 1;
    }
    if (!propdefs[id].para)
        apply_path(doc, path, id, &resolved, 0);
    if (id == P_SIZE && resolved.absolute)
        snprintf(resolved.display, sizeof resolved.display, "%.6gpt", resolved.points);
    if (slot) {
        slot->paragraph = key;
        slot->path = path;
        slot->id = id;
        slot->value = resolved;
        slot->valid = 1;
    }
    return resolved;
}

/* Find the shared named style beneath automatic formatting. */
const char *style_named_base(Doc *doc, const char *name, const char *family)
{
    Style *style = style_find(doc, name, family);
    int n = 0;
    while (style && style->automatic && *style->parent && n++ < 64) {
        Style *p = find_part(doc, style->parent, style->family, style->part);
        if (p == style)
            return NULL;
        style = p;
    }
    return style && style->part == 1 && !style->automatic && *style->name ? style->name : NULL;
}

/* Resolve a property in the selected shared style scope. */
Resolved style_named_resolve(Doc *doc, const char *name, const char *family, int id)
{
    Resolved resolved;
    Style *style;
    memset(&resolved, 0, sizeof resolved);
    if (id < 0 || id >= P_N)
        return resolved;
    style = find_part(doc, "", family, 1);
    if (style)
        apply(doc, style, id, &resolved, 0);
    if (*name) {
        style = find_part(doc, name, family, 1);
        if (style)
            apply(doc, style, id, &resolved, 0);
        else
            resolved.unresolved = 1;
    }
    if (id == P_SIZE && resolved.absolute)
        snprintf(resolved.display, sizeof resolved.display, "%.6gpt", resolved.points);
    return resolved;
}

/* Return the human-readable name of a style. */
const char *style_display(Doc *doc, const char *name, const char *family)
{
    Style *style = style_find(doc, name, family);
    int n = 0;
    if (!*name)
        return "Default";
    while (style && style->automatic && *style->parent && n++ < 32) {
        Style *p = find_part(doc, style->parent, style->family, style->part);
        if (!p || p == style)
            break;
        style = p;
    }
    return style && *style->display ? style->display : style ? style->name : name;
}

/* Format a resolved property's value for the inspector. */
static const char *rv(const Resolved *resolved)
{
    return *resolved->display ? resolved->display : resolved->value ? resolved->value : "(unspecified)";
}

/* Build a human-readable summary of effective formatting. */
static void summary_uncached(Doc *doc, const Block *block, unsigned path, Buf *out, int detail)
{
    Resolved font = style_resolve(doc, block, path, P_FONT), size = style_resolve(doc, block, path, P_SIZE),
             weight = style_resolve(doc,
                 block, path, P_WEIGHT), ital = style_resolve(doc, block, path, P_ITALIC), under = style_resolve(doc,
                 block,
                 path, P_UNDER), strike = style_resolve(doc, block, path, P_STRIKE), pos = style_resolve(doc, block, path,
                 P_POSITION), align = style_resolve(doc, block, path, P_ALIGN);
    if (path_atom(doc, path)) {
        str(out, "Protected inline object");
    } else if (path) {
        str(out, "Span ");
        str(out, style_display(doc, doc->paths[path].name, "text"));
    } else {
        if (block->heading)
            fmt(out, "H%d ", block->heading);
        str(out, style_display(doc, block->style, "paragraph"));
        if (detail && *block->style && !eq(style_display(doc, block->style, "paragraph"), block->style))
            fmt(out, " (%s)", block->style);
    }
    if (font.value)
        fmt(out, " | %s", rv(&font));
    if (size.value)
        fmt(out, " %s", rv(&size));
    if (weight.value && !eq(weight.value, "normal"))
        fmt(out, " | %s", weight.value);
    if (ital.value && !eq(ital.value, "normal"))
        fmt(out, " | %s", ital.value);
    if (under.value && !eq(under.value, "none"))
        str(out, " | underline");
    if (strike.value && !eq(strike.value, "none"))
        str(out, " | strike");
    if (pos.value && strcmp(pos.value, "0% 100%"))
        fmt(out, " | position %s", pos.value);
    if (!path && align.value)
        fmt(out, " | %s", align.value);
    if (font.unresolved || size.unresolved)
        str(out, " | unresolved");
}

/* Summaries are small and repetitive in Reveal Codes. Cache only known
 * paragraph names (an unknown name can be printed literally). Keep the
 * caller's existing output prefix separate from the cached description. */
void style_summary(Doc *doc, const Block *block, unsigned path, Buf *out, int detail)
{
    SummarySlot *slot = NULL;
    size_t key = 0, start = out->n;
    if (cache_prepare(doc)) {
        Style *paragraph = *block->style ? style_find(doc, block->style, "paragraph") : NULL;
        if (paragraph || !*block->style) {
            key = paragraph ? (size_t)(paragraph - doc->styles) + 1 : 0;
            slot = &summary_cache[(key * 67u + path * 31u + (unsigned)block->heading * 7u +
                (unsigned)detail) & (SUMMARY_SLOTS - 1)];
            if (slot->valid && slot->paragraph == key && slot->path == path &&
                slot->heading == block->heading && slot->detail == detail) {
                add(out, slot->text, slot->len);
                return;
            }
        }
    }
    summary_uncached(doc, block, path, out, detail);
    if (slot && out->n - start < sizeof slot->text) {
        slot->paragraph = key;
        slot->path = path;
        slot->heading = block->heading;
        slot->detail = detail;
        slot->len = out->n - start;
        if (slot->len)
            memcpy(slot->text, out->s + start, slot->len);
        slot->valid = 1;
    }
}

/* Check whether a value belongs to a supported set. */
static int oneof(const char *s, const char *list)
{
    size_t n = strlen(s);
    const char *p = list;
    while (*p) {
        const char *e = strchr(p, '|');
        size_t k = e ? (size_t)(e - p) : strlen(p);
        if (n == k && !strncmp(p, s, k))
            return 1;
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}

/* ODF text-position has a baseline shift followed by an optional size
 * percentage. Keyword super/sub use traditional approximate shifts for
 * native rendering; the actual ODF keyword is retained for other editors. */
int style_position(const char *value, double *rise, double *scale)
{
    const char *p = value;
    char *end;
    double r = 0, s = 100;
    if (!p) {
        *rise = 0;
        *scale = 1;
        return 1;
    }
    if (!strncmp(p, "super", 5) && (p[5] == 0 || p[5] == ' ')) {
        r = 33;
        p += 5;
    } else if (!strncmp(p, "sub", 3) && (p[3] == 0 || p[3] == ' ')) {
        r = -25;
        p += 3;
    } else {
        r = strtod(p, &end);
        if (end == p || *end != '%' || !isfinite(r) || r < -100 || r > 100)
            return 0;
        p = end + 1;
    }
    if (*p) {
        if (*p != ' ')
            return 0;
        while (*p == ' ')
            p++;
        s = strtod(p, &end);
        if (end == p || strcmp(end, "%") || !isfinite(s) || s < 10 || s > 200)
            return 0;
    }
    *rise = r / 100;
    *scale = s / 100;
    return 1;
}

/* Validate an editable style property's proposed value. */
int style_value_valid(int id, const char *value)
{
    int i, ok;
    double v;
    char *e;
    const PropDef *p;
    if (id < 0 || id >= P_N || !*value || strlen(value) > (id == P_TABS ? 512u : 128u))
        return 0;
    p = &propdefs[id];
    for (i = 0; value[i]; i++)
        if ((unsigned char) value[i] < 32 || (unsigned char) value[i] == 127)
            return 0;
    switch (p->kind) {
    case V_FONT:
        return !strchr(value, '\'') && !strchr(value, '"') && !strchr(value, ',');
    case V_SIZE:
        v = points(value, &ok);
        if (ok)
            return v > 0 && v <= 1000;
        v = strtod(value, &e);
        return e != value && eq(e, "%") && v > 0 && v <= 1000;
    case V_WEIGHT:
        return oneof(value, "normal|bold|100|200|300|400|500|600|700|800|900");
    case V_ITALIC:
        return oneof(value, "normal|italic|oblique");
    case V_UNDER:
        return oneof(value, "none|solid|dotted|dash|long-dash|dot-dash|dot-dot-dash|wave");
    case V_COLOUR:
        if (eq(value, "transparent") && id == P_BG)
            return 1;
        if (strlen(value) != 7 || value[0] != '#')
            return 0;
        for (i = 1; i < 7; i++)
            if (!isxdigit((unsigned char) value[i]))
                return 0;
        return 1;
    case V_ALIGN:
        return oneof(value, "start|end|left|right|center|justify");
    case V_LENGTH:
        v = points(value, &ok);
        return ok && v > -10000 && v < 10000 && (id == P_FIRST || id == P_LEFT || id == P_RIGHT ||
            (id == P_TAB_DISTANCE ? v > 0 : v >= 0));
    case V_LINE:
        if (eq(value, "normal"))
            return 1;
        v = points(value, &ok);
        if (ok)
            return v > 0 && v <= 1000;
        v = strtod(value, &e);
        return e != value && eq(e, "%") && v > 0 && v <= 1000;
    case V_BREAK:
        return oneof(value, "auto|page|column");
    case V_KEEP:
        return oneof(value, "auto|always");
    case V_POSITION:
        {
            double rise, scale;
            return style_position(value, &rise, &scale);
        }
    case V_TABS:
        {
            TabSet set;
            return tabs_parse(value, &set);
        }
    case V_COUNT:
        for (i = 0; value[i]; i++)
            if (!isdigit((unsigned char) value[i]))
                return 0;
        v = strtod(value, &e);
        return !*e && v >= 1 && v <= 100;
    }
    return 0;
}

/* Find or generate the font-face reference for a requested font family. */
static char *fontref(Doc *doc, const char *font)
{
    size_t i;
    char name[64];
    for (i = 0; i < doc->nf; i++) {
        const char *f = doc->faces[i].family;
        size_t n = strlen(f);
        if (doc->faces[i].version || !face_in_source(doc, &doc->faces[i]))
            continue;
        if (eq(f, font) || (n == strlen(font) + 2 && ((f[0] == '\'' && f[n - 1] == '\'') || (f[0] == '"' &&
                        f[n - 1] == '"'))
                && !strncmp(f + 1, font, n - 2)))
            return xs(doc->faces[i].name);
    }
    do {
        snprintf(name, sizeof name, "Oddtext_Font_%u", ++doc->serial);
    } while (face_family(doc, name, 0));
    {
        Buf buffer = {0};
        str(&buffer, "'");
        str(&buffer, font);
        str(&buffer, "'");
        face_add(doc, name, buffer.s, 0, 1);
        free(buffer.s);
    }
    return xs(name);
}

/* Generate a unique automatic style name. */
static void new_name(Doc *doc, char *name, size_t n, const char *family)
{
    size_t i;
    do {
        snprintf(name, n, "Oddtext_%s_%u", eq(family, "paragraph") ? "P" : "T", ++doc->serial);
        for (i = 0; i < doc->ns; i++)
            if (eq(doc->styles[i].name, name))
                break;
    } while (i < doc->ns);
}

/* Construct XML for a generated style definition. */
static void make_raw(Buf *raw, const char *name, const char *parent, const char *family, int id,
    const char *value)
{
    Buf buffer = {0}, b = {0};
    const char *el = xml_short(propdefs[id].element, &buffer), *key = xml_short(propdefs[id].key, &b);
    fmt(raw, "<style:style xmlns:style=\"" NS_STY "\" xmlns:fo=\"" NS_FO "\" style:name=\"%s\" style:family=\"%s\"",
        name, family);
    if (*parent) {
        str(raw, " style:parent-style-name=\"");
        escxml(raw, parent);
        str(raw, "\"");
    }
    if (id == P_TABS) {
        fmt(raw, "><%s>", el);
        tabs_emit(raw, value);
        fmt(raw, "</%s></style:style>", el);
        free(buffer.s);
        free(b.s);
        return;
    }
    fmt(raw, "><%s %s=\"", el, key);
    escxml(raw, value);
    str(raw, "\"");
    if (id == P_UNDER && !eq(value, "none"))
        str(raw, " style:text-underline-width=\"auto\" style:text-underline-color=\"font-color\"");
    str(raw, "/></style:style>");
    free(buffer.s);
    free(b.s);
}

/* Create or find an automatic style for an explicit property change. */
static Style *gen_style(Doc *doc, const char *family, const char *base, int id, const char *value, int clone)
{
    char name[80];
    char *v = value ? (id == P_FONT ? fontref(doc, value) : xs(value)) : NULL;
    Buf raw = {0};
    Style *style, *old = *base ? style_find(doc, base, family) : NULL;
    size_t i, old_index = old ? (size_t)(old - doc->styles) : NO_NODE;
    char *parent = xs(clone && old ? old->parent : base);
    if (!clone) {
        if (!v) {
            free(parent);
            return NULL;
        }
        for (i = 0; i < doc->ns; i++) {
            Style *q = &doc->styles[i];
            if (q->generated && style_find(doc, q->name, family) == q && eq(q->family, family) && eq(q->parent, parent) &&
                q->nprop == 1
                && eq(q->prop[0].key, propdefs[id].key) && eq(q->prop[0].value, v)) {
                free(v);
                free(parent);
                return q;
            }
        }
    }
    new_name(doc, name, sizeof name, family);
    if (clone) {
        char *reuse = NULL;
        if (!tree_clone_style(doc, base, family, name, propdefs[id].element, propdefs[id].key, v, &raw,
                &reuse)) {
            free(v);
            free(parent);
            return NULL;
        }
        if (reuse) {
            Style *existing = style_find(doc, reuse, family);
            free(reuse);
            if (existing) {
                free(v);
                free(parent);
                free(raw.s);
                return existing;
            }
        }
    } else
        make_raw(&raw, name, parent, family, id, v);
    style = style_make(doc, name, parent, family);
    style->part = 0;
    style->automatic = style->generated = 1;
    style->simple_overlay = !clone;
    style->raw = raw.s;
    if (clone && old_index != NO_NODE) {
        old = &doc->styles[old_index];
        for (i = 0; i < old->nprop; i++)
            if (v || !property_matches(&old->prop[i], id))
                style_property(style, old->prop[i].element, old->prop[i].key, old->prop[i].value);
    }
    if (v)
        style_property(style, propdefs[id].element, propdefs[id].key, v);
    free(v);
    free(parent);
    return style;
}

/* Apply a direct paragraph formatting property. */
int style_edit_para(Doc *doc, size_t idx, int id, const char *value)
{
    Block *block = &doc->b[idx];
    Style *old, *s;
    int clone = 0;
    if (block->ro || !block->style_safe) {
        err("Protected paragraph");
        return 0;
    }
    if (id < 0 || id >= P_N || (value && !style_value_valid(id, value))) {
        err("Invalid property value");
        return 0;
    }
    old = *block->style ? style_find(doc, block->style, "paragraph") : NULL;
    if (*block->style && !old) {
        err("Unresolved paragraph style; choose a known style first");
        return 0;
    }
    if (!value) {
        /* A named style or inherited value is not a local override. */
        if (!old || !old->automatic || !style_has_local(old, id))
            return 1;
        if (old->simple_overlay && old->nprop == 1)
            return doc_restyle(doc, idx, old->parent, block->heading);
    }
    if (old && old->automatic) {
        if (old->part != 0) {
            err("Automatic style is outside content.xml");
            return 0;
        }
        clone = 1;
    }
    s = gen_style(doc, "paragraph", block->style, id, value, clone);
    if (!s)
        return 0;
    if (!strcmp(block->style, s->name))
        return 1;
    return doc_restyle(doc, idx, s->name, block->heading);
}

/* Apply a direct character formatting property. */
unsigned style_edit_char(Doc *doc, unsigned path, int id, const char *value)
{
    Style *s;
    Buf buffer = {0};
    unsigned newpath;
    size_t i;
    if (id < 0 || id >= P_N || propdefs[id].para || !style_value_valid(id, value))
        return path;
    /* Replace a same-property generated outermost overlay rather than growing
       unbounded nesting on repeated toggles. Other style layers survive. */
    if (path) {
        s = style_find(doc, doc->paths[path].name, "text");
        if (s && s->generated && s->nprop == 1 && eq(s->prop[0].key, propdefs[id].key))
            path = doc->paths[path].parent;
    }
    s = gen_style(doc, "text", "", id, value, 0);
    if (!s)
        return path;
    str(&buffer, "<text:span xmlns:text=\"" NS_TXT "\" text:style-name=\"");
    escxml(&buffer, s->name);
    str(&buffer, "\">");
    newpath = pathadd(doc, path, buffer.s, "</text:span>", s->name);
    free(buffer.s);
    (void) i;
    return newpath;
}

/* Reset one property through the automatic inline style layers while
 * keeping named styles and independent character formatting. Path markup
 * is canonical text:span; imported spans with extra attributes are locked
 * by the projection. */
static int reset_char_path(Doc *doc, unsigned path, int id, unsigned *result, int depth)
{
    unsigned parent;
    Style *style;
    const char *name;
    Buf open = {0};
    if (!path) {
        *result = 0;
        return 1;
    }
    if (depth > 256 || path >= doc->np || doc->paths[path].atom) {
        err("Protected inline structure");
        return 0;
    }
    if (!reset_char_path(doc, doc->paths[path].parent, id, &parent, depth + 1))
        return 0;
    name = doc->paths[path].name;
    style = *name ? style_find(doc, name, "text") : NULL;
    if (*name && !style) {
        err("Unresolved character style");
        return 0;
    }
    if (style && style->automatic && style_has_local(style, id)) {
        if (style->part != 0) {
            err("Automatic style is outside content.xml");
            return 0;
        }
        if (style->simple_overlay && style->nprop == 1 && !*style->parent) {
            *result = parent;
            return 1;
        }
        style = gen_style(doc, "text", name, id, NULL, 1);
        if (!style)
            return 0;
        name = style->name;
    }
    if (parent == doc->paths[path].parent && !strcmp(name, doc->paths[path].name)) {
        *result = path;
        return 1;
    }
    str(&open, "<text:span xmlns:text=\"" NS_TXT "\" text:style-name=\"");
    escxml(&open, name);
    str(&open, "\">");
    *result = pathadd(doc, parent, open.s, "</text:span>", name);
    free(open.s);
    return 1;
}

int style_reset_char(Doc *doc, unsigned path, int id, unsigned *result)
{
    if (id < 0 || id >= P_N || propdefs[id].para) {
        err("Not a character property");
        return 0;
    }
    return reset_char_path(doc, path, id, result, 0);
}

/* Copy effective, supported formatting without importing source-specific
 * names, inheritance chains or references. One independent automatic style
 * per distinct property set. Unspecified font and size remain unspecified.
 * Explicit normal weight/style and no underline prevent destination defaults
 * from accidentally emphasis-formatting an unformatted source run. */
char *style_transfer(Doc *dst, Doc *src, const Block *block, unsigned path,
    int para, int *approx)
{
    const char *family = para ? "paragraph" : "text";
    const char *defaults[P_N] = {
        NULL,
        NULL,
        "normal",
        "normal",
        "none",
        "#000000",
        "transparent",
        "start",
        "0pt",
        "0pt",
        "0pt",
        "0pt",
        "0pt",
        "normal",
        "auto",
        "auto",
        NULL,
        NULL,
        NULL,
        NULL,
        "36pt",
        "none",
        "none",
        "0% 100%"
    };
    char *values[P_N] = {0};
    size_t i, j, count = 0;
    int pass, id;
    char name[80], *result = NULL;
    Buf raw = {0};
    Style *style;
    for (id = 0; id < P_N; id++) {
        Resolved r;
        const char *v;
        if (!para && propdefs[id].para)
            continue;
        r = style_resolve(src, block, path, id);
        v = r.value;
        if (r.unresolved)
            *approx = 1;
        if (id == P_FONT && *r.display)
            v = r.display;
        if (id == P_SIZE && v) {
            if (r.absolute)
                v = r.display;
            else {
                v = NULL;
                *approx = 1;
            }
        }
        if (v && !style_value_valid(id, v)) {
            v = NULL;
            *approx = 1;
        }
        if (!v)
            v = defaults[id];
        if (v) {
            values[id] = xs(v);
            count++;
        }
    }
    /* Use fo:font-family directly: no face-name collision or imported font
     * resource. This is standard ODF and already resolved by Oddtext. */
    for (i = 0; i < dst->ns; i++) {
        Style *q = &dst->styles[i];
        if (!q->transferred || *q->parent || !eq(q->family, family) ||
            q->nprop != count || !style_in_source(dst, q))
            continue;
        for (id = 0; id < P_N; id++) {
            Property *p;
            if (!values[id])
                continue;
            p = property(q, propdefs[id].element,
                id == P_FONT ? X(NS_FO, "font-family") : propdefs[id].key);
            if (!p || !eq(p->value, values[id]))
                break;
        }
        if (id == P_N) {
            result = xs(q->name);
            goto done;
        }
    }
    new_name(dst, name, sizeof name, family);
    fmt(&raw, "<style:style xmlns:style=\"" NS_STY "\" xmlns:fo=\"" NS_FO "\" style:name=\"%s\" style:family=\"%s\">", name,
        family);
    /* Paragraph properties precede text properties in ODF. */
    for (pass = 1; pass >= 0; pass--) {
        const char *element = pass ? "style:paragraph-properties" : "style:text-properties";
        int any = 0;
        for (id = 0; id < P_N; id++)
            if (values[id] && propdefs[id].para == pass)
                any = 1;
        if (!any)
            continue;
        fmt(&raw, "<%s", element);
        for (id = 0; id < P_N; id++) {
            Buf tmp = {0};
            const char *key;
            if (!values[id] || propdefs[id].para != pass || id == P_TABS)
                continue;
            key = xml_short(id == P_FONT ? X(NS_FO, "font-family") : propdefs[id].key, &tmp);
            fmt(&raw, " %s=\"", key);
            escxml(&raw, values[id]);
            str(&raw, "\"");
            if (id == P_UNDER && strcmp(values[id], "none"))
                str(&raw, " style:text-underline-width=\"auto\" style:text-underline-color=\"font-color\"");
            free(tmp.s);
        }
        if (pass && values[P_TABS]) {
            str(&raw, ">");
            tabs_emit(&raw, values[P_TABS]);
            fmt(&raw, "</%s>", element);
        } else
            str(&raw, "/>");
    }
    str(&raw, "</style:style>");
    style = style_make(dst, name, "", family);
    style->part = 0;
    style->automatic = style->generated = style->transferred = 1;
    style->raw = raw.s;
    for (j = 0; j < P_N; j++)
        if (values[j])
            style_property(style, propdefs[j].element,
                j == P_FONT ? X(NS_FO, "font-family") : propdefs[j].key, values[j]);
    result = xs(name);
done:
    for (id = 0; id < P_N; id++)
        free(values[id]);
    return result;
}

/* Store a new immutable shared-style XML revision. */
int doc_style_revision(Doc *doc, Buf *xml)
{
    if (doc->tracked) {
        err("Tracked-change documents are protected");
        return 0;
    }
    if (xml->n > MAX_XML || doc->version_bytes + xml->n > 4 * 1024 * 1024) {
        err("Named style history memory limit reached; save and reopen");
        return 0;
    }
    if (!doc_validate_xml(xml->s, xml->n))
        return 0;
    if (doc->nv == doc->cv) {
        doc->cv = doc->cv ? doc->cv * 2 : 16;
        doc->versions = xrealloc(doc->versions, doc->cv * sizeof *doc->versions);
    }
    doc->versions[doc->nv++] = (StyleVersion){doc->version, xml->s, xml->n};
    doc->version_bytes += xml->n;
    doc->version = doc->nv;
    xml->s = NULL;
    xml->n = xml->cap = 0;
    return 1;
}

/* Edit a property of a shared named or default style. */
int style_edit_named(Doc *doc, const char *name, const char *family, int id, const char *value)
{
    Style *old = find_part(doc, name, family, 1), *s;
    size_t oldidx, i, version;
    Buf xml = {0}, quoted = {0};
    char *v = NULL, *parent, *display;
    int addface = 0;
    if (doc->tracked) {
        err("Tracked-change documents are protected");
        return 0;
    }
    if ((!old && (*name || !eq(family, "paragraph"))) || (old && (old->automatic || old->part != 1))) {
        err("Choose a shared style in styles.xml");
        return 0;
    }
    if (id < 0 || id >= P_N || (value && !style_value_valid(id, value)) || (!eq(family, "paragraph") &&
            propdefs[id].para)) {
        err("Invalid property for this style");
        return 0;
    }
    if (!value && !style_has_local(old, id)) {
        err("Property is already inherited");
        return 0;
    }
    oldidx = old ? (size_t)(old - doc->styles) : NO_NODE;
    if (value && id == P_FONT) {
        char newface[80];
        str(&quoted, "'");
        str(&quoted, value);
        str(&quoted, "'");
        for (i = 0; i < doc->nf; i++)
            if (doc->faces[i].part == 1 && style_active(doc, doc->faces[i].version) && (eq(doc->faces[i].family, value) ||
                    eq(doc->faces[i].family,
                        quoted.s))) {
                v = xs(doc->faces[i].name);
                break;
            }
        if (!v) {
            do {
                snprintf(newface, sizeof newface, "Oddtext_Font_%u", ++doc->serial);
            } while (face_family(doc, newface, 0));
            v = xs(newface);
            addface = 1;
        }
    } else if (value)
        v = xs(value);
    if (!tree_edit_named(doc, name, family, propdefs[id].element, propdefs[id].key, v, &xml))
        goto fail;
    if (addface && !tree_insert_face(&xml, v, quoted.s)) {
        err("Could not insert font declaration in styles.xml");
        goto fail;
    }
    if (!doc_style_revision(doc, &xml))
        goto fail;
    version = doc->version;
    old = oldidx == NO_NODE ? NULL : &doc->styles[oldidx];
    parent = xs(old ? old->parent : "");
    display = xs(old ? old->display : "");
    /* name/family are separately allocated, valid across realloc */
    s = style_make(doc, name, parent, family);
    free(parent);
    free(s->display);
    s->display = display;
    s->part = 1;
    s->version = version;
    old = oldidx == NO_NODE ? NULL : &doc->styles[oldidx];
    for (i = 0; old && i < old->nprop; i++)
        if (value || !property_matches(&old->prop[i], id))
            style_property(s, old->prop[i].element, old->prop[i].key, old->prop[i].value);
    if (v)
        style_property(s, propdefs[id].element, propdefs[id].key, v);
    if (addface) {
        face_add(doc, v, quoted.s, 1, 0);
        doc->faces[doc->nf - 1].version = version;
    }
    free(v);
    free(quoted.s);
    return 1;
fail:
    free(xml.s);
    free(v);
    free(quoted.s);
    return 0;
}

/* Rename a common style's visible label, or remove an unused definition.
 * A tombstone shadows the deleted record only in this history branch,
 * allowing ordinary undo/redo without changing existing style identities. */
int style_manage_named(Doc *doc, const char *name, const char *family, const char *label)
{
    Style *old = find_part(doc, name, family, 1), *s;
    size_t i, idx;
    Buf xml = {0};
    if (doc->tracked || !*name || !old || old->automatic || style_find(doc, name, family) != old) {
        err("Choose an unambiguous common named style");
        return 0;
    }
    idx = old - doc->styles;
    if (label) {
        if (!*label || strlen(label) > 80 || strspn(label, " ") == strlen(label)) {
            err("Enter a style name of 1-80 bytes");
            return 0;
        }
        for (i = 0; label[i]; i++)
            if ((unsigned char) label[i] < 32 || label[i] == 127) {
                err("Invalid style name");
                return 0;
            }
        for (i = 0; i < doc->ns; i++) {
            s = &doc->styles[i];
            if (s != old && eq(s->family, family) && style_find(doc, s->name, family) == s &&
                (eq(s->name, label) || eq(s->display, label))) {
                err("A style with that name already exists");
                return 0;
            }
        }
    }
    if (!tree_manage_named(doc, name, family, label, &xml) || !doc_style_revision(doc, &xml)) {
        free(xml.s);
        return 0;
    }
    s = style_make(doc, name, old->parent, family);
    old = &doc->styles[idx];
    free(s->display);
    s->display = xs(label ? label : old->display);
    s->part = 1;
    s->version = doc->version;
    s->deleted = label == NULL;
    if (label)
        for (i = 0; i < old->nprop; i++)
            style_property(s, old->prop[i].element, old->prop[i].key, old->prop[i].value);
    return 1;
}

/* Insert a common style in styles.xml without rebuilding existing styles.
 * The name is a stable XML token derived from the user-facing label.
 * The new style participates in the same version history as shared edits. */
int style_create_named(Doc *doc, const char *label, const char *family, const char *parent)
{
    Buf name = {0}, decl = {0}, xml = {0};
    XmlTree tree;
    Style *s;
    const char *src;
    size_t len, i, root = NO_NODE, group = NO_NODE, at = NO_NODE;
    int ok = 0;
    memset(&tree, 0, sizeof tree);
    if (doc->tracked) {
        err("Tracked-change documents are protected");
        return 0;
    }
    if (!*label || strlen(label) > 80 || (!eq(family, "paragraph") && !eq(family, "text"))) {
        err("Enter a style name of 1-80 bytes");
        return 0;
    }
    if (!((label[0] >= 'A' && label[0] <= 'Z') || (label[0] >= 'a' && label[0] <= 'z') || label[0] == '_'))
        str(&name, "Oddtext_");
    for (i = 0; label[i]; i++) {
        unsigned char c = (unsigned char) label[i];
        if (c < 32 || c == 127) {
            err("Invalid style name");
            goto done;
        }
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
            c == '.')
            add(&name, label + i, 1);
        else
            fmt(&name, "_%02x_", (unsigned) c);
    }
    for (i = 0; i < doc->ns; i++) {
        s = &doc->styles[i];
        if (eq(s->family, family) && style_find(doc, s->name, family) == s && (eq(s->name, name.s) || eq(s->display,
                    label))) {
            err("A style with that name already exists");
            goto done;
        }
    }
    if (*parent) {
        s = style_find(doc, parent, family);
        if (!s || s->part != 1 || s->automatic) {
            err("Parent must be a common named style in the same family");
            goto done;
        }
    }
    src = style_xml(doc, &len);
    if (!tree_parse(&tree, 1, "styles.xml", src, len) || tree.limited) {
        err("Cannot safely inspect styles.xml");
        goto done;
    }
    for (i = 0; i < tree.count; i++)
        if (tree_is(&tree, i, X(NS_OFF, "document-styles"))) {
            root = i;
            break;
        }
    if (root == NO_NODE || tree.n[root].close_start < tree.n[root].open_end) {
        err("Unsupported styles.xml root");
        goto done;
    }
    for (i = tree.n[root].first; i != NO_NODE; i = tree.n[i].next) {
        if (tree_is(&tree, i, X(NS_OFF, "styles"))) {
            group = i;
            break;
        }
        if (at == NO_NODE && (tree_is(&tree, i, X(NS_OFF, "automatic-styles")) || tree_is(&tree, i, X(NS_OFF,
                        "master-styles"))))
            at = tree.n[i].start;
    }
    str(&decl, "<style:style xmlns:style=\"" NS_STY "\" style:name=\"");
    escxml(&decl, name.s);
    str(&decl, "\" style:display-name=\"");
    escxml(&decl, label);
    fmt(&decl, "\" style:family=\"%s\"", family);
    if (*parent) {
        str(&decl, " style:parent-style-name=\"");
        escxml(&decl, parent);
        str(&decl, "\"");
    }
    str(&decl, "/>");
    if (group != NO_NODE) {
        XmlNode *node = &tree.n[group];
        add(&xml, src, node->close_start);
        if (node->close_start < node->open_end) {
            size_t a = node->start + 1, z = a;
            while (src[z] && !isspace((unsigned char) src[z]) && src[z] != '/' && src[z] != '>')
                z++;
            str(&xml, ">");
            str(&xml, decl.s);
            str(&xml, "</");
            add(&xml, src + a, z - a);
            str(&xml, ">");
            add(&xml, src + node->end, len - node->end);
        } else {
            str(&xml, decl.s);
            add(&xml, src + node->close_start, len - node->close_start);
        }
    } else {
        if (at == NO_NODE)
            at = tree.n[root].close_start;
        add(&xml, src, at);
        str(&xml, "<office:styles xmlns:office=\"" NS_OFF "\">");
        str(&xml, decl.s);
        str(&xml, "</office:styles>");
        add(&xml, src + at, len - at);
    }
    if (!doc_style_revision(doc, &xml))
        goto done;
    s = style_make(doc, name.s, parent, family);
    free(s->display);
    s->display = xs(label);
    s->part = 1;
    s->version = doc->version;
    ok = 1;
done:
    tree_free(&tree);
    free(name.s);
    free(decl.s);
    free(xml.s);
    return ok;
}
