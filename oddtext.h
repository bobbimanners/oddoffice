#ifndef ODDTEXT_H
#define ODDTEXT_H
/* NFS may supply 64-bit inode numbers even for small files. Keep the
 * libc stat/readdir ABI consistent across all translation units. */
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <stdarg.h>
#define NS_OFF "urn:oasis:names:tc:opendocument:xmlns:office:1.0"
#define NS_TXT "urn:oasis:names:tc:opendocument:xmlns:text:1.0"
#define NS_STY "urn:oasis:names:tc:opendocument:xmlns:style:1.0"
#define NS_FO "urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"
#define NS_SVG "urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
#define NS_DRAW "urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
#define NS_TABLE "urn:oasis:names:tc:opendocument:xmlns:table:1.0"
#define NS_XLINK "http://www.w3.org/1999/xlink"
#define NS_META "urn:oasis:names:tc:opendocument:xmlns:meta:1.0"
#define NS_DC "http://purl.org/dc/elements/1.1/"
#define NS_XML "http://www.w3.org/XML/1998/namespace"
#define NS_MAN "urn:oasis:names:tc:opendocument:xmlns:manifest:1.0"
#define MIME "application/vnd.oasis.opendocument.text"
#define BOLD 1
#define ITALIC 2
#define UNDER 4
#define STRIKE 8
#define SUPER 16
#define SUB 32
#define LIST_STEP_PT 24
#define LIST_GAP_PT 5
#define MAX_XML (32u*1024u*1024u)
/* Growable, NUL-terminated byte buffer: n excludes the terminator. */
typedef struct {
    char *s;
    size_t n, cap;
} Buf;
void *xmalloc(size_t n);
void *xrealloc(void *p, size_t n);
char *xs(const char *s);
char *xn(const char *s, size_t n);
void add(Buf *b, const char *s, size_t n);
void str(Buf *b, const char *s);
void fmt(Buf *b, const char *f, ...);
void utfput(Buf *b, uint32_t ch);
uint32_t utfget(const char *s, size_t n, size_t *i);
void escxml(Buf *b, const char *s);
void err(const char *f, ...);
extern char error_msg[512];
void busy_begin(const char *label, int bottom);
void busy_end(void);
#define NO_NODE ((size_t)-1)
typedef struct XmlTree XmlTree;
/* One Unicode code point and its index into the document path table. */
typedef struct {
    uint32_t ch;
    unsigned path;
} Glyph;
typedef struct {
    /* Original lexical byte range and offset in the assembled XML. */
    size_t start, end, out_start;
    size_t node, parent, top, list, item, table, row, cell;
    int list_level, list_number, list_first, list_ordered, table_row, table_col;
    int table_rrepeat, table_crepeat, table_rspan, table_cspan, table_header;
    unsigned empty_path;
    int original, changed, hidden, invisible, ro, heading, join_safe, style_safe, inline_edit;
    char *open, *close, *style, *label;
    Glyph *g;
    size_t n, cap;
} Block;
typedef struct {
    char *element, *key, *value;
} Property;
typedef struct {
    char *name, *parent, *family, *display;
    unsigned mask, bits;
    int align, automatic, part, generated, transferred, simple_overlay, deleted;
    size_t version, source;
    Property *prop;
    size_t nprop, cprop;
    char *raw; /* Immutable generated XML style subtree. */
} Style;
typedef struct {
    char *name, *family;
    int generated, part;
    size_t version, source;
} Face;
typedef struct {
    size_t prev;
    char *xml;
    size_t len;
} StyleVersion;
typedef struct {
    char *xml;
    size_t len, auto_start, auto_end, body_start, text_end, font_end;
    int auto_present, font_present, tracked;
} SourceVersion;
typedef struct {
    const char *value;
    const Style *source;
    const Property *property;
    int unresolved, absolute;
    double points;
    char display[96];
} Resolved;
typedef struct {
    const char *label, *element, *key;
    int kind, para;
} PropDef;
enum {
    P_FONT, P_SIZE, P_WEIGHT, P_ITALIC, P_UNDER, P_COLOUR, P_BG, P_ALIGN, P_LEFT, P_RIGHT, P_FIRST, P_TOP, P_BOTTOM,
    P_LINE, P_BREAK, P_BREAK_AFTER, P_KEEP_NEXT, P_KEEP_TOGETHER, P_ORPHANS, P_WIDOWS, P_TAB_DISTANCE, P_TABS, P_STRIKE, P_POSITION, P_N
};
extern const PropDef propdefs[P_N];

enum {
    ATOM_NONE, ATOM_OBJECT, ATOM_LINK, ATOM_FOOTNOTE, ATOM_ENDNOTE
};
/* Nested inline markup. Atomic paths own opaque XML and are not split. */
typedef struct {
    unsigned parent;
    char *open, *close, *name;
    int atom;
} Path;
/* Document owns source revisions, style definitions and the editable projection. */
typedef struct {
    char *xml, *styles_xml;
    size_t len, styles_len, auto_start, auto_end, body_start, text_end, font_end;
    int auto_present, font_present, tracked;
    Block *b;                   /* Projected blocks, in document order. */
    size_t n, cap;
    Style *styles;
    size_t ns, cs;              /* Style count and capacity. */
    Path *paths;
    size_t np, cp;              /* Path count and capacity. */
    Face *faces;
    size_t nf, cf;              /* Font-face count and capacity. */
    unsigned serial;
    StyleVersion *versions;
    size_t nv, cv, version, version_bytes;
    SourceVersion *sources;
    size_t nsource, csource, source, source_bytes;
    StyleVersion *metadata;
    size_t nm, cm, meta_version, meta_bytes;
    /* Authoritative structure for the active source revision. */
    XmlTree *tree;
    size_t body_node;
    char *file;
    int existing, odfpy_newlines;
    struct stat st;
    /* Active file format, independent of the document model. */
    int plain, text_existing, text_eol, text_bom;
} Doc;
void block_free(Block *b);
Block block_copy(const Block *b);
void glyph_insert(Block *b, size_t at, const Glyph *g, size_t n);
void glyph_delete(Block *b, size_t at, size_t n);
void doc_insert(Doc *d, size_t at, Block b);
int doc_parse(Doc *d, char *xml, size_t len, const char *styles, size_t slen);
void doc_free(Doc *d);
int doc_load(Doc *d, const char *file);
int doc_save(Doc *d, const char *file);
int doc_text_target(Doc *d, const char *file);
int doc_text_loss(Doc *d);
int doc_save_text(Doc *d, const char *file, int export_copy);
void doc_text(Doc *d, Buf *out, int native_text);
void doc_markup(Doc *d, Buf *out, int markdown, unsigned *warnings);
void markup_warnings(unsigned flags, Buf *out);
int doc_diagnostics(Doc *d, Buf *out);
int doc_postscript(Doc *d, FILE *out, unsigned *warnings);
void postscript_warnings(unsigned flags, Buf *out);
char *print_temp(Doc *d, unsigned *warnings);
int print_run(const char *command, const char *path, int output);
int print_preview(const char *command,const char *path);
int doc_pdf(Doc *d, int fd, unsigned *warnings);
int page_setup_values(Doc *d, Buf *out);
int page_setup_patch(Doc *d, const char *spec, Buf *out);
int doc_snapshot(Doc *d, const char *file);
char *recovery_create(const char *original);
void recovery_remove(char *path);
int recovery_list(void);
void doc_xml(Doc *d, Buf *out);
void doc_emit_block(Doc *d, Buf *out, Block *b);
int doc_rebase(Doc *d, Buf *xml);
int doc_select_source(Doc *d, size_t source);
int doc_style_revision(Doc *d, Buf *xml);
int doc_meta_revision(Doc *d, Buf *xml);
int style_in_source(Doc *d, const Style *s);
int face_in_source(Doc *d, const Face *f);
int doc_validate_xml(const char *xml, size_t len);
unsigned glyph_bits(Doc *d, const Block *b, unsigned path);
int block_align(Doc *d, const Block *b);
unsigned path_atom(Doc *d, unsigned path);
size_t doc_atom_node(Doc *d, const Block *b, unsigned atom);
unsigned pathadd(Doc *d, unsigned parent, const char *open, const char *close, const char *name);
unsigned style_overlay(Doc *d, unsigned path, unsigned bit, int on);
Block new_block(const Block *prev);
int doc_split(Doc *d, size_t idx, size_t pos);
int doc_join(Doc *d, size_t idx, size_t next);
int doc_restyle(Doc *d, size_t idx, const char *style, int heading);
Style *style_find(Doc *d, const char *name, const char *family);
Style *style_make(Doc *d, const char *name, const char *parent, const char *family);
void style_property(Style *s, const char *elem, const char *key, const char *value);
void face_add(Doc *d, const char *name, const char *family, int part, int generated);
Resolved style_resolve(Doc *d, const Block *b, unsigned path, int prop);
void style_summary(Doc *d, const Block *b, unsigned path, Buf *out, int detail);
int style_active(Doc *d, size_t version);
const char *style_xml(Doc *d, size_t *len);
const char *style_named_base(Doc *d, const char *name, const char *family);
Resolved style_named_resolve(Doc *d, const char *name, const char *family, int id);
int style_create_named(Doc *d, const char *name, const char *family, const char *parent);
int style_manage_named(Doc *d, const char *name, const char *family, const char *label);
int style_has_local(const Style *style, int prop);
int style_reset_char(Doc *d, unsigned path, int prop, unsigned *result);
int style_edit_named(Doc *d, const char *name, const char *family, int id, const char *value);
int style_edit_para(Doc *d, size_t idx, int prop, const char *value);
unsigned style_edit_char(Doc *d, unsigned path, int prop, const char *value);
int style_value_valid(int prop, const char *value);
int style_position(const char *value, double *rise, double *scale);
char *style_transfer(Doc *dst, Doc *src, const Block *block, unsigned path, int para, int *approx);
const char *style_display(Doc *d, const char *name, const char *family);
const char *face_family(Doc *d, const char *name, int part);
int editor(Doc *d);
int package_member(Doc *d, const char *name, Buf *out);
int package_picture(Doc *d, const char *name, Buf *out);
int package_list(Doc *d, Buf *out);
int package_check(const char *file);
int package_tree(const char *file);
int package_raw(const char *file, const char *member);
int package_recover(const char *file);

typedef struct {
    char *name, *value;
    size_t start, end;
} XmlAttr;
typedef struct {
    char *name, *value;
    size_t parent, first, last, next, start, open_end, close_start, end;
    XmlAttr *a;
    size_t na;
    int kind, part, truncated;
    int list_depth, list_end; /* Document projection: completed numbered lists. */
    unsigned depth;
    size_t block; /* Editing projection, or NO_NODE. */
} XmlNode;
enum {
    XN_PART, XN_ELEMENT, XN_TEXT, XN_COMMENT, XN_PI, XN_FILE, XN_ERROR
};
struct XmlTree {
    XmlNode *n;
    size_t count, cap;
    char *raw[5];
    size_t len[5];
    int limited;
};
const char *xml_attr(const XmlNode *n, const char *key);
const char *xml_short(const char *expanded, Buf *tmp);
#define XML_TREE_LIMIT 250000u
size_t tree_add_node(XmlTree *t, int kind, int part, size_t parent, const char *name, const char *value);
int xml_validate(const char *xml, size_t len);
int tree_parse(XmlTree *t, int part, const char *member, const char *xml, size_t len);
int tree_build(Doc *d, XmlTree *t, int all);
void tree_free(XmlTree *t);
void tree_label(const XmlNode *n, Buf *out, int full);
void tree_print(const XmlTree *t, FILE *f);
int tree_manage_named(Doc *d, const char *name, const char *family, const char *label, Buf *out);
int tree_edit_named(Doc *d, const char *name, const char *family, const char *elem, const char *key, const char *value,
        Buf *out);
int tree_insert_face(Buf *xml, const char *name, const char *family);
int tree_set_table_style(Doc *d, XmlTree *t, size_t node, const char *family, const char *elem, const char *key, const char *value, Buf *out);
int tree_clone_style(Doc *d, const char *old, const char *family, const char *newname, const char *elem, const char *key, const char *value,
        Buf *out, char **reuse);
int tree_diagnose(XmlTree *t, const char *entries, FILE *out);
int tree_patch_attribute(XmlTree *t, size_t node, const char *key, const char *value, Buf *out);
int tree_replace(XmlTree *t, int part, size_t a, size_t z, const char *data, size_t len, Buf *out);
size_t tree_block_node(XmlTree *t, size_t block);
size_t tree_ancestor(XmlTree *t, size_t node, const char *name);
size_t tree_prev(XmlTree *t, size_t node);
int tree_is(XmlTree *t, size_t node, const char *name);
int tree_whitespace(XmlTree *t, int part, size_t a, size_t z);
size_t struct_canonicalize(Doc *d, XmlTree *t, size_t first, size_t last, Buf *out);
void struct_list_positions(Buf *xml);
int struct_list_wrap(Doc *d, XmlTree *t, size_t first, size_t last, int numbered, Buf *out);
int struct_list_split(Doc *d, XmlTree *t, size_t block, size_t pos, Buf *out);
int struct_list_unwrap(XmlTree *t, size_t node, Buf *out);
int struct_list_level(Doc *d, XmlTree *t, size_t block, int dir, Buf *out);
int struct_list_join(Doc *d, XmlTree *t, size_t first, size_t second, Buf *out);
int struct_list_groups_join(Doc *d, XmlTree *t, size_t block, Buf *out);
int struct_list_numbering(Doc *d, XmlTree *t, size_t block, int mode, int number, Buf *out);
int struct_list_delete_empty(Doc *d, XmlTree *t, size_t block, Buf *out);
/* Sparse logical table geometry. One row/cell descriptor per physical
 * XML node, never one per repeated logical coordinate. */
typedef struct {
    size_t node, first, count;
    int row, repeat, cols, header, ro;
} TableRow;
typedef struct {
    size_t node, row_index;
    int col, repeat, rspan, cspan, covered, ro;
} TableCell;
typedef struct {
    TableRow *row;
    TableCell *cell;
    size_t nr, nc, cr, cc;
    int rows, cols;
} TableMap;
size_t table_column_node(XmlTree *t,size_t table,int col,int *before,int *repeat);
int table_column_width(Doc *d,XmlTree *t,size_t table,int col,int cols,const char *value,Buf *out);
int table_map_build(XmlTree *t, size_t table, TableMap *m);
void table_map_free(TableMap *m);
const TableCell *table_map_slot(const TableMap *m, int row, int col, const TableRow **r);
const TableCell *table_map_anchor(const TableMap *m, int row, int col, const TableRow **r);
int struct_table_insert(Doc *d, XmlTree *t, size_t block, int rows, int cols, Buf *out);
int struct_table_change(XmlTree *t, size_t node, int op, int row, int col, Buf *out);
int struct_table_span(XmlTree *t, size_t table, int row, int col, int nr, int nc, int split, Buf *out);
int struct_table_shape(XmlTree *t, size_t table, int *rows, int *cols);
size_t struct_table_cell(XmlTree *t, size_t table, int row, int col);
int struct_node_insert(XmlTree *t, size_t node, Buf *out);
int struct_node_delete(XmlTree *t, size_t node, Buf *out);
int struct_node_move(XmlTree *t, size_t node, int dir, Buf *out);
int struct_attribute(Doc *d, XmlTree *t, size_t node, const char *key, const char *value, Buf *out);

#endif
