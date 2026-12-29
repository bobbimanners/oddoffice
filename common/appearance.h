#ifndef ODD_APPEARANCE_H
#define ODD_APPEARANCE_H
#include "odf.h"
enum { C_NORMAL, C_BAR, C_ACCENT, C_DIM, C_SELECT, C_MENU, C_HOT, C_DISABLED, C_MENU_SEL, C_COUNT};
typedef struct {
    const char *id, *label, *sgr[C_COUNT];
} Theme;
enum { BORDER_AUTO, BORDER_VT100, BORDER_UNICODE, BORDER_ASCII, BORDER_COUNT};
extern const Theme themes[];
extern const int theme_count;
extern const char *border_names[BORDER_COUNT];
int appearance_theme(const char *id);
int appearance_mode(int preferred, int unicode_ok);
const char *appearance_glyph(char ch, int mode);
void appearance_art(Buf *out, int mode, char ch, int n);
/* Session-local choice. The callers apply it only on acceptance. */
typedef struct {
    int is_border, selected, top, first, height;
    int drawn_rows, drawn_cols, drawn_theme, drawn_border, drawn_selected, drawn_top;
} Appearance;
void appearance_start(Appearance *a, int is_border, int selected);
void appearance_draw(Appearance *a, Buf *out, int rows, int cols, int theme, int border, int unicode_ok);
/* 1 apply, -1 cancel, 0 continue. A click selects; Enter applies. */
int appearance_key(Appearance *a, int k, int click_row);
#endif
