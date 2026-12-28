/* Allocation, buffers, UTF-8 and basic document-array operations. */
#include "oddtext.h"
char error_msg[512];

/* Set the shared error message from a printf-style format. */
void err(const char *f, ...)
{
    va_list a;
    va_start(a, f);
    vsnprintf(error_msg, sizeof error_msg, f, a);
    va_end(a);
}

/* Allocate at least one byte; terminate on allocation failure. */
void *xmalloc(size_t size)
{
    void *p = malloc(size ? size : 1);
    if (!p) {
        fputs("Oddtext: out of memory\n", stderr);
        exit(2);
    }
    return p;
}

/* Resize an allocation; terminate on allocation failure. */
void *xrealloc(void *p, size_t size)
{
    void *resized = realloc(p, size ? size : 1);
    if (!resized) {
        fputs("Oddtext: out of memory\n", stderr);
        exit(2);
    }
    return resized;
}

/* Return an owned, NUL-terminated copy of a byte range. */
char *xn(const char *text, size_t length)
{
    char *copy = xmalloc(length + 1);
    if (length)
        memcpy(copy, text, length);
    copy[length] = 0;
    return copy;
}

/* Return an owned copy of a NUL-terminated string. */
char *xs(const char *text)
{
    return xn(text, strlen(text));
}

/* Append bytes to a growable buffer and maintain its NUL terminator. */
void add(Buf *buffer, const char *data, size_t length)
{
    if (buffer->n + length + 1 > buffer->cap) {
        size_t capacity = buffer->cap ? buffer->cap : 128;
        while (capacity < buffer->n + length + 1)
            capacity *= 2;
        buffer->s = xrealloc(buffer->s, capacity);
        buffer->cap = capacity;
    }
    if (length)
        memcpy(buffer->s + buffer->n, data, length);
    buffer->n += length;
    buffer->s[buffer->n] = 0;
}

/* Append a NUL-terminated string to a growable buffer. */
void str(Buf *buffer, const char *s)
{
    add(buffer, s, strlen(s));
}

/* Append printf-formatted text, allocating temporary space if required. */
void fmt(Buf *buffer, const char *f, ...)
{
    char tmp[256];
    va_list a;
    int length;
    va_start(a, f);
    length = vsnprintf(tmp, sizeof tmp, f, a);
    va_end(a);
    if (length < 0)
        return;
    if ((size_t) length < sizeof tmp)
        add(buffer, tmp, (size_t) length);
    else {
        char *expanded = xmalloc((size_t) length + 1);
        va_start(a, f);
        vsnprintf(expanded, (size_t) length + 1, f, a);
        va_end(a);
        add(buffer, expanded, (size_t) length);
        free(expanded);
    }
}

/* Decode one UTF-8 code point, advancing the caller's byte offset. */
uint32_t utfget(const char *text, size_t length, size_t *offset)
{
    unsigned byte, codepoint, continuations, index;
    size_t cursor = *offset;
    if (cursor >= length)
        return 0;
    byte = (unsigned char) text[cursor++];
    if (byte < 128) {
        *offset = cursor;
        return byte;
    }
    if (byte >= 0xc2 && byte <= 0xdf) {
        continuations = 1;
        codepoint = byte & 31;
    } else if (byte >= 0xe0 && byte <= 0xef) {
        continuations = 2;
        codepoint = byte & 15;
    } else if (byte >= 0xf0 && byte <= 0xf4) {
        continuations = 3;
        codepoint = byte & 7;
    } else
        goto bad;
    if (length - cursor < continuations)
        goto bad;
    for (index = 0; index < continuations; index++) {
        byte = (unsigned char) text[cursor++];
        if ((byte & 0xc0) != 0x80)
            goto bad;
        codepoint = (codepoint << 6) | (byte & 63);
    }
    if ((continuations == 2 && codepoint < 0x800) || (continuations == 3 && codepoint < 0x10000) || codepoint > 0x10ffff
            || (codepoint >= 0xd800 && codepoint <= 0xdfff))
        goto bad;
    *offset = cursor;
    return codepoint;
bad:
    ++ * offset;
    return 0xfffd;
}

/* Append the UTF-8 encoding of one code point. */
void utfput(Buf *buffer, uint32_t codepoint)
{
    char encoded[4];
    size_t length;
    if (codepoint < 128) {
        encoded[0] = codepoint;
        length = 1;
    } else if (codepoint < 2048) {
        encoded[0] = 0xc0 | (codepoint >> 6);
        encoded[1] = 0x80 | (codepoint & 63);
        length = 2;
    } else if (codepoint < 65536) {
        encoded[0] = 0xe0 | (codepoint >> 12);
        encoded[1] = 0x80 | ((codepoint >> 6)&63);
        encoded[2] = 0x80 | (codepoint & 63);
        length = 3;
    } else {
        encoded[0] = 0xf0 | (codepoint >> 18);
        encoded[1] = 0x80 | ((codepoint >> 12)&63);
        encoded[2] = 0x80 | ((codepoint >> 6)&63);
        encoded[3] = 0x80 | (codepoint & 63);
        length = 4;
    }
    add(buffer, encoded, length);
}

/* Append text escaped for XML, including significant whitespace. */
void escxml(Buf *buffer, const char *s)
{
    for (; * s; s++) {
        switch (*s) {
        case '&':
            str(buffer, "&amp;");
            break;
        case '<':
            str(buffer, "&lt;");
            break;
        case '>':
            str(buffer, "&gt;");
            break;
        case '"':
            str(buffer, "&quot;");
            break;
        case '\t':
            str(buffer, "&#9;");
            break;
        case '\n':
            str(buffer, "&#10;");
            break;
        case '\r':
            str(buffer, "&#13;");
            break;
        default:
            add(buffer, s, 1);
        }
    }
}

/* Release all allocations owned by a document block. */
void block_free(Block *block)
{
    free(block->open);
    free(block->close);
    free(block->style);
    free(block->label);
    free(block->g);
    memset(block, 0, sizeof *block);
}

/* Return a deep copy of a block, including its glyph array. */
Block block_copy(const Block *block)
{
    Block c = *block;
    c.open = xs(block->open);
    c.close = xs(block->close);
    c.style = xs(block->style);
    c.label = xs(block->label);
    c.cap = c.n;
    c.g = xmalloc(c.n * sizeof *c.g);
    if (c.n)
        memcpy(c.g, block->g, c.n * sizeof *c.g);
    return c;
}

/* Insert glyphs at a block offset, growing the array as needed. */
void glyph_insert(Block *block, size_t at, const Glyph *glyph, size_t count)
{
    if (!count)
        return;
    if (block->n + count > block->cap) {
        size_t capacity = block->cap ? block->cap : 32;
        while (capacity < block->n + count)
            capacity *= 2;
        block->g = xrealloc(block->g, capacity * sizeof *block->g);
        block->cap = capacity;
    }
    memmove(block->g + at + count, block->g + at, (block->n - at)*sizeof *block->g);
    memcpy(block->g + at, glyph, count * sizeof *glyph);
    block->n += count;
}

/* Remove a range of glyphs from a block. */
void glyph_delete(Block *block, size_t at, size_t count)
{
    if (!count)
        return;
    memmove(block->g + at, block->g + at + count, (block->n - at - count)*sizeof *block->g);
    block->n -= count;
}

/* Insert a block into the document, transferring ownership of its fields. */
void doc_insert(Doc *doc, size_t at, Block block)
{
    if (doc->n == doc->cap) {
        doc->cap = doc->cap ? doc->cap * 2 : 32;
        doc->b = xrealloc(doc->b, doc->cap * sizeof *doc->b);
    }
    memmove(doc->b + at + 1, doc->b + at, (doc->n - at)*sizeof *doc->b);
    doc->b[at] = block;
    doc->n++;
}
