#ifndef ODDTEXT_CLIPBOARD_H
#define ODDTEXT_CLIPBOARD_H
#include "oddtext.h"

/* Self-contained, portable ODF clipboard fragment; never carries Doc-local
 * indices between processes. The in-memory result owns its block copies. */
typedef struct {
    Block *b;
    size_t count, glyphs;
    int approx;
} Clip;
void shared_clip_free(Clip *clip);
int shared_clip_export(Doc *src, size_t first, size_t start, size_t last,
    size_t end, Buf *xml, int *approx);
int shared_clip_import(Doc *dst, Clip *clip, const Buf *xml);
int shared_clip_text(const Buf *text, Clip *clip);
#endif
