/* Semantic document export. The live projection is read only; generated
 * markup deliberately contains no raw XML, scripts or external resources. */
#include "oddtext.h"
#include "fields.h"
#include "numbering.h"
#include <ctype.h>
#include <strings.h>

#define X(ns,tag) ns "|" tag
#define LIST_DEPTH 64
#define EW_OBJECT 1u
#define EW_TABLE 2u
#define EW_LINK 4u
#define EW_HEADING 8u
#define EW_LIST 16u

typedef struct {
    Doc *doc;
    Buf *out;
    unsigned warnings;
    int markdown;
} Export;

/* Restrict active link destinations to explicit network/mail schemes and
 * local fragment identifiers. All other destinations remain plain text. */
static int safe_link(const char *s)
{
    const unsigned char *p = (const unsigned char *) s;
    if (!s || !*s || (*s != '#' && strncasecmp(s, "https://", 8) &&
            strncasecmp(s, "http://", 7) && strncasecmp(s, "mailto:", 7)))
        return 0;
    for (; *p; p++)
        if (*p <= 32 || *p == 127 || *p == '\\')
            return 0;
    return 1;
}

/* Escape document characters, including punctuation that could introduce
 * unintended Markdown blocks, links, markup, or HTML entities. */
static void character(Export *e, uint32_t ch, int initial)
{
    if (ch == '&')
        str(e->out, "&amp;");
    else if (ch == '<')
        str(e->out, "&lt;");
    else if (ch == '>')
        str(e->out, "&gt;");
    else if (ch == ' ' && initial && e->markdown)
        str(e->out, "&#32;");
    else if (ch == '\t')
        str(e->out, e->markdown ? "&#9;" : "\t");
    else if (ch < 32 && ch != '\n')
        str(e->out, "&#xfffd;");
    else {
        if (e->markdown && ch < 128 &&
            (strchr("\\`*_[]()|~", (int) ch) || (initial && strchr("#+-.=", (int) ch))))
            str(e->out, "\\");
        utfput(e->out, ch);
    }
}

/* Toggle semantic emphasis tags. HTML tags also work inside Markdown and
 * avoid ambiguous emphasis delimiters at arbitrary ODF span boundaries. */
static void emphasis(Export *e, unsigned old, unsigned next)
{
    if (old == next)
        return;
    if (old & SUPER)
        str(e->out, "</sup>");
    if (old & SUB)
        str(e->out, "</sub>");
    if (old & STRIKE)
        str(e->out, "</s>");
    if (old & UNDER)
        str(e->out, "</u>");
    if (old & ITALIC)
        str(e->out, "</em>");
    if (old & BOLD)
        str(e->out, "</strong>");
    if (next & BOLD)
        str(e->out, "<strong>");
    if (next & ITALIC)
        str(e->out, "<em>");
    if (next & UNDER)
        str(e->out, "<u>");
    if (next & STRIKE)
        str(e->out, "<s>");
    if (next & SUPER)
        str(e->out, "<sup>");
    if (next & SUB)
        str(e->out, "<sub>");
}

/* Render a projected paragraph, preserving inline runs and hard breaks.
 * Markdown line breaks use safe inline HTML (not indentation-sensitive
 * physical newlines within a list item). */
static void inline_content(Export *e, const Block *b)
{
    size_t i;
    unsigned bits = 0, atom = 0, prev_path = (unsigned) - 1, resolved = 0;
    int linked = 0, initial = 1;
    if (b->ro && !b->inline_edit)
        e->warnings |= EW_OBJECT;
    if (!b->n && b->ro && strcmp(b->label, "p") && strcmp(b->label, "h")) {
        character(e, '[', 1);
        for (i = 0; b->label[i]; i++)
            character(e, (unsigned char) b->label[i], 0);
        character(e, ']', 0);
    }
    for (i = 0; i < b->n; i++) {
        Glyph g = b->g[i];
        unsigned next = path_atom(e->doc, g.path);
        if (next != atom) {
            emphasis(e, bits, 0);
            bits = 0;
            if (linked)
                str(e->out, "</a>");
            linked = 0;
            atom = next;
            if (atom) {
                if (e->doc->paths[atom].atom == ATOM_LINK) {
                    size_t n = doc_atom_node(e->doc, b, atom);
                    const char *href = n == NO_NODE ? NULL : xml_attr(&e->doc->tree->n[n], X(NS_XLINK, "href"));
                    if (safe_link(href)) {
                        str(e->out, "<a href=\"");
                        escxml(e->out, href);
                        str(e->out, "\">");
                        linked = 1;
                    } else
                        e->warnings |= EW_LINK;
                } else if (e->doc->paths[atom].atom != ATOM_BOOKMARK &&
                    e->doc->paths[atom].atom != ATOM_FIELD && e->doc->paths[atom].atom != ATOM_SEQUENCE)
                    e->warnings |= EW_OBJECT;
            }
        }
        if (atom && (e->doc->paths[atom].atom==ATOM_BOOKMARK ||
            e->doc->paths[atom].atom==ATOM_FIELD || e->doc->paths[atom].atom==ATOM_SEQUENCE)) {
            size_t node=doc_atom_node(e->doc,b,atom);
            Buf cached={0};
            if(e->doc->paths[atom].atom!=ATOM_BOOKMARK && node!=NO_NODE &&
                fields_cached(e->doc->tree,node,&cached)) {
                size_t at=0;
                while(at<cached.n) character(e,utfget(cached.s,cached.n,&at),0);
            }
            free(cached.s);
            while(i+1<b->n && path_atom(e->doc,b->g[i+1].path)==atom) i++;
            continue;
        }
        if (g.path != prev_path) {
            resolved = glyph_bits(e->doc, b, g.path);
            prev_path = g.path;
        }
        if (g.ch == '\n') {
            emphasis(e, bits, 0);
            bits = 0;
            str(e->out, "<br />");
        } else {
            emphasis(e, bits, resolved);
            bits = resolved;
            /* Inside inline HTML Markdown still parses text, so escape it. */
            character(e, g.ch, initial);
            if (g.ch != ' ' && g.ch != '\t' && !(g.ch >= '0' && g.ch <= '9'))
                initial = 0;
        }
    }
    emphasis(e, bits, 0);
    if (linked)
        str(e->out, "</a>");
}

static int visible(const Block *b)
{
    return !b->hidden && !b->invisible;
}

/* Normal HTML paragraph/heading, with a fixed safe alignment vocabulary. */
static void html_paragraph(Export *e, const Block *b)
{
    static const char *align[] = {"", "center", "right", "justify"};
    char tag[8];
    int a = block_align(e->doc, b), level = b->heading;
    if (level > 6) {
        level = 6;
        e->warnings |= EW_HEADING;
    }
    if (level >= 1 && level <= 6) {
        tag[0] = 'h';
        tag[1] = (char)('0' + level);
        tag[2] = 0;
    } else
        strcpy(tag, "p");
    fmt(e->out, "<%s", tag);
    if (a > 0 && a < 4)
        fmt(e->out, " style=\"text-align:%s\"", align[a]);
    str(e->out, ">");
    if (!b->n && !b->ro)
        str(e->out, "<br />");
    if(b->outline_label) { escxml(e->out,b->outline_label); str(e->out," "); }
    inline_content(e, b);
    fmt(e->out, "</%s>\n", tag);
}

typedef struct {
    size_t list, item;
    int ordered, opened;
} ListFrame;

/* Close HTML lists in reverse nesting order. Each open list is inside its
 * parent's current list item, not beside it. */
static void close_lists(Export *e, ListFrame *stack, int *depth, int keep)
{
    while (*depth > keep) {
        ListFrame *f = &stack[--*depth];
        if (f->opened)
            str(e->out, "</li>\n");
        str(e->out, f->ordered ? "</ol>\n" : "</ul>\n");
    }
}

/* Write paragraph lists using the projected nesting level and actual list
 * identity. Nonstandard list headers are approximated, not discarded. */
static void html_list(Export *e, ListFrame *stack, int *depth, const Block *b)
{
    int level = b->list_level;
    ListFrame *f;
    if (level < 1 || level > LIST_DEPTH) {
        e->warnings |= EW_LIST;
        close_lists(e, stack, depth, 0);
        html_paragraph(e, b);
        return;
    }
    close_lists(e, stack, depth, level);
    if (*depth == level && stack[level - 1].list != b->list)
        close_lists(e, stack, depth, level - 1);
    while (*depth < level) {
        if (*depth && !stack[*depth - 1].opened) {
            str(e->out, "<li>\n");
            stack[*depth - 1].opened = 1;
        }
        f = &stack[(*depth)++];
        f->list = b->list;
        f->item = NO_NODE;
        f->opened = 0;
        f->ordered = b->list_ordered;
        if (*depth != level)
            e->warnings |= EW_LIST;
        str(e->out, f->ordered ? "<ol>\n" : "<ul>\n");
    }
    f = &stack[level - 1];
    if (!f->opened || f->item != b->item || b->list_first) {
        if (f->opened)
            str(e->out, "</li>\n");
        if (f->ordered && b->list_number > 0)
            fmt(e->out, "<li value=\"%d\">\n", b->list_number);
        else
            str(e->out, "<li>\n");
        f->opened = 1;
        f->item = b->item;
    }
    html_paragraph(e, b);
}

/* Export a normal Markdown paragraph with native heading/list syntax.
 * HTML emphasis and breaks preserve exact span boundaries. */
static void markdown_paragraph(Export *e, const Block *b, int *list_active)
{
    int k, level = b->heading;
    if (b->list != NO_NODE) {
        if (!*list_active || !b->list_first)
            str(e->out, "\n");
        if (b->list_level < 1 || b->list_level > LIST_DEPTH)
            e->warnings |= EW_LIST;
        for (k = 1; k < b->list_level && k < LIST_DEPTH; k++)
            str(e->out, "    ");
        if (b->list_first) {
            if (b->list_ordered)
                fmt(e->out, "%d. ", b->list_number > 0 ? b->list_number : 1);
            else
                str(e->out, "- ");
        } else {
            if (b->list_ordered) {
                char marker[32];
                snprintf(marker, sizeof marker, "%d. ", b->list_number > 0 ? b->list_number : 1);
                for (k = 0; marker[k]; k++)
                    str(e->out, " ");
            } else
                str(e->out, "  ");
        }
        *list_active = 1;
    } else {
        if (*list_active)
            str(e->out, "\n");
        *list_active = 0;
    }
    if (level > 6) {
        level = 6;
        e->warnings |= EW_HEADING;
    }
    for (k = 0; k < level; k++)
        str(e->out, "#");
    if (level)
        str(e->out, " ");
    if(b->outline_label) { const char *q; for(q=b->outline_label;*q;q++) character(e,(unsigned char)*q,0); str(e->out," "); }
    inline_content(e, b);
    str(e->out, *list_active ? "\n" : "\n\n");
}

static void export_range(Export *e, size_t begin, size_t end, int tables);

/* Convert rectangular and merged cells to HTML table markup. For Markdown
 * this is an intentional HTML island, since pipe tables cannot represent
 * multiple paragraphs, list nesting or row/column spans reliably. */
static int export_table(Export *e, size_t begin, size_t end)
{
    Doc *d = e->doc;
    TableMap map;
    size_t i, pos = begin;
    int row = -1, old_md = e->markdown;
    if (!table_map_build(d->tree, d->b[begin].table, &map))
        return 0;
    /* Validate the full sequence before emitting any markup. */
    for (i = 0; i < map.nc; i++) {
        TableCell *c = &map.cell[i];
        TableRow *r = &map.row[c->row_index];
        if (r->repeat != 1 || c->repeat != 1)
            goto fallback;
        if (c->covered)
            continue;
        if (pos >= end || d->b[pos].cell != c->node)
            goto fallback;
        while (pos < end && d->b[pos].cell == c->node)
            pos++;
    }
    if (pos != end)
        goto fallback;
    e->markdown = 0;
    str(e->out, "\n<table>\n<tbody>\n");
    pos = begin;
    for (i = 0; i < map.nc; i++) {
        TableCell *c = &map.cell[i];
        TableRow *r = &map.row[c->row_index];
        size_t next;
        const char *tag;
        if (c->covered)
            continue;
        if (row != r->row) {
            if (row != -1)
                str(e->out, "</tr>\n");
            str(e->out, "<tr>\n");
            row = r->row;
        }
        tag = r->header ? "th" : "td";
        fmt(e->out, "<%s", tag);
        if (c->rspan > 1)
            fmt(e->out, " rowspan=\"%d\"", c->rspan);
        if (c->cspan > 1)
            fmt(e->out, " colspan=\"%d\"", c->cspan);
        str(e->out, ">");
        next = pos;
        while (next < end && d->b[next].cell == c->node)
            next++;
        export_range(e, pos, next, 0);
        fmt(e->out, "</%s>\n", tag);
        pos = next;
    }
    if (row != -1)
        str(e->out, "</tr>\n");
    str(e->out, "</tbody>\n</table>\n\n");
    e->markdown = old_md;
    table_map_free(&map);
    return 1;
fallback:
    table_map_free(&map);
    return 0;
}

/* Walk the live document rather than the editor's viewport or fold state. */
static void export_range(Export *e, size_t begin, size_t end, int tables)
{
    ListFrame stack[LIST_DEPTH];
    int depth = 0, md_list = 0;
    size_t i = begin;
    while (i < end) {
        Block *b = &e->doc->b[i];
        if (!visible(b)) {
            i++;
            continue;
        }
        if (tables && b->table != NO_NODE) {
            size_t next = i + 1;
            while (next < end && e->doc->b[next].table == b->table)
                next++;
            close_lists(e, stack, &depth, 0);
            if (md_list) {
                str(e->out, "\n");
                md_list = 0;
            }
            if (export_table(e, i, next)) {
                i = next;
                continue;
            }
            e->warnings |= EW_TABLE;
            /* Render the entire affected range once; never discard cells. */
            export_range(e, i, next, 0);
            i = next;
            continue;
        }
        if (e->markdown)
            markdown_paragraph(e, b, &md_list);
        else if (b->list != NO_NODE)
            html_list(e, stack, &depth, b);
        else {
            close_lists(e, stack, &depth, 0);
            html_paragraph(e, b);
        }
        i++;
    }
    close_lists(e, stack, &depth, 0);
    if (md_list)
        str(e->out, "\n");
}

/* Build a standalone UTF-8 HTML document or a Markdown document fragment. */
void doc_markup(Doc *doc, Buf *out, int markdown, unsigned *warnings)
{
    Export e;
    outline_refresh(doc);
    e.doc = doc;
    e.out = out;
    e.warnings = 0;
    e.markdown = markdown;
    if (!markdown)
        str(out, "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\" />\n"
            "<title>Oddtext document</title>\n<style>body{max-width:60em;margin:2em auto;padding:0 1em;}"
            "p,h1,h2,h3,h4,h5,h6{white-space:pre-wrap;}table{border-collapse:collapse;}"
            "td,th{border:1px solid #888;padding:.35em;vertical-align:top;}</style>\n</head><body>\n");
    export_range(&e, 0, doc->n, 1);
    if (!markdown)
        str(out, "</body></html>\n");
    if (warnings)
        *warnings = e.warnings;
}

void markup_warnings(unsigned flags, Buf *out)
{
    if (flags & EW_OBJECT)
        str(out, "Protected content, images or notes may be represented by placeholders. ");
    if (flags & EW_TABLE)
        str(out, "Complex/repeated table geometry exported as paragraphs. ");
    if (flags & EW_LINK)
        str(out, "Unsupported link destinations retained as text. ");
    if (flags & EW_HEADING)
        str(out, "Heading levels above six approximated. ");
    if (flags & EW_LIST)
        str(out, "Unusual list nesting approximated. ");
}
