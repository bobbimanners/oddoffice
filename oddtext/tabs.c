/* Native ODF custom tab stops, represented in the inspector by a compact
 * editable list. Complex imported tab sets are preserved but not rewritten. */
#include "tabs.h"
#include <ctype.h>
#include <math.h>
#define S(tag) NS_STY "|" tag

static int point_value(const char *str, double *out)
{
    char *end;
    double v = strtod(str, &end);
    if (end == str || !isfinite(v))
        return 0;
    if (!strcmp(end, "in"))
        v *= 72;
    else if (!strcmp(end, "cm"))
        v *= 72 / 2.54;
    else if (!strcmp(end, "mm"))
        v *= 72 / 25.4;
    else if (!strcmp(end, "pc"))
        v *= 12;
    else if (strcmp(end, "pt"))
        return 0;
    if (v <= 0 || v > 10000)
        return 0;
    *out = v;
    return 1;
}

/* Grammar: 1in:L 3in:R:. 4in:D, 5in:C; optional final :., :-, :_ leader.
 * The decimal-character form D, selects comma; D and D. select period. */
int tabs_parse(const char *spec, TabSet *set)
{
    const char *p = spec;
    memset(set, 0, sizeof *set);
    set->interval = 36;
    if (!spec || !strcmp(spec, "none"))
        return 1;
    while (*p) {
        char units[32];
        size_t n = 0;
        TabStop *t;
        while (isspace((unsigned char)*p))
            p++;
        if (!*p)
            break;
        if (set->count == TAB_MAX)
            return 0;
        while (*p && *p != ':' && !isspace((unsigned char)*p)) {
            if (n >= sizeof units - 1)
                return 0;
            units[n++] = *p++;
        }
        units[n] = 0;
        if (*p++ != ':')
            return 0;
        t = &set->stop[set->count];
        if (!point_value(units, &t->position) ||
            (set->count && t->position <= set->stop[set->count - 1].position))
            return 0;
        if (!*p || !strchr("LRCD", *p))
            return 0;
        t->kind = *p++;
        t->decimal = '.';
        if (t->kind == 'D' && (*p == '.' || *p == ','))
            t->decimal = *p++;
        if (*p == ':') {
            p++;
            if (!*p || !strchr(".-_", *p))
                return 0;
            t->leader = *p++;
        }
        if (*p && !isspace((unsigned char)*p))
            return 0;
        set->count++;
    }
    return set->count != 0;
}

/* Convert a simple imported style:tab-stops to the inspector grammar.
 * Do not silently discard unknown child nodes, leader properties or types. */
int tabs_read(XmlTree *tree, size_t node, Buf *spec)
{
    size_t i, j;
    TabSet set;
    if (!tree_is(tree, node, S("tab-stops")) || tree->n[node].na)
        return 0;
    for (i = tree->n[node].first; i != NO_NODE; i = tree->n[i].next) {
        XmlNode *n = &tree->n[i];
        const char *pos, *type, *decimal, *style, *text, *v;
        int kind = 'L', leader = 0;
        if (n->kind == XN_TEXT && tree_whitespace(tree, n->part, n->start, n->end))
            continue;
        if (!tree_is(tree, i, S("tab-stop")) || n->first != NO_NODE)
            return 0;
        pos = xml_attr(n, S("position"));
        type = xml_attr(n, S("type"));
        decimal = xml_attr(n, S("char"));
        style = xml_attr(n, S("leader-style"));
        text = xml_attr(n, S("leader-text"));
        if (!pos)
            return 0;
        if (type) {
            if (!strcmp(type, "left"))
                kind = 'L';
            else if (!strcmp(type, "right"))
                kind = 'R';
            else if (!strcmp(type, "center"))
                kind = 'C';
            else if (!strcmp(type, "char"))
                kind = 'D';
            else
                return 0;
        }
        if (decimal && (kind != 'D' || (strcmp(decimal, ".") && strcmp(decimal, ","))))
            return 0;
        if (text && (strlen(text) != 1 || !strchr(".-_", *text)))
            return 0;
        if (style && strcmp(style, "none")) {
            if (!strcmp(style, "dotted"))
                leader = '.';
            else if (!strcmp(style, "dash"))
                leader = '-';
            else if (!strcmp(style, "solid"))
                leader = text ? *text : '_';
            else
                return 0;
        } else if (text && (!style || strcmp(style, "none")))
            leader = *text;
        for (j = 0; j < n->na; j++) {
            const char *key = n->a[j].name;
            if (!strcmp(key, S("position")) || !strcmp(key, S("type")) ||
                !strcmp(key, S("char")) || !strcmp(key, S("leader-style")) ||
                !strcmp(key, S("leader-text")))
                continue;
            v = n->a[j].value;
            if ((!strcmp(key, S("leader-type")) && (!strcmp(v, "single") || !strcmp(v, "none"))) ||
                (!strcmp(key, S("leader-width")) && !strcmp(v, "auto")) ||
                (!strcmp(key, S("leader-color")) && !strcmp(v, "font-color")) ||
                (!strcmp(key, S("leader-mode")) && !strcmp(v, "continuous")))
                continue;
            return 0;
        }
        if (spec->n)
            str(spec, " ");
        fmt(spec, "%s:%c", pos, kind);
        if (kind == 'D' && decimal && *decimal == ',')
            str(spec, ",");
        if (leader)
            fmt(spec, ":%c", leader);
        if (spec->n > 512)
            return 0;
    }
    if (!spec->n)
        str(spec, "none");
    return tabs_parse(spec->s, &set);
}

/* Emit only a validated, deliberately supported tab set. */
int tabs_emit(Buf *out, const char *spec)
{
    size_t i;
    TabSet set;
    if (!tabs_parse(spec, &set))
        return 0;
    str(out, "<style:tab-stops xmlns:style=\"" NS_STY "\">");
    for (i = 0; i < set.count; i++) {
        TabStop *t = &set.stop[i];
        const char *kind = t->kind == 'R' ? "right" : t->kind == 'C' ? "center" : t->kind == 'D' ? "char" : "left";
        fmt(out, "<style:tab-stop style:position=\"%.8gpt\" style:type=\"%s\"", t->position, kind);
        if (t->kind == 'D')
            fmt(out, " style:char=\"%c\"", t->decimal);
        if (t->leader) {
            const char *style = t->leader == '.' ? "dotted" : t->leader == '-' ? "dash" : "solid";
            fmt(out, " style:leader-style=\"%s\" style:leader-type=\"single\"", style);
            if (t->leader != '_')
                fmt(out, " style:leader-text=\"%c\"", t->leader);
        }
        str(out, "/>");
    }
    str(out, "</style:tab-stops>");
    return 1;
}
