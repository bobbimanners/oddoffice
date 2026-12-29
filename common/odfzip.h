#ifndef ODFZIP_H
#define ODFZIP_H
#include "odf.h"
int odf_child(const char *dir, char *const argv[], Buf *output);
char *odf_absolute(const char *file);
int odf_extract(const char *file, const char *entry, Buf *buffer);
int odf_writeall(int f, const char *s, size_t n);
int odf_putfile(const char *dir, const char *name, const char *data, size_t len);
int odf_copyto(const char *src, int dst);
void odf_cleanup(const char *dir);
int odf_package_ok(const char *file, const char *mime_type, const char *kind);
#endif
