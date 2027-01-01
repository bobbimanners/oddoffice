/* Shared terminal palette, borders and full-screen appearance chooser. */
#include "appearance.h"
#include "keys.h"
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define S(x) "\033[" x "m"
Theme themes[] = {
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
            S("0;1;37;44"),
            S("0;30;43"),
            S("0;37;40"),
            S("0;1;33;40"),
            S("0;30;46"),
            S("0;1;30;46"),
            S("0;30;46"),
            S("0;37;44"),
            S("0;1;30;43"),
            S("0;1;34;46"),
            S("0;34;46"),
            S("0;37;44"),
            S("0;36;40"),
            S("0;1;37;44"),
            S("0;30;46;4"),
            S("0;1;37;44;4"),
            S("0;30;46"),
            S("0;1;33;44"),
            S("0;37;44"),
            S("0;36;44"),
            S("0;1;36;44")
        }
    },
    {
        "terminal",
        "Terminal defaults",
        {
            S("0"),
            S("0;7"),
            S("0;36"),
            S("0;2"),
            S("0;7"),
            S("0;7"),
            S("0;1;7"),
            S("0;2;7"),
            S("0;1;4"),
            S("0;30;43"),
            S("0;37;40"),
            S("0;1;33;40"),
            S("0;30;47"),
            S("0;1;30;46"),
            S("0;30;46"),
            S("0;37;44"),
            S("0;30;43"),
            S("0;1;34;47"),
            S("0;34;47"),
            S("0;30;46"),
            S("0;36;40"),
            S("0;1;4"),
            S("0;7;4"),
            S("0;1;4;4"),
            S("0;7"),
            S("0;1;33"),
            S("0"),
            S("0;2"),
            S("0;36")
        }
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
            S("0;30;46"),
            S("0;30;43"),
            S("0;37;40"),
            S("0;1;33;40"),
            S("0;30;47"),
            S("0;1;37;44"),
            S("0;37;44"),
            S("0;37;44"),
            S("0;30;43"),
            S("0;1;34;47"),
            S("0;34;47"),
            S("0;30;46"),
            S("0;36;40"),
            S("0;30;46"),
            S("0;37;44;4"),
            S("0;30;46;4"),
            S("0;37;44"),
            S("0;1;34;47"),
            S("0;30;47"),
            S("0;2;30;47"),
            S("0;34;47")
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
            S("0;1;33;40"),
            S("0;30;43"),
            S("0;2;33;40"),
            S("0;1;33;40"),
            S("0;33;40"),
            S("0;1;30;43"),
            S("0;30;43"),
            S("0;33;40;4"),
            S("0;1;30;43"),
            S("0;1;33;40"),
            S("0;2;33;40"),
            S("0;30;43"),
            S("0;2;33;40"),
            S("0;1;33;40"),
            S("0;30;43;4"),
            S("0;1;33;40;4"),
            S("0;30;43"),
            S("0;1;33;40"),
            S("0;33;40"),
            S("0;2;33;40"),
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
            S("0;1;37;40"),
            S("0;30;47"),
            S("0;2;37;40"),
            S("0;1;37;40"),
            S("0;37;40"),
            S("0;1;30;47"),
            S("0;30;47"),
            S("0;37;40;4"),
            S("0;1;30;47"),
            S("0;1;37;40"),
            S("0;2;37;40"),
            S("0;30;47"),
            S("0;2;37;40"),
            S("0;1;37;40"),
            S("0;30;47;4"),
            S("0;1;37;40;4"),
            S("0;30;47"),
            S("0;1;37;40"),
            S("0;37;40"),
            S("0;2;37;40"),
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

/* Semantic palette overrides. Fixed storage avoids changing the
 * allocation requirements or lifetime of the built-in themes. */
static const char *role_names[C_COUNT] = {
    "normal", "bar", "accent", "dim", "select", "menu", "hot", "disabled", "menu-selected",
    "dialog-highlight", "weekend", "weekend-head", "dialog", "dialog-head",
    "dialog-border", "button", "button-selected", "dialog-accent", "dialog-dim",
    "dialog-selected", "weekend-grid", "pull-selected", "pull-hot", "pull-hot-selected",
    "pull-border", "app-name", "weekday", "weekday-grid", "weekday-head"
};
static char palette[sizeof themes / sizeof *themes][C_COUNT][96];
static int colour_code(const char *value, int bg)
{
    static const char *names[] = {"black","red","green","yellow","blue","magenta","cyan","white"};
    int i;
    for (i = 0; i < 8; i++)
        if (!strcasecmp(value, names[i])) return (bg ? 40 : 30)+i;
    if (!strcasecmp(value, "default")) return bg ? 49 : 39;
    return -1;
}
/* Full numeric SGR sequences are restricted to portable colour/attribute
 * codes. The parser never accepts raw escape sequences. */
static int sgr_valid(const char *value)
{
    const char *p = value;
    char *end;
    long n;
    if (!*p || strlen(p) > 75) return 0;
    for (;;) {
        if (*p < '0' || *p > '9') return 0;
        n = strtol(p, &end, 10);
        if (!(n == 0 || n == 1 || n == 2 || n == 3 || n == 4 || n == 5 ||
            n == 7 || n == 9 || n == 22 || n == 23 || n == 24 || n == 25 ||
            n == 27 || n == 29 || (n >= 30 && n <= 37) || n == 39 ||
            (n >= 40 && n <= 47) || n == 49)) return 0;
        if (!*end) return 1;
        if (*end != ';') return 0;
        p = end+1;
    }
}
static void palette_set(int t, int r, const char *value, int component, int code)
{
    char result[96];
    const char *p;
    char *end;
    int n, used = 0;
    if (!component) snprintf(result, sizeof result, value[0] == '0' && (value[1] == 0 || value[1] == ';') ? "\033[%sm" : "\033[0;%sm", value);
    else {
        p = themes[t].sgr[r]+2;
        strcpy(result, "\033[");
        used = 2;
        while (*p >= '0' && *p <= '9') {
            n = (int)strtol(p, &end, 10);
            if (!(component == 1 ? (n >= 30 && n <= 39) : (n >= 40 && n <= 49))) {
                if (used > 78) break;
                used += snprintf(result+used, sizeof result-used, "%d;", n);
            }
            p = *end == ';' ? end+1 : end;
        }
        snprintf(result+used, sizeof result-used, "%dm", code);
    }
    strcpy(palette[t][r], result);
    themes[t].sgr[r] = palette[t][r];
}

int appearance_palette_config(const char *key, const char *value)
{
    char name[96], *role, *component_name;
    int t, r, component = 0, code = 0;
    if (strncmp(key, "palette.", 8) || strlen(key+8) >= sizeof name) return 0;
    strcpy(name, key+8);
    role = strchr(name, '.');
    if (!role) return 0;
    *role++ = 0;
    t = appearance_theme(name);
    if (t < 0) return 0;
    component_name = strchr(role, '.');
    if (component_name) {
        *component_name++ = 0;
        if (!strcmp(component_name, "fg")) component = 1;
        else if (!strcmp(component_name, "bg")) component = 2;
        else return 0;
        code = colour_code(value, component == 2);
        if (code < 0) return 0;
    } else if (!sgr_valid(value)) return 0;
    for (r = 0; r < C_COUNT; r++) if (!strcmp(role, role_names[r])) break;
    if (r == C_COUNT) return 0;
    palette_set(t, r, value, component, code);
    /* Day background applies to body, grid lines and date header;
     * subsequent explicit grid/head assignments can override it. */
    if (component == 2 && (r == C_WEEKDAY || r == C_WEEKEND)) {
        palette_set(t, r == C_WEEKDAY ? C_WEEKDAY_GRID : C_WEEKEND_GRID, value, component, code);
        palette_set(t, r == C_WEEKDAY ? C_WEEKDAY_HEAD : C_WEEKEND_HEAD, value, component, code);
    }
    return 1;
}

void appearance_palette_print(void)
{
    int t, r;
    char value[96];
    size_t n;
    for (t = 0; t < theme_count; t++)
        for (r = 0; r < C_COUNT; r++)
            if (palette[t][r][0]) {
                n = strlen(palette[t][r]+2);
                memcpy(value, palette[t][r]+2, n-1);
                value[n-1] = 0;
                printf("palette.%s.%s = %s\n", themes[t].id, role_names[r], value);
            }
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

int appearance_mouse_enabled(int preference)
{
    const char *t = getenv("TERM");
    if (preference != 0)
        return preference == 1;
    return t && (strstr(t, "xterm") || strstr(t, "rxvt") || strstr(t, "screen") ||
        strstr(t, "tmux") || strstr(t, "kitty") || strstr(t, "alacritty") || strstr(t, "foot"));
}

const char *appearance_mouse_sequence(int on, int drag)
{
    if (drag)
        return on ? "\033[?1000h\033[?1002h\033[?1006h" : "\033[?1006l\033[?1002l\033[?1000l";
    return on ? "\033[?1000h\033[?1006h" : "\033[?1006l\033[?1000l";
}

const char *appearance_pip(int checked, int unicode_ok)
{
    return !checked ? " " : unicode_ok ? "\342\200\242" : "*";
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

static void position(Buf *b, int y, int x)
{
    char s[48];
    sprintf(s, "\033[%d;%dH", y, x);
    str(b, s);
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
        position(b, a->first + j, 2);
        paint(b, theme, i == a->selected ? C_SELECT : C_NORMAL);
        label(b, a->is_border ? border_names[i] : themes[i].label, w, 1);
    }
    if (preview && (full || a->drawn_border != border)) {
        y = rows - 4;
        mode = appearance_mode(border, unicode_ok);
        position(b, y, 2);
        paint(b, theme, C_MENU);
        appearance_art(b, mode, 'l', 1);
        appearance_art(b, mode, 'q', 1);
        str(b, " Preview ");
        appearance_art(b, mode, 'q', w - 12);
        appearance_art(b, mode, 'k', 1);
        position(b, y + 1, 2);
        appearance_art(b, mode, 'x', 1);
        paint(b, theme, C_MENU);
        label(b, " Menu and dialog borders", w - 2, 1);
        appearance_art(b, mode, 'x', 1);
        position(b, y + 2, 2);
        appearance_art(b, mode, 'm', 1);
        appearance_art(b, mode, 'q', w - 2);
        appearance_art(b, mode, 'j', 1);
    }
    if (full) {
        position(b, rows, 1);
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


int appearance_confirm_buttons(ConfirmButtons *b, int x, int w, int save)
{
    int i, total = 0;
    b->count = save ? 3 : 2;
    b->label[0] = "[ Cancel ]";
    b->label[1] = save ? "[ Discard ]" : "[ OK ]";
    b->label[2] = "[ Save ]";
    if (save && w < 35) {
        b->label[0] = "[Cancel]";
        b->label[1] = w >= 29 ? "[Discard]" : "[No]";
        b->label[2] = "[Save]";
    } else if (!save && w < 21) {
        b->label[0] = "[Cancel]";
        b->label[1] = "[OK]";
    }
    for (i = 0; i < b->count; i++) {
        b->width[i] = (int)strlen(b->label[i]);
        total += b->width[i];
    }
    total += b->count - 1;
    if (total + 4 > w)
        return 0;
    x += (w - total) / 2;
    for (i = 0; i < b->count; i++) {
        b->x[i] = x;
        x += b->width[i] + 1;
    }
    return 1;
}

int appearance_confirm_hit(const ConfirmButtons *b, int x)
{
    int i;
    for (i = 0; i < b->count; i++)
        if (x >= b->x[i] && x < b->x[i] + b->width[i])
            return i;
    return -1;
}
