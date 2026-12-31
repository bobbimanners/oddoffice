#ifndef ODF_COMMON_H
#define ODF_COMMON_H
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
#define MAX_XML (32u*1024u*1024u)
/* Growable, NUL-terminated byte buffer: n excludes the terminator. */
#include "bytebuf.h"
void *xmalloc(size_t n);
void *xrealloc(void *p, size_t n);
char *xs(const char *s);
char *xn(const char *s, size_t n);
void fmt(Buf *b, const char *f, ...);
void utfput(Buf *b, uint32_t ch);
uint32_t utfget(const char *s, size_t n, size_t *i);
void escxml(Buf *b, const char *s);
void err(const char *f, ...);
extern char error_msg[512];
#define NO_NODE ((size_t)-1)
typedef struct XmlTree XmlTree;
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
    int list_depth, list_end;
    /* Document projection: completed numbered lists. */
    unsigned depth;
    size_t block;
    /* Editing projection, or NO_NODE. */
} XmlNode;
enum {
    XN_PART,
    XN_ELEMENT,
    XN_TEXT,
    XN_COMMENT,
    XN_PI,
    XN_FILE,
    XN_ERROR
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
void tree_free(XmlTree *t);
/* Changes whenever XML nodes may have been added, moved or freed. */
extern unsigned long xml_tree_generation;
#endif
