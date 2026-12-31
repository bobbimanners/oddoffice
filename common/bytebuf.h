#ifndef ODD_BYTEBUF_H
#define ODD_BYTEBUF_H
#include <stddef.h>
/* Growable byte buffer shared by the ODF and calendar engines. */
typedef struct {
    char *s;
    size_t n, cap;
} Buf;
void add(Buf *b, const char *s, size_t n);
void str(Buf *b, const char *s);
#endif
