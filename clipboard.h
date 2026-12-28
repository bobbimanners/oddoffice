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
int shared_clip_copy(Doc *src, size_t first, size_t start, size_t last,
        size_t end, size_t *glyphs, int *approx);
int shared_clip_load(Doc *dst, Clip *clip, int plain);
int shared_clip_clear(void);
#endif
