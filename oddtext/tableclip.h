#ifndef ODDTEXT_TABLECLIP_H
#define ODDTEXT_TABLECLIP_H
#include "oddtext.h"
#include "officeclip.h"
/* Reuse the bounded ODDSHEET1/2 packet and its displayed TSV fallback. */
int tableclip_copy(Doc *doc, XmlTree *tree, size_t table, int *rows, int *cols);
int tableclip_insert(Doc *doc, XmlTree *tree, size_t block, const OfficeClip *clip, Buf *out);
#endif
