#ifndef ODDTEXT_UI_H
#define ODDTEXT_UI_H
#ifdef CTRL
#undef CTRL
#endif
#define CTRL(c) ((c)&31)
#define ALT(c) (0x110100+(c))
enum {
    K_LEFT = 0x110000, K_RIGHT, K_UP, K_DOWN, K_HOME, K_END, K_PGUP, K_PGDN, K_DEL, K_F1, K_F2, K_F3, K_F4, K_F5,
    K_F6, K_F7, K_F8, K_F9, K_F10, K_F11, K_F12, K_DOC_HOME, K_DOC_END, K_SL, K_SR, K_SU, K_SD, K_WORDL, K_WORDR,
    K_RESIZE, K_EOF, K_ESC, K_MOUSE, K_PARAPREV, K_PARANEXT, K_BTAB
};
enum {
    M_FILE, M_EDIT, M_INSERT, M_FORMAT, M_VIEW, M_TABLE, M_OPTIONS, M_HELP, M_COUNT
};
enum {
    A_NONE, A_NEW, A_OPEN, A_SAVE, A_SAVE_AS, A_QUIT,
    A_UNDO, A_REDO, A_MARK, A_CLEAR, A_CUT, A_COPY, A_PASTE, A_FIND, A_NEXT, A_REPLACE, A_SELECT_ALL, A_STATS,
    A_PARAGRAPH, A_BREAK, A_TAB, A_LIST, A_INSERT_TABLE,
    A_BOLD, A_ITALIC, A_UNDERLINE, A_STYLE, A_PROPERTIES,
    A_REVEAL, A_TREE, A_OUTLINE, A_REDRAW, A_GRID, A_ADD_ROW, A_DEL_ROW, A_ADD_COL, A_DEL_COL,
    A_THEME, A_BORDERS, A_MOUSE, A_RELOAD, A_HELP, A_KEYS, A_ABOUT,
    A_MENU_FILE, A_MENU_EDIT, A_MENU_INSERT, A_MENU_FORMAT, A_MENU_VIEW, A_MENU_TABLE, A_MENU_OPTIONS, A_MENU_HELP,
    A_MENU,
    A_LEFT, A_RIGHT, A_UP, A_DOWN, A_HOME, A_END, A_PGUP, A_PGDN, A_DOC_HOME, A_DOC_END, A_WORDL, A_WORDR, A_SL,
    A_SR, A_SU, A_SD, A_BACKSPACE, A_DELETE, A_CANONICALIZE, A_PARAPREV, A_PARANEXT, A_LIST_INDENT, A_LIST_OUTDENT,
    A_CLEAR_FORMAT, A_RECOVERY, A_NAMED_STYLES, A_HEADING_LEVEL, A_LIST_GROUP_JOIN, A_PAGE_BREAK, A_HYPERLINK,
    A_SECTION, A_FOOTNOTE, A_ENDNOTE, A_METADATA, A_TOC, A_HEADER, A_FOOTER, A_HEADING_PREV, A_HEADING_NEXT, A_BODY_FOLD,
    A_UNFOLD_ALL, A_OUTLINE_PANE, A_REF_PREV, A_REF_NEXT, A_POSTSCRIPT, A_ALIGNMENT, A_DEFAULT_STYLE, A_PRINT, A_PREVIEW, A_PDF, A_PAGE_SETUP, A_HTML, A_MARKDOWN, A_DIAGNOSTICS, A_SPELL, A_SHARED_COPY, A_SHARED_PASTE, A_SHARED_TEXT, A_SHARED_CLEAR, A_SHARED_CUT, A_MERGE_CELLS, A_SPLIT_CELL, A_TABLE_FORMAT, A_PICTURE, A_FONT, A_FONT_SIZE, A_STRIKE, A_SUPER, A_SUB, A_SPECIAL, A_LIST_NUMBERING, A_CAPTION, A_FIND_PREV, A_COUNT
};
enum {
    C_NORMAL, C_BAR, C_ACCENT, C_DIM, C_SELECT, C_MENU, C_HOT, C_DISABLED, C_MENU_SEL, C_COUNT
};
typedef struct {
    const char *id, *label, *defaults;
    int menu;
    char mnemonic;
} Command;
typedef struct {
    const char *id, *label;
    const char *sgr[C_COUNT];
} Theme;
enum {
    BORDER_AUTO, BORDER_VT100, BORDER_UNICODE, BORDER_ASCII, BORDER_COUNT
};
extern const char *border_names[BORDER_COUNT];
#define FONT_MAP_MAX 16
typedef struct {
    int key[A_COUNT][12];
    int theme, mouse, borders;
    char path[4096], warning[256];
    char print_command[512], preview_command[512], spell_dictionary[512];
    int font_map_count, font_map_target[FONT_MAP_MAX];
    char font_map_source[FONT_MAP_MAX][96];
} UiConfig;
extern const Command commands[A_COUNT];
extern const Theme themes[];
extern const int theme_count;
extern const char *menu_names[M_COUNT];
extern const char menu_mnemonics[M_COUNT];
int ui_font_family(const char *name);
extern const char *const ui_font_names[8];
void ui_defaults(UiConfig *c);
void ui_load(UiConfig *c);
void ui_print(const UiConfig *c);
int ui_action(const UiConfig *c, int key);
void ui_keyname(int key, char *buf, size_t n);
void ui_keys(const UiConfig *c, int action, char *buf, size_t n, int primary);
#endif
