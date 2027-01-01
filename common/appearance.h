#ifndef ODD_APPEARANCE_H
#define ODD_APPEARANCE_H
#include "bytebuf.h"
enum { C_NORMAL, C_BAR, C_ACCENT, C_DIM, C_SELECT, C_MENU, C_HOT, C_DISABLED, C_MENU_SEL,
    /* Extended shared roles for calendars, modals and underlined menus. */
    C_DIALOG_HIGHLIGHT, C_WEEKEND, C_WEEKEND_HEAD, C_DIALOG, C_DIALOG_HEAD,
    C_DIALOG_BORDER, C_BUTTON, C_BUTTON_SEL, C_DIALOG_ACCENT, C_DIALOG_DIM,
    C_DIALOG_SEL, C_WEEKEND_GRID, C_PULL_SEL, C_PULL_HOT, C_PULL_HOT_SEL,
    C_PULL_BORDER, C_APP_NAME, C_WEEKDAY, C_WEEKDAY_GRID, C_WEEKDAY_HEAD, C_COUNT};
typedef struct {
    const char *id, *label, *sgr[C_COUNT];
} Theme;
enum { BORDER_AUTO, BORDER_VT100, BORDER_UNICODE, BORDER_ASCII, BORDER_COUNT};
extern Theme themes[];
extern const int theme_count;
extern const char *border_names[BORDER_COUNT];
int appearance_theme(const char *id);
int appearance_palette_config(const char *key, const char *value);
void appearance_palette_print(void);
int appearance_mode(int preferred, int unicode_ok);
/* Common mouse preference and reporting policy; drag tracking is optional. */
int appearance_mouse_enabled(int preference);
const char *appearance_mouse_sequence(int on, int drag);
const char *appearance_glyph(char ch, int mode);
const char *appearance_pip(int checked, int unicode_ok);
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
/* Shared confirmation button layout: Cancel first, then affirmative, then Save.
 * Coordinates use the callers' 1-based terminal convention. */
typedef struct {
    int count, x[3], width[3];
    const char *label[3];
} ConfirmButtons;
int appearance_confirm_buttons(ConfirmButtons *b, int x, int w, int save);
int appearance_confirm_hit(const ConfirmButtons *b, int x);
#endif
