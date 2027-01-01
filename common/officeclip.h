#ifndef ODD_OFFICECLIP_H
#define ODD_OFFICECLIP_H
#include "bytebuf.h"
#define OFFCLIP_LIMIT (512u * 1024u)
#define OFFCLIP_TEXT 0
#define OFFCLIP_ODT 1
#define OFFCLIP_ODS 2
#define OFFCLIP_EVENT 3
#define OFFCLIP_NOTE 4
extern char error_msg[512];
typedef struct {
    int kind, x11;
    char id[64];
    Buf text, rich;
} OfficeClip;
/* All backends use the same packet; rich data is private to Oddoffice. */
int officeclip_config(const char *mode);
const char *officeclip_mode(void);
int officeclip_put(int kind, const Buf *text, const Buf *rich, char id[64]);
int officeclip_get(OfficeClip *clip);
void officeclip_free(OfficeClip *clip);
int officeclip_clear(void);
#endif
