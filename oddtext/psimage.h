#ifndef ODDTEXT_PSIMAGE_H
#define ODDTEXT_PSIMAGE_H
/* Bounded compressed image data. No raster library is linked into Oddtext. */
typedef struct {
    int width, height, channels, bits, alpha, png, palette_count;
    unsigned char palette[768];
    Buf data;
} PsImage;
#define PICTURE_IMPORT_LIMIT (8u*1024u*1024u)
size_t psimage_candidate(Doc *doc, Block *block, size_t *frame);
int psimage_load_node(Doc *doc, size_t node, PsImage *image);
int psimage_level(Doc *doc, size_t node);
int psimage_read_file(const char *path, Buf *raw, PsImage *image);
void psimage_emit(FILE *out, const PsImage *image, double x, double y,
    double width, double height);
#endif
