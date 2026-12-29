/* Shared terminal palette, borders and full-screen appearance chooser. */
#include "appearance.h"
#include "keys.h"
#include <strings.h>
#define S(x) "\033[" x "m"
const Theme themes[] = {
    {
        "classic",
        "Classic - white on blue, cyan menus",
        {
            S("0;37;44"),
            S("0;30;46"),
            S("0;1;36;44"),
            S("0;36;44"),
            S("0;30;47"),
            S("0;30;46"),
            S("0;1;34;46"),
            S("0;34;46"),
            S("0;1;37;44")
        }
    },
    {
        "terminal",
        "Terminal defaults",
        {S("0"), S("0;7"), S("0;36"), S("0;2"), S("0;7"), S("0;7"), S("0;1;7"), S("0;2;7"), S("0;1;4")}
    },
    {
        "light",
        "Paper - black on white",
        {
            S("0;30;47"),
            S("0;37;44"),
            S("0;34;47"),
            S("0;2;30;47"),
            S("0;37;44"),
            S("0;37;44"),
            S("0;1;36;44"),
            S("0;2;37;44"),
            S("0;30;46")
        }
    },
    {
        "amber",
        "Amber phosphor",
        {
            S("0;33;40"),
            S("0;30;43"),
            S("0;1;33;40"),
            S("0;2;33;40"),
            S("0;30;43"),
            S("0;30;43"),
            S("0;1;30;43"),
            S("0;2;30;43"),
            S("0;1;33;40")
        }
    },
    {
        "mono",
        "Monochrome",
        {
            S("0;37;40"),
            S("0;30;47"),
            S("0;1;37;40"),
            S("0;2;37;40"),
            S("0;30;47"),
            S("0;30;47"),
            S("0;1;30;47"),
            S("0;2;30;47"),
            S("0;1;37;40")
        }
    }
};
const int theme_count = sizeof themes / sizeof *themes;
const char *border_names[BORDER_COUNT] = {"auto", "vt100", "unicode", "ascii"};
int appearance_theme(const char *id)
{
    int i;
    for (i = 0; i < theme_count; i++)
        if (!strcasecmp(id, themes[i].id))
            return i;
    if (!strcasecmp(id, "white"))
        return 2;
    if (!strcasecmp(id, "black"))
        return 4;
    return -1;
}

int appearance_mode(int preferred, int unicode_ok)
{
    const char *t = getenv("TERM");
    if (preferred != BORDER_AUTO)
        return preferred == BORDER_UNICODE && !unicode_ok ? BORDER_ASCII : preferred;
    if (!t || !*t || !strcmp(t, "dumb"))
        return BORDER_ASCII;
    if (!strncmp(t, "linux", 5))
        return unicode_ok ? BORDER_UNICODE : BORDER_VT100;
    if (strstr(t, "xterm") || strstr(t, "rxvt") || strstr(t, "screen") || strstr(t, "tmux") || strstr(t,
            "vt") ||
        strstr(t, "ansi") || strstr(t, "kitty") || strstr(t, "alacritty") || strstr(t, "foot"))
        return BORDER_VT100;
    return BORDER_ASCII;
}

const char *appearance_glyph(char ch, int mode)
{
    if (mode != BORDER_UNICODE)
        return ch == 'q' ? "-" : ch == 'x' ? "|" : "+";
    switch (ch) {
    case 'l':
        return "┌";
    case 'k':
        return "┐";
    case 'm':
        return "└";
    case 'j':
        return "┘";
    case 'q':
        return "─";
    case 'x':
        return "│";
    case 't':
        return "├";
    case 'u':
        return "┤";
    case 'w':
        return "┬";
    case 'v':
        return "┴";
    case 'n':
        return "┼";
    }
    return "+";
}

void appearance_art(Buf *out, int mode, char ch, int n)
{
    const char *s;
    if (n <= 0)
        return;
    if (mode == BORDER_VT100) {
        str(out, "\033(0");
        while (n--)
            add(out, &ch, 1);
        str(out, "\033(B");
    } else {
        s = appearance_glyph(ch, mode);
        while (n--)
            str(out, s);
    }
}

void appearance_start(Appearance *a, int is_border, int selected)
{
    memset(a, 0, sizeof *a);
    a->is_border = is_border;
    a->selected = selected;
    a->drawn_selected = -1;
}

static void paint(Buf *b, int theme, int role)
{
    str(b, themes[theme].sgr[role]);
}

/* All picker labels are deliberately ASCII. Clip and optionally pad them
 * without allocating, including narrow terminals. */
static void label(Buf *b, const char *s, int w, int pad)
{
    int n = (int) strlen(s);
    if (w < 0)
        return;
    if (n > w)
        n = w;
    add(b, s, n);
    if (pad)
        while (n++ < w)
            str(b, " ");
}

void appearance_draw(Appearance *a, Buf *b, int rows, int cols, int theme, int border, int unicode_ok)
{
    int full, i, j, w, y, mode, count = a->is_border ? BORDER_COUNT : theme_count, preview;
    if (rows < 5 || cols < 12)
        return;
    if (a->is_border)
        border = a->selected;
    else
        theme = a->selected;
    preview = rows >= 12 && cols >= 24;
    a->first = 3;
    a->height = preview ? rows - 7 : rows - 3;
    if (a->selected < a->top)
        a->top = a->selected;
    if (a->selected >= a->top + a->height)
        a->top = a->selected - a->height + 1;
    if (a->top > count - a->height)
        a->top = count > a->height ? count - a->height : 0;
    full = a->drawn_rows != rows || a->drawn_cols != cols || a->drawn_theme != theme;
    if (!full && a->drawn_border == border && a->drawn_selected == a->selected && a->drawn_top == a->top)
        return;
    if (full) {
        paint(b, theme, C_NORMAL);
        str(b, "\033[2J\033[H\033[?25l");
        paint(b, theme, C_BAR);
        str(b, "\033[2K ");
        label(b, a->is_border ? "Line drawing (live preview)" : "Colour theme (live preview)", cols - 2, 0);
        paint(b, theme, C_NORMAL);
    }
    w = cols - 2;
    if (w > 53)
        w = 53;
    for (j = 0; j < a->height && a->top + j < count; j++) {
        i = a->top + j;
        if (!full && a->drawn_top == a->top && i != a->selected && i != a->drawn_selected)
            continue;
        fmt(b, "\033[%d;2H", a->first + j);
        paint(b, theme, i == a->selected ? C_SELECT : C_NORMAL);
        label(b, a->is_border ? border_names[i] : themes[i].label, w, 1);
    }
    if (preview && (full || a->drawn_border != border)) {
        y = rows - 4;
        mode = appearance_mode(border, unicode_ok);
        fmt(b, "\033[%d;2H", y);
        paint(b, theme, C_MENU);
        appearance_art(b, mode, 'l', 1);
        appearance_art(b, mode, 'q', 1);
        str(b, " Preview ");
        appearance_art(b, mode, 'q', w - 12);
        appearance_art(b, mode, 'k', 1);
        fmt(b, "\033[%d;2H", y + 1);
        appearance_art(b, mode, 'x', 1);
        paint(b, theme, C_MENU);
        label(b, " Menu and dialog borders", w - 2, 1);
        appearance_art(b, mode, 'x', 1);
        fmt(b, "\033[%d;2H", y + 2);
        appearance_art(b, mode, 'm', 1);
        appearance_art(b, mode, 'q', w - 2);
        appearance_art(b, mode, 'j', 1);
    }
    if (full) {
        fmt(b, "\033[%d;1H", rows);
        paint(b, theme, C_BAR);
        str(b, "\033[2K ");
        label(b, "Up/Down or click   Enter apply   Esc cancel", cols - 2, 0);
    }
    paint(b, theme, C_NORMAL);
    a->drawn_rows = rows;
    a->drawn_cols = cols;
    a->drawn_theme = theme;
    a->drawn_border = border;
    a->drawn_selected = a->selected;
    a->drawn_top = a->top;
}

int appearance_key(Appearance *a, int k, int click_row)
{
    int count = a->is_border ? BORDER_COUNT : theme_count, i;
    if (k == K_ESC || k == K_EOF)
        return -1;
    if (k == 13 || k == 10)
        return 1;
    if (k == K_UP || k == K_LEFT) {
        if (a->selected > 0)
            a->selected--;
    } else if (k == K_DOWN || k == K_RIGHT) {
        if (a->selected + 1 < count)
            a->selected++;
    } else if (k == K_HOME)
        a->selected = 0;
    else if (k == K_END)
        a->selected = count - 1;
    else if (k == K_MOUSE && click_row >= a->first && click_row < a->first + a->height) {
        i = a->top + click_row - a->first;
        if (i < count)
            a->selected = i;
    }
    return 0;
}
