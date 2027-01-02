#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE
#include "../common/suite.h"
#include "../common/officeclip.h"
#include <locale.h>
#include <wchar.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <fcntl.h>
#include <ctype.h>
#include <sys/select.h>
#include <sys/wait.h>
#include "../common/appearance.h"
#include "../common/keys.h"
/* The notebook index owns the filenames; tree rows refer to index entries. */
static char root[2048], **names;
static int count, sel, top, rows = 24, cols = 80, theme, raw, offset, focus, cursor;
static SuiteStatus status;
#define DEFAULT_CALENDAR_COMMAND "oddcal new --calendar ToDo --title \"$ODDJOB_TITLE\" --notes \"$ODDJOB_BODY\""
static char calendar_command[4096] = DEFAULT_CALENDAR_COMMAND;
static int borders = BORDER_AUTO, mouse_pref = 0, mx, my, mb, drag;
static SuiteBinding bindings[] = {
    {"new", 'n', "Ctrl-N, n", {0}},
    {"quit", 'q', "Alt-Q", {0}},
    {"menu", K_F10, "Alt-;, F10", {0}},
    {"help", K_F1, "F1, Alt-?, ?", {0}},
    {"find", '/', "Ctrl-F, F3, /", {0}},
    {"refresh", 'r', "Ctrl-R, r", {0}},
    {"redraw", 12, "Ctrl-L", {0}},
    {"edit", 13, "Enter", {0}},
    {"external-editor", 'e', "e", {0}},
    {"cut", 24, "Ctrl-X", {0}},
    {"copy", 3, "Ctrl-C", {0}},
    {"paste", 22, "Ctrl-V", {0}},
    {"delete", 'd', "Delete, d", {0}},
    {"metadata", 'm', "m", {0}},
    {"copy-to-calendar", 'Y', "Y", {0}},
    {"pin", 'p', "p", {0}},
    {"archive", 'a', "a", {0}},
    {"archived", 'v', "v", {0}},
    {"hide-completed", 'h', "h", {0}},
    {"tag", 'g', "g", {0}},
    {"theme", 't', "t", {0}},
    {"borders", 'b', "b", {0}},
    {"mouse", 'l', "l", {0}},
    {"keybindings", K_F4, "", {0}},
    {"manage-labels", 'L', "L", {0}},
    {"rename-label", K_F2, "F2", {0}},
    {"progress", 'C', "C", {0}},
    {"pane-narrower", '[', "[", {0}},
    {"pane-wider", ']', "]", {0}},
    {"about", 'i', "i", {0}},
    {"reset", 'z', "z", {0}},
    {"check", ' ', "Space", {0}},
    {"move-down", 'j', "j", {0}},
    {"move-up", 'k', "k", {0}},
    {"outdent", '<', "<", {0}},
    {"indent", '>', ">", {0}},
    {"pane", 9, "Tab", {0}},
    {"left", K_LEFT, "Left", {0}},
    {"right", K_RIGHT, "Right", {0}},
    {"up", K_UP, "Up", {0}},
    {"down", K_DOWN, "Down", {0}},
    {"home", K_HOME, "Home", {0}},
    {"end", K_END, "End", {0}},
    {"page-up", K_PGUP, "PageUp", {0}},
    {"page-down", K_PGDN, "PageDown", {0}},
    {"menu.file", ALT('f'), "Alt-F", {0}},
    {"menu.edit", ALT('e'), "Alt-E", {0}},
    {"menu.view", ALT('v'), "Alt-V", {0}},
    {"menu.options", ALT('o'), "Alt-O", {0}},
    {"menu.help", ALT('h'), "Alt-H", {0}},
};
#define NB ((int)(sizeof bindings/sizeof *bindings))
static void prefs(int write);
/* Terminal lifecycle: restore the original terminal for external editors. */
static struct termios saved;
static volatile sig_atomic_t stop;
static void restore(void) {
    if (raw) {
        fputs(appearance_mouse_sequence(0, 1), stdout);
        tcsetattr(0, TCSAFLUSH, &saved);
        fputs("\033[0m\033[?25h\033[?1049l", stdout);
        fflush(stdout);
        raw = 0;
    }
}

static void sig(int n) {
    (void) n;
    stop = 1;
}

static int enter(void) {
    struct termios t;
    if (tcgetattr(0, &saved)) return 0;
    t = saved;
    t.c_lflag &= ~ (ICANON | ECHO | ISIG | IEXTEN);
    t.c_iflag &= ~ (IXON | ICRNL);
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    if (tcsetattr(0, TCSAFLUSH, &t)) return 0;
    raw = 1;
    fputs(appearance_mouse_sequence(appearance_mouse_enabled(mouse_pref), 1), stdout);
    fputs("\033[?1049h\033[?25l", stdout);
    return 1;
}

static void path(char *p, const char *n) {
    sprintf(p, "%s/%s", root, n);
}

typedef struct {
    char title[256], tags[256], colour[32], created[40];
    int pinned, archived, calendar_event, done, total;
    size_t body;
} Meta;
static Meta *meta;
static char query[256], tag[256];
static int search_scope, search_case;
static int archived, hide_done, progress = 1, pane_percent = 33;
static char **closed_groups;
static int nclosed;
static char group_setting[256];
static int collapsed(const char *g) {
    int i;
    for (i = 0; i < nclosed; i++) if (!strcasecmp(g, closed_groups[i])) return i + 1;
    return 0;
}

static void setcollapsed(const char *g, int on) {
    int i = collapsed(g) - 1;
    char **v;
    if (on && i < 0) {
        v = realloc(closed_groups, (nclosed + 1) * sizeof *v);
        if (!v) return;
        closed_groups = v;
        v[nclosed] = strdup(g);
        if (v[nclosed]) nclosed++;
    } else if (!on && i >= 0) {
        free(closed_groups[i]);
        closed_groups[i] = closed_groups[--nclosed];
    }
}

static int pane_width(void) {
    int w = cols * pane_percent / 100;
    if (w < 12) w = 12;
    if (w > cols - 15) w = cols - 15;
    return w;
}

static int menu_at(int x) {
    return x < 1 || x > 37 ? - 1: x < 8 ? 0: x < 15 ? 1: x < 22 ? 2: x < 32 ? 3: 4;
}

static char *load(const char *, size_t * );
static size_t endline(const char *, size_t);
static int contains(const char *s, const char *q) {
    const char *a, *b;
    for (; *s; s++) {
        for (a = s, b = q; *a && *b && tolower((unsigned char) * a) == tolower((unsigned char) * b); a++, b++);
        if (!* b) return 1;
    }
    return !* q;
}

static int search_contains(const char *s, const char *q) {
    return search_case ? strstr(s, q) != NULL : contains(s, q);
}

static void value(char *out, size_t cap, const char *s, size_t n) {
    while (n && ( *s == ' ' || *s == '\t')) s++, n--;
    while (n && (s[n - 1] == '\r' || s[n - 1] == ' ')) n--;
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') s++, n -= 2;
    if (n >= cap) n = cap - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

/* Read the supported front matter subset; malformed headers fall back to filename titles. */
static Meta parse(const char *s, const char *name) {
    Meta m;
    size_t a, b;
    char v[256];
    memset(&m, 0, sizeof m);
    value(m.title, sizeof m.title, name, strlen(name) - 3);
    if (strncmp(s, "---\n", 4) && strncmp(s, "---\r\n", 5)) return m;
    a = endline(s, 0) + 1;
    while (s[a]) {
        b = endline(s, a);
        if ((b - a == 3 && !memcmp(s + a, "---", 3)) || (b - a == 4 && !memcmp(s + a, "---\r", 4))) {
            m.body = b + (s[b] != 0);
            return m;
        }
        if (!strncmp(s + a, "title:", 6)) value(m.title, sizeof m.title, s + a + 6, b - a - 6);
        if (!strncmp(s + a, "tags:", 5) || !strncmp(s + a, "labels:", 7)) {
            size_t k = s[a] == 't' ? 5: 7;
            size_t l = b - a - k;
            const char *t = s + a + k;
            while (l && isspace((unsigned char) * t)) t++, l--;
            if (l >= sizeof m.tags) l = sizeof m.tags - 1;
            memcpy(m.tags, t, l);
            m.tags[l] = 0;
        }
        if (!strncmp(s + a, "created:", 8)) value(m.created, sizeof m.created, s + a + 8, b - a - 8);
        if (!strncmp(s + a, "colour:", 7)) value(m.colour, sizeof m.colour, s + a + 7, b - a - 7);
        if (!strncmp(s + a, "pinned:", 7)) {
            value(v, sizeof v, s + a + 7, b - a - 7);
            m.pinned = !strcmp(v, "true");
        }
        if (!strncmp(s + a, "calendar_event:", 15)) {
            value(v, sizeof v, s + a + 15, b - a - 15);
            m.calendar_event = !strcmp(v, "true");
        }
        if (!strncmp(s + a, "archived:", 9)) {
            value(v, sizeof v, s + a + 9, b - a - 9);
            m.archived = !strcmp(v, "true");
        }
        a = b + (s[b] != 0);
    }
    memset(&m, 0, sizeof m);
    value(m.title, sizeof m.title, name, strlen(name) - 3);
    return m;
}

/* Match complete comma-separated tags in the supported YAML subset. */
static int tagmatch(const char *s, const char *q) {
    char v[256];
    const char *a;
    size_t n;
    if (!* q) return 1;
    while (*s) {
        while (*s == '[' || *s == ',' || isspace((unsigned char) * s)) s++;
        a = s;
        while (*s && *s != ',' && *s != ']') s++;
        n = s - a;
        value(v, sizeof v, a, n);
        if (strlen(v) == strlen(q) && contains(v, q)) return 1;
        if (*s) s++;
    }
    return 0;
}

typedef struct {
    int note;
    char group[256];
} TreeRow;
static TreeRow *tree;
static int ntree, treepos;
static int note_selected(void) {
    return count && treepos < ntree && tree[treepos].note >= 0;
}

static int item(const char *, size_t);
static int checked(const char *);
static void tally(Meta *m, const char *s) {
    size_t a = m->body;
    m->done = m->total = 0;
    while (s[a]) {
        if (item(s, a)) {
            m->total++;
            if (checked(s + a)) m->done++;
        }
        a = endline(s, a);
        if (s[a]) a++;
    }
}

static int treecmp(const void *a, const void *b) {
    const TreeRow *x = a, *y = b;
    int c = strcasecmp(x->group, y->group);
    if (c) return c;
    return x->note - y->note;
}

static void treeadd(int note, const char *group) {
    TreeRow *v;
    int i;
    for (i = 0; i < ntree; i++) if (tree[i].note == note && !strcasecmp(tree[i].group, group)) return;
    v = realloc(tree, (ntree + 1) * sizeof * tree);
    if (!v) return;
    tree = v;
    tree[ntree].note = note;
    strcpy(tree[ntree++].group, group);
}

/* Build the label tree from visible notes. A note can have several rows, but only one file. */
static void treebuild(void) {
    int i, j, before;
    const char *p, *a;
    char v[256];
    free(tree);
    tree = NULL;
    ntree = 0;
    for (i = 0; i < count; i++) {
        before = ntree;
        p = meta[i].tags;
        while (*p) {
            while (*p == '[' || *p == ']' || *p == ',' || isspace((unsigned char) * p)) p++;
            a = p;
            while (*p && *p != ',' && *p != ']') p++;
            value(v, sizeof v, a, p - a);
            if (*v) treeadd(i, v);
        }
        if (before == ntree) treeadd(i, "Untagged");
    }
    if (ntree) qsort(tree, ntree, sizeof * tree, treecmp);
    for (i = ntree - 1; i >= 0; i--) if (i == 0 || strcasecmp(tree[i].group, tree[i - 1].group)) {
        TreeRow *v = realloc(tree, (ntree + 1) * sizeof * tree);
        if (!v) continue;
        tree = v;
        memmove(tree + i + 1, tree + i, (ntree - i) * sizeof * tree);
        tree[i].note = - 1;
        ntree++;
    }
    for (i = 0, j = 0; i < ntree; i++) if (tree[i].note < 0 || !collapsed(tree[i].group)) tree[j++] = tree[i];
    ntree = j;
    treepos = 0;
    for (j = 0; j < ntree; j++) if (tree[j].note == sel) {
        treepos = j;
        break;
    }
}

static void treeselect(int i) {
    if (i >= 0 && i < ntree) {
        treepos = i;
        if (tree[i].note >= 0) sel = tree[i].note;
        offset = cursor = 0;
    }
}

static void treemove(int d) {
    int i = treepos + d;
    treeselect(i);
}

static void toggle_group(void) {
    int i;
    if (!ntree || tree[treepos].note >= 0) return;
    strcpy(group_setting, tree[treepos].group);
    setcollapsed(group_setting, !collapsed(group_setting));
    prefs(6);
    treebuild();
    for (i = 0; i < ntree; i++) if (tree[i].note < 0 && !strcasecmp(tree[i].group, group_setting)) {
        treeselect(i);
        break;
    }
}

/* Reload the directory, apply filters and preserve the selected filename when possible. */
static void scan(void) {
    DIR *d;
    struct dirent * e;
    int i, j;
    size_t n, z;
    char p[4096], *s, *old = NULL, *tmp;
    struct stat st;
    Meta m, mt;
    if (count && sel < count) old = strdup(names[sel]);
    for (i = 0; i < count; i++) free(names[i]);
    free(names);
    free(meta);
    names = NULL;
    meta = NULL;
    count = 0;
    d = opendir(root);
    if (!d) {
        free(old);
        treebuild();
        return;
    }
    while ((e = readdir(d))) {
        n = strlen(e->d_name);
        if (n < 4 || strcmp(e->d_name + n - 3, ".md")) continue;
        path(p, e->d_name);
        if (lstat(p, &st) || !S_ISREG(st.st_mode)) continue;
        s = load(p, &z);
        if (!s) continue;
        m = parse(s, e->d_name);
        tally( &m, s);
        if (m.archived != archived || !tagmatch(m.tags, tag) || (*query && !((search_scope != 1 && search_contains(m.title, query)) || (search_scope != 2 && search_contains(s + m.body, query))))) {
            free(s);
            continue;
        }
        free(s);
        {
            char **v = realloc(names, (count + 1) * sizeof * names);
            Meta *mv;
            if (!v) break;
            names = v;
            mv = realloc(meta, (count + 1) * sizeof * meta);
            if (!mv) break;
            meta = mv;
            names[count] = strdup(e->d_name);
            if (!names[count]) break;
            meta[count++] = m;
        }
    }
    closedir(d);
    for (i = 1; i < count; i++) for (j = i; j > 0 && (meta[j].pinned > meta[j - 1].pinned || (meta[j].pinned == meta[j - 1].pinned && strcmp(meta[j].title, meta[j - 1].title) < 0)); j--) {
        mt = meta[j];
        meta[j] = meta[j - 1];
        meta[j - 1] = mt;
        tmp = names[j];
        names[j] = names[j - 1];
        names[j - 1] = tmp;
    }
    if (sel >= count) sel = count ? count - 1: 0;
    if (old) {
        for (i = 0; i < count; i++) if (!strcmp(old, names[i])) {
            sel = i;
            break;
        }
        free(old);
    }
    offset = cursor = 0;
    top = 0;
    treebuild();
}

static int checked(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    return ( *s == '-' || *s == '*' || *s == '+') && s[1] == ' ' && s[2] == '[' && (s[3] == 'x' || s[3] == 'X') && s[4] == ']';
}

static size_t visible(const char *s, size_t a) {
    while (hide_done && s[a] && checked(s + a)) {
        a = endline(s, a);
        if (s[a]) a++;
    }
    return a;
}

/* Write sanitized text in spans rather than through stdio once per byte.
 * Keep the fixed buffer bounded even on unusually wide terminals. */
static void text_span(const char *s, int w, int pad, int del) {
    char buf[512];
    int i, n;
    unsigned char c;
    while (w > 0) {
        n = w < (int)sizeof buf ? w : (int)sizeof buf;
        for (i = 0; i < n; i++) {
            if (!*s) {
                if (!pad) break;
                memset(buf + i, ' ', n - i);
                i = n;
                break;
            }
            c = (unsigned char)*s++;
            buf[i] = c < 32 || (del && c == 127) ? ' ' : c;
        }
        if (i) fwrite(buf, 1, i, stdout);
        if (i < n) break;
        w -= n;
    }
}

static void line(int y, int x, int w, int role, const char *s) {
    if (w < 1) return;
    printf("\033[%d;%dH%s", y, x, themes[theme].sgr[role]);
    text_span(s, w, 1, 1);
}

/* Reuse the scratch buffer instead of allocating for every border glyph. */
static Buf art_buffer;
static void art_role(int y, int x, char ch, int n, int role) {
    art_buffer.n = 0;
    if (art_buffer.s) art_buffer.s[0] = 0;
    appearance_art(&art_buffer, appearance_mode(borders, MB_CUR_MAX > 1), ch, n);
    printf("\033[%d;%dH%s%s", y, x, themes[theme].sgr[role],
           art_buffer.s ? art_buffer.s : "");
}

static void art(int y, int x, char ch, int n) {
    art_role(y, x, ch, n, C_DIALOG_BORDER);
}

/* Main screen rendering. The preview omits the metadata header. */
/* Virtual hanging indentation: never modify the Markdown source.
 * Match ordinary Markdown bullets and task markers, including nested lists. */
static int wrap_indent(const char *s, size_t a, int width) {
    size_t p = a, start;
    if (width > 4095) width = 4095;
    while (p && s[p - 1] != '\n') p--;
    if (p == a) return 0;
    start = p;
    while (s[p] == ' ' || s[p] == '\t') p++;
    if (!s[p] || !strchr("-*+", s[p]) ||
        (s[p + 1] != ' ' && s[p + 1] != '\t')) return 0;
    p += 2;
    while (s[p] == ' ' || s[p] == '\t') p++;
    if (s[p] == '[' && s[p + 1] && strchr(" xX", s[p + 1]) &&
        s[p + 2] == ']' && (s[p + 3] == ' ' || s[p + 3] == '\t')) {
        p += 4;
        while (s[p] == ' ' || s[p] == '\t') p++;
    }
    /* Leave space for text even at extreme nesting or narrow widths. */
    if (p > a || p - start >= (size_t)(width > 1 ? width - 1 : 0))
        return 0;
    return (int)(p - start);
}

/* Return the end of a visual segment, without consuming a physical newline. */
static size_t wrap_end(const char *s, size_t a, int width) {
    size_t b = a, space = a;
    if (width < 1) width = 1;
    if (width > 4095) width = 4095;
    width -= wrap_indent(s, a, width);
    while (s[b] && s[b] != '\n' && b - a < (size_t)width) {
        if (s[b] == ' ' || s[b] == '\t') space = b + 1;
        b++;
    }
    if (s[b] && s[b] != '\n' && space > a) return space;
    return b;
}

static size_t wrap_next(const char *s, size_t a, int width) {
    size_t b = wrap_end(s, a, width);
    return b + (s[b] == '\n');
}

/* Preview cursor and offset count visual rows, not Markdown lines. */
static size_t preview_next(const char *s, size_t a) {
    size_t b = wrap_end(s, a, cols - pane_width() - 1);
    return s[b] == '\n' ? visible(s, b + 1) : b;
}

static void draw(void) {
    struct winsize ws;
    int i, w, h, j, hanging;
    size_t n, a, b, z;
    char p[4096], buf[4096], *s;
    if (!ioctl(1, TIOCGWINSZ, &ws)) {
        if (ws.ws_row) rows = ws.ws_row;
        if (ws.ws_col) cols = ws.ws_col;
    }
    if (rows < 8 || cols < 37) {
        fputs("\033[2J\033[HTerminal too small", stdout);
        fflush(stdout);
        return;
    }
    w = pane_width();
    h = rows - 5;
    if (treepos < top) top = treepos;
    if (treepos >= top + h) top = treepos - h + 1;
    line(1, 1, cols, C_BAR, " Oddjob 1.0pl2");
    line(1, 2, 14, C_APP_NAME, "Oddjob 1.0pl2");
    line(2, 1, cols, C_MENU, " File   Edit   View   Options   Help");
    line(2, 2, 1, C_PULL_HOT, "F");
    line(2, 9, 1, C_PULL_HOT, "E");
    line(2, 16, 1, C_PULL_HOT, "V");
    line(2, 23, 1, C_PULL_HOT, "O");
    line(2, 33, 1, C_PULL_HOT, "H");
    snprintf(buf, sizeof buf, " %s (%d)%s%s", archived ? "Archived": "Notes", count, *query ? " / ": "", query);
    line(3, 1, w, C_ACCENT, buf);
    art_role(3, w + 1, 'x', 1, C_NORMAL);
    line(3, w + 2, cols - w - 1, C_ACCENT, note_selected() ? meta[sel].title: ntree ? tree[treepos].group: "No notes");
    for (i = 0; i < h; i++) {
        j = top + i;
        buf[0] = 0;
        if (j < ntree) {
            int note = tree[j].note;
            if (note < 0) {
                snprintf(buf, sizeof buf, "%c %s", collapsed(tree[j].group) ? '+': '-', tree[j].group);
                line(i + 4, 1, w, j == treepos ? C_SELECT: C_NORMAL, buf);
            } else {
                int c = 0, light = !strcmp(themes[theme].id, "light");
                const char *v = meta[note].colour;
                int last = j + 1 == ntree || tree[j + 1].note < 0;
                char suffix[40];
                suffix[0] = 0;
                if (progress && meta[note].total) snprintf(suffix, sizeof suffix, " (%d/%d)", meta[note].done, meta[note].total);
                snprintf(buf, sizeof buf, "    %s%s%s%s", meta[note].pinned ? "* ": "", meta[note].calendar_event ? "C " : "", meta[note].title, suffix);
                line(i + 4, 1, w, j == treepos ? C_SELECT: C_NORMAL, buf);
                if (!strcmp(v, "red")) c = 31;
                else if (!strcmp(v, "green")) c = 32;
                else if (!strcmp(v, "yellow")) c = 33;
                else if (!strcmp(v, "blue")) c = 34;
                else if (!strcmp(v, "magenta")) c = 35;
                else if (!strcmp(v, "cyan")) c = 36;
                if (c == 34 && !light) c = 36;
                if (c && j != treepos) {
                    printf("\033[%d;5H%s\033[%d%s", i + 4, themes[theme].sgr[C_NORMAL], c, light ? "m": ";1m");
                    text_span(buf + 4, w - 4, 0, 0);
                }
                if (meta[note].calendar_event && wcwidth((wchar_t)0x25a6) == 1 &&
                    w >= (meta[note].pinned ? 7 : 5)) {
                    printf("\033[%d;%dH%s%s", i + 4, meta[note].pinned ? 7 : 5,
                           themes[theme].sgr[j == treepos ? C_SELECT : C_NORMAL], "▦");
                }
                art_role(i + 4, 2, last ? 'm': 't', 1, j == treepos ? C_SELECT: C_NORMAL);
                art_role(i + 4, 3, 'q', 1, j == treepos ? C_SELECT: C_NORMAL);
            }
        } else line(i + 4, 1, w, C_NORMAL, "");
        art_role(i + 4, w + 1, 'x', 1, C_NORMAL);
        line(i + 4, w + 2, cols - w - 1, C_NORMAL, "");
    }
    if (note_selected()) {
        path(p, names[sel]);
        s = load(p, &n);
        if (s) {
            a = visible(s, parse(s, names[sel]).body);
            for (i = 0; i < offset && a < n; i++) {
                a = preview_next(s, a);
            }
            for (i = 0; i < h && a < n; i++) {
                b = wrap_end(s, a, cols - w - 1);
                hanging = wrap_indent(s, a, cols - w - 1);
                if (hanging >= (int)sizeof buf) hanging = 0;
                z = b - a;
                if (z >= sizeof buf - hanging) z = sizeof buf - hanging - 1;
                memset(buf, ' ', hanging);
                memcpy(buf + hanging, s + a, z);
                buf[hanging + z] = 0;
                line(i + 4, w + 2, cols - w - 1, focus && offset + i == cursor ? C_SELECT: C_NORMAL, buf);
                a = preview_next(s, a);
            }
            free(s);
        }
    }
    line(rows - 1, 1, cols, C_BAR, cols >= 95 || cols < 74 || !note_selected() ? " Ctrl-N New  Enter Edit  Tab Pane  Space Check  Ctrl-F Search  Alt-Q Quit" : " ^N New  Enter Edit  Tab Pane  Y Calendar  Alt-Q Quit");
    if (note_selected() && cols >= 74)
        line(rows - 1, cols - 21, 22, C_BUTTON, "[ Copy to Calendar ]");
    snprintf(buf, sizeof buf, " M Properties/Rename P Pin A Archive V View G Tag H Hide:%s | %s", hide_done ? "on": "off", tag);
    line(rows, 1, cols, *suite_status_text(&status, NULL) ? C_BAR : C_NORMAL,
         *suite_status_text(&status, NULL) ? suite_status_text(&status, NULL) : buf);
    fflush(stdout);
}

/* Terminal input and escape sequence decoding. */
static int more(void) {
    fd_set f;
    struct timeval t;
    FD_ZERO( &f);
    FD_SET(0, &f);
    t.tv_sec = 0;
    t.tv_usec = 100000;
    return select(1, &f, NULL, NULL, &t) > 0;
}

static int key(void) {
    unsigned char c, a, b;
    if (read(0, &c, 1) != 1) return K_EOF;
    if (c != 27) return c;
    if (!more() || read(0, &a, 1) != 1) return K_ESC;
    if (a == 'O' && more() && read(0, &b, 1) == 1) {
        if (b >= 'P' && b <= 'S') return K_F1 + b - 'P';
        return 0;
    }
    if (a != '[') return ALT(tolower(a));
    if (!more() || read(0, &b, 1) != 1) return K_ESC;
    if (b == '<') {
        char m[64];
        int i = 0;
        while (i < 63 && read(0, &a, 1) == 1 && a != 'M' && a != 'm') m[i++] = a;
        m[i] = 0;
        if ((a == 'M' || a == 'm') && sscanf(m, "%d;%d;%d", &mb, &mx, &my) == 3) {
            if (a == 'm') {
                if (!drag) return 0;
                mb |= 128;
            }
            if ((mb & 32) && !drag) return 0;
            return K_MOUSE;
        }
        return 0;
    }
    switch (b) {
        case 'A': return K_UP;
        case 'B': return K_DOWN;
        case 'C': return K_RIGHT;
        case 'D': return K_LEFT;
        case 'H': return K_HOME;
        case 'F': return K_END;
    }
    if (b >= '1' && b <= '9') {
        int n = b - '0';
        while (more() && read(0, &a, 1) == 1) {
            if (a == '~') {
                switch (n) {
                    case 1: case 7: return K_HOME;
                    case 3: return K_DEL;
                    case 4: case 8: return K_END;
                    case 5: return K_PGUP;
                    case 6: return K_PGDN;
                    case 11: return K_F1;
                    case 12: return K_F2;
                    case 13: return K_F3;
                    case 14: return K_F4;
                    case 15: return K_F5;
                    case 17: return K_F6;
                    case 18: return K_F7;
                    case 19: return K_F8;
                    case 20: return K_F9;
                    case 21: return K_F10;
                    case 23: return K_F11;
                    case 24: return K_F12;
                }
                break;
            }
            if (a == ';' && n == 1) {
                unsigned char modifier, final;
                if (more() && read(0, &modifier, 1) == 1 &&
                    more() && read(0, &final, 1) == 1 && modifier == '2') {
                    switch (final) {
                    case 'A': return K_SU;
                    case 'B': return K_SD;
                    case 'C': return K_SR;
                    case 'D': return K_SL;
                    case 'H': return ALT('[');
                    case 'F': return ALT(']');
                    }
                }
                break;
            }
            if (a < '0' || a > '9' || n > 99) break;
            n = n * 10 + a - '0';
        }
    }
    if (b == 'Z') return K_BTAB;
    return 0;
}

static char *load(const char *p, size_t * n) {
    FILE *f;
    char *s;
    long z;
    * n = 0;
    f = fopen(p, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) || (z = ftell(f)) < 0 || z > 4194304 || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        return NULL;
    }
    s = malloc((size_t) z + 1);
    if (!s) {
        fclose(f);
        return NULL;
    }
    if (fread(s, 1, z, f) != (size_t) z || memchr(s, 0, z)) {
        free(s);
        fclose(f);
        return NULL;
    }
    fclose(f);
    s[z] = 0;
    * n = z;
    return s;
}

static int savefile(const char *p, const char *s, size_t n) {
    char tmp[4200];
    int fd, ok;
    FILE *f;
    struct stat st;
    sprintf(tmp, "%s.tmp.XXXXXX", p);
    fd = mkstemp(tmp);
    if (fd < 0) return 0;
    if (!stat(p, &st)) fchmod(fd, st.st_mode & 0777);
    f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(tmp);
        return 0;
    }
    ok = fwrite(s, 1, n, f) == n;
    if (fflush(f)) ok = 0;
    if (fsync(fd)) ok = 0;
    if (fclose(f)) ok = 0;
    if (ok && rename(tmp, p) == 0) return 1;
    unlink(tmp);
    return 0;
}

static void msg(const char *s) {
    suite_status_set(&status, s);
    line(rows, 1, cols, C_BAR, suite_status_text(&status, NULL));
    fflush(stdout);
}

static size_t startline(const char *s, size_t pos) {
    while (pos && s[pos - 1] != '\n') pos--;
    return pos;
}

static size_t endline(const char *s, size_t pos) {
    while (s[pos] && s[pos] != '\n') pos++;
    return pos;
}

static int confirm(const char *message);
/* Built-in byte-oriented Markdown editor. */
static void builtin(const char *name) {
    char p[4096], *s, *v, b[4096];
    size_t n, pos = 0, first = 0, i, j, a, z, col;
    size_t anchor = (size_t)-1, lo, hi, from, to;
    int k, y, hanging, dirty = 0, selecting = 0, marked;
    path(p, name);
    s = load(p, &n);
    if (!s) {
        msg("Cannot read note (binary or over 4 MB).");
        return;
    }
    while (!stop) {
        struct winsize ws;
        size_t visual, prev, next, physical;
        int height;
        if (!ioctl(1, TIOCGWINSZ, &ws)) {
            if (ws.ws_row) rows = ws.ws_row;
            if (ws.ws_col) cols = ws.ws_col;
        }
        if (cols < 2 || rows < 5) break;
        height = rows - 3;
        a = startline(s, pos);
        physical = a;
        visual = a;
        prev = a;
        while (visual < pos) {
            next = wrap_next(s, visual, cols - 1);
            if (next <= visual || next > pos || (next == n && s[n-1] != '\n')) break;
            prev = visual;
            visual = next;
        }
        col = pos - visual + wrap_indent(s, visual, cols - 1);
        if (visual == physical && physical) {
            prev = startline(s, physical - 1);
            while ((next = wrap_next(s, prev, cols - 1)) < physical && next > prev) prev = next;
        }
        /* Re-anchor after edits or terminal resizing. */
        first = startline(s, first > n ? n : first);
        if (first > visual) first = physical;
        for (i = first, y = 0; i < visual; y++) {
            next = wrap_next(s, i, cols - 1);
            if (next <= i || next > visual) { first = visual; y = 0; break; }
            i = next;
        }
        while (y >= height) { first = wrap_next(s, first, cols - 1); y--; }
        marked = anchor != (size_t)-1 && anchor != pos;
        lo = marked && anchor < pos ? anchor : pos;
        hi = marked && anchor > pos ? anchor : pos;
        line(1, 1, cols, C_BAR, name);
        i = first;
        for (y = 2; y < rows - 1; y++) {
            z = wrap_end(s, i, cols - 1);
            hanging = wrap_indent(s, i, cols - 1);
            if (hanging >= (int)sizeof b) hanging = 0;
            j = z - i;
            if (j >= sizeof b - hanging) j = sizeof b - hanging - 1;
            memset(b, ' ', hanging);
            memcpy(b + hanging, s + i, j); b[hanging + j] = 0;
            line(y, 1, cols, C_NORMAL, b);
            if (marked && hi > i && lo < i + j + (s[z] == '\n')) {
                size_t left = lo > i ? lo - i : 0;
                size_t right = hi - i < j ? hi - i : j;
                /* Include the newline as a single highlighted blank. */
                if (hi > z && s[z] == '\n' && j + hanging < sizeof b - 1) {
                    b[hanging + j] = ' ';
                    b[hanging + j + 1] = 0;
                    right = j + 1;
                }
                if (right > left && hanging + left < (size_t)cols) {
                    if (right + hanging > (size_t)cols) right = cols - hanging;
                    if (right > left)
                        line(y, 1 + hanging + (int)left, (int)(right-left),
                             C_SELECT, b + hanging + left);
                }
            }
            if (i == n) {
                for (y++; y < rows - 1; y++) line(y, 1, cols, C_NORMAL, "");
                break;
            }
            i = wrap_next(s, i, cols - 1);
        }
        line(rows - 1, 1, cols, C_BAR, " Ctrl-S Save  Esc Cancel  Shift+Arrow Select  Ctrl-X/C/V  F8 Mark");
        snprintf(b, sizeof b, " Byte %lu/%lu | Column %lu%s", (unsigned long)pos, (unsigned long)n, (unsigned long)(pos-a+1), dirty ? " | Modified" : "");
        if (marked) {
            size_t used = strlen(b);
            snprintf(b + used, sizeof b - used, " | %lu selected", (unsigned long)(hi-lo));
        } else if (selecting) strncat(b, " | Mark", sizeof b - strlen(b) - 1);
        line(rows, 1, cols, *suite_status_text(&status, NULL) ? C_BAR : C_NORMAL,
            *suite_status_text(&status, NULL) ? suite_status_text(&status, NULL) : b);
        for (i = first, y = 2; i < visual; y++) i = wrap_next(s, i, cols - 1);
        printf("\033[%d;%luH\033[?25h", y, (unsigned long)(col + 1));
        fflush(stdout);
        k = key();
        fputs("\033[?25l", stdout);
        if (k == K_EOF) break;
        if (k == K_ESC) {
            if (!dirty) break;
            if (confirm("Discard changes?")) break;
            continue;
        }
        if (k == 19) {
            if (savefile(p, s, n)) { msg("Note saved."); break; }
            msg("Save failed.");
            continue;
        }
        if (k == 1) { anchor = 0; pos = n; selecting = 0; continue; }
        if (k == K_F8) {
            if (selecting || marked) { anchor = (size_t)-1; selecting = 0; }
            else { anchor = pos; selecting = 1; }
            continue;
        }
        if (k == 3 || k == 24) {
            Buf text = {0}, rich = {0};
            char id[64];
            from = marked ? lo : a; to = marked ? hi : endline(s, pos);
            add(&text, s+from, to-from);
            if (officeclip_put(OFFCLIP_TEXT, &text, &rich, id)) {
                msg(k == 24 ? "Text cut." : "Text copied.");
                if (k == 24 && to > from) {
                    memmove(s+from, s+to, n-to+1);
                    n -= to-from; pos = from; dirty = 1;
                    anchor = (size_t)-1; selecting = 0;
                }
            } else msg(error_msg);
            free(text.s);
            continue;
        }
        if (k == 22) {
            OfficeClip c;
            if (officeclip_get(&c)) {
                size_t l = c.text.n;
                from = marked ? lo : pos; to = marked ? hi : pos;
                if (n-(to-from)+l <= 4194304 && (v = realloc(s, n-(to-from)+l+1))) {
                    s = v;
                    memmove(s+from+l, s+to, n-to+1);
                    for (i = 0; i < l; i++) {
                        unsigned char ch = c.text.s[i];
                        s[from+i] = (ch < 32 && ch != '\n' && ch != '\t' && ch != '\r') || ch == 127 ? ' ' : ch;
                    }
                    n = n-(to-from)+l; pos = from+l; dirty = 1; msg("Text pasted.");
                    anchor = (size_t)-1; selecting = 0;
                } else msg("Clipboard text does not fit.");
                officeclip_free(&c);
            } else msg(error_msg);
            continue;
        }
        if (k == K_SL || k == K_SR || k == K_SU || k == K_SD ||
            k == ALT('[') || k == ALT(']')) {
            if (anchor == (size_t)-1) anchor = pos;
            k = k == K_SL ? K_LEFT : k == K_SR ? K_RIGHT :
                k == K_SU ? K_UP : k == K_SD ? K_DOWN :
                k == ALT('[') ? K_HOME : K_END;
        } else if (k == K_LEFT || k == K_RIGHT || k == K_UP ||
                   k == K_DOWN || k == K_HOME || k == K_END) {
            if (!selecting) {
                anchor = (size_t)-1;
                if (marked && (k == K_LEFT || k == K_RIGHT)) {
                    pos = k == K_LEFT ? lo : hi;
                    continue;
                }
            }
        } else if (marked && (k == K_DEL || k == 127 || k == 8 ||
                   k == 10 || k == 13 || k == 9 || (k >= 32 && k <= 255))) {
            memmove(s + lo, s + hi, n - hi + 1);
            n -= hi - lo; pos = lo; dirty = 1;
            anchor = (size_t)-1; selecting = 0;
            if (k == K_DEL || k == 127 || k == 8) continue;
            a = startline(s, pos);
        } else {
            anchor = (size_t)-1; selecting = 0;
        }
        if (k == K_LEFT && pos) pos--;
        else if (k == K_RIGHT && pos < n) pos++;
        else if (k == K_HOME) pos = a;
        else if (k == K_END) pos = endline(s, pos);
        else if (k == K_UP && visual) {
            z = wrap_end(s, prev, cols - 1);
            hanging = wrap_indent(s, prev, cols - 1);
            j = col > (size_t)hanging ? col - hanging : 0;
            pos = prev + (z - prev < j ? z - prev : j);
            if (pos == z && s[z] && s[z] != '\n' && pos > prev) pos--;
        } else if (k == K_DOWN) {
            i = wrap_next(s, visual, cols - 1);
            if (i < n || (i == n && n && s[n-1] == '\n' && i > visual)) {
                z = wrap_end(s, i, cols - 1);
                hanging = wrap_indent(s, i, cols - 1);
                j = col > (size_t)hanging ? col - hanging : 0;
                pos = i + (z - i < j ? z - i : j);
                if (pos == z && s[z] && s[z] != '\n' && pos > i) pos--;
            }
        } else if ((k == 127 || k == 8) && pos) {
            memmove(s + pos - 1, s + pos, n - pos + 1);
            pos--;
            n--;
            dirty = 1;
        } else if (k == K_DEL && pos < n) {
            memmove(s + pos, s + pos + 1, n - pos);
            n--;
            dirty = 1;
        } else if (k == 10 || k == 13 || k == 9 || (k >= 32 && k <= 255 && k != 127)) {
            if (n >= 4194304) continue;
            v = realloc(s, n + 2);
            if (!v) continue;
            s = v;
            memmove(s + pos + 1, s + pos, n - pos + 1);
            s[pos++] = (k == 13 ? 10: k);
            n++;
            dirty = 1;
            if ((k == 10 || k == 13) && a < pos - 1 && (s[pos] == 0 || s[pos] == '\n')) {
                size_t t = a, plen;
                while (s[t] == ' ' || s[t] == '\t') t++;
                if (t + 6 <= pos - 1 && (s[t] == '-' || s[t] == '*' || s[t] == '+') && !memcmp(s + t + 1, " [", 2) && s[t + 4] == ']' && s[t + 5] == ' ') {
                    plen = t - a + 6;
                    if (n + plen <= 4194304) {
                        v = realloc(s, n + plen + 1);
                        if (v) {
                            s = v;
                            memmove(s + pos + plen, s + pos, n - pos + 1);
                            memcpy(s + pos, s + a, plen);
                            s[pos + t - a + 3] = ' ';
                            pos += plen;
                            n += plen;
                        }
                    }
                }
            }
        }
    }
    free(s);
}

static int lines(void) {
    char p[4096], *s;
    size_t n, a;
    int c = 0;
    if (!note_selected()) return 1;
    path(p, names[sel]);
    s = load(p, &n);
    if (!s) return 1;
    a = visible(s, parse(s, names[sel]).body);
    while (a < n) {
        c++;
        a = preview_next(s, a);
    }
    free(s);
    return c ? c: 1;
}

static size_t nextline(const char *s, size_t a) {
    a = endline(s, a);
    return a + (s[a] != 0);
}

static int indent(const char *s, size_t a) {
    int i = 0;
    while (s[a] == ' ' || s[a] == '\t') {
        i += s[a] == '\t' ? 4: 1;
        a++;
    }
    return i;
}

static int item(const char *s, size_t a) {
    while (s[a] == ' ' || s[a] == '\t') a++;
    return s[a] && strchr("-*+", s[a]) && !strncmp(s + a + 1, " [", 2) && s[a + 3] && strchr(" xX", s[a + 3]) && s[a + 4] == ']';
}

static size_t subtree(const char *s, size_t a) {
    int level = indent(s, a);
    size_t b = nextline(s, a);
    while (s[b] && s[b] != '\n' && indent(s, b) > level) b = nextline(s, b);
    return b;
}

static int linecount(const char *s, size_t a, size_t b) {
    int n = 0;
    while (a < b) {
        n++;
        a = nextline(s, a);
    }
    return n;
}

/* Checklist editing operates on complete sibling subtrees. */
static void change(int k) {
    char p[4096], *s, *v;
    size_t n, a, b, c, d, i, t, body, prev;
    int j, level, delta = 0;
    Buf out;
    path(p, names[sel]);
    s = load(p, &n);
    if (!s) return;
    body = parse(s, names[sel]).body;
    a = visible(s, body);
    for (j = 0; j < cursor && a < n; j++) a = preview_next(s, a);
    if (a < n) a = startline(s, a);
    j = linecount(s, body, a);
    if (a >= n && k != 'z') {
        free(s);
        return;
    }
    b = subtree(s, a);
    memset(&out, 0, sizeof out);
    if (k == 'z') {
        for (i = body; i < n; i = nextline(s, i)) if (checked(s + i)) {
            t = i;
            while (s[t] == ' ' || s[t] == '\t') t++;
            s[t + 3] = ' ';
        }
    } else if (k == ' ') {
        if (!item(s, a)) goto done;
        i = a;
        while (s[i] == ' ' || s[i] == '\t') i++;
        s[i + 3] = s[i + 3] == ' ' ? 'x': ' ';
    } else {
        if (hide_done) {
            msg("Show completed items first.");
            goto done;
        }
        if (!item(s, a)) goto done;
        level = indent(s, a);
        prev = a;
        for (i = body; i < a; i = nextline(s, i)) {
            if (indent(s, i) < level || s[i] == '\n') prev = a;
            else if (indent(s, i) == level) prev = item(s, i) ? i: a;
        }
        if (k == '>' || k == '<') {
            if (k == '>' && prev == a) goto done;
            if (k == '<' && (level < 2 || s[a] != ' ' || s[a + 1] != ' ')) goto done;
            add(&out, s, a);
            for (i = a; i < b; i = nextline(s, i)) {
                t = nextline(s, i);
                if (k == '>') {
                    add(&out, "  ", 2);
                    add(&out, s + i, t - i);
                } else {
                    if (s[i] != ' ' || s[i + 1] != ' ') goto done;
                    add(&out, s + i + 2, t - i - 2);
                }
            }
            add(&out, s + b, n - b);
        } else {
            if (k == 'k') {
                if (prev == a || subtree(s, prev) != a) goto done;
                c = prev;
                d = b;
                delta = - linecount(s, c, a);
            } else {
                if (b >= n || !item(s, b) || indent(s, b) != level) goto done;
                c = a;
                d = subtree(s, b);
                a = b;
                delta = linecount(s, a, d);
            }
            v = malloc(d - c + 1);
            if (!v) goto done;
            if (s[d - 1] == '\n') {
                memcpy(v, s + a, d - a);
                memcpy(v + d - a, s + c, a - c);
            } else {
                memcpy(v, s + a, d - a);
                v[d - a] = '\n';
                memcpy(v + d - a + 1, s + c, a - c - 1);
            }
            memcpy(s + c, v, d - c);
            free(v);
        }
    }
    if (!savefile(p, out.s ? out.s: s, out.s ? out.n: n)) msg("Save failed.");
    else {
        if (k != 'z') {
            const char *updated = out.s ? out.s : s;
            size_t at = body;
            int logical = j + delta;
            while (logical-- > 0 && updated[at]) at = nextline(updated, at);
            cursor = 0;
            for (i = visible(updated, body); i < at && updated[i]; i = preview_next(updated, i)) cursor++;
        }
        tally( &meta[sel], out.s ? out.s: s);
    }
    done: free(out.s);
    free(s);
}

static void box(int y, int x, int w, int h, const char *title) {
    int i;
    char b[256];
    if (w > 250) w = 250;
    memset(b, '-', w);
    b[w] = 0;
    line(y, x, w, C_DIALOG_BORDER, b);
    for (i = 1; i < h - 1; i++) {
        line(y + i, x, w, C_DIALOG, " ");
        line(y + i, x, 1, C_DIALOG_BORDER, "|");
        line(y + i, x + w - 1, 1, C_DIALOG_BORDER, "|");
    }
    line(y + h - 1, x, w, C_DIALOG_BORDER, b);
    art(y, x, 'l', 1);
    art(y, x + 1, 'q', w - 2);
    art(y, x + w - 1, 'k', 1);
    art(y + h - 1, x, 'm', 1);
    art(y + h - 1, x + 1, 'q', w - 2);
    art(y + h - 1, x + w - 1, 'j', 1);
    for (i = 1; i < h - 1; i++) {
        art(y + i, x, 'x', 1);
        art(y + i, x + w - 1, 'x', 1);
    }
    if (*title) line(y, x + 2, w - 4, C_DIALOG_HEAD, title);
}

/* Modal confirmation and input dialogs. */
static int confirm_detail(const char *message, const char *source, const char *destination) {
    ConfirmButtons buttons;
    int w, x, y, h, k, at = 0, i, hit;
    for (; ; ) {
        w = cols > 62 ? 60: cols - 2;
        h = rows < 11 ? rows - 2: 9;
        x = (cols - w) / 2 + 1;
        y = (rows - h) / 2 + 1;
        if (h < (destination ? 7: source ? 6: 5) || !appearance_confirm_buttons( &buttons, x, w, 0)) return 0;
        box(y, x, w, h, "");
        line(y + 1, x + 2, w - 4, C_DIALOG_HEAD, "Confirm");
        line(y + 2, x + 2, w - 4, C_DIALOG, message);
        if (source) line(y + 3, x + 2, w - 4, C_DIALOG, source);
        if (destination) line(y + 4, x + 2, w - 4, C_DIALOG, destination);
        for (i = 0; i < buttons.count; i++) {
            line(y + h - 2, buttons.x[i] - 1, 1, C_DIALOG_ACCENT, i == at ? ">": " ");
            line(y + h - 2, buttons.x[i], buttons.width[i], i == at ? C_BUTTON_SEL: C_BUTTON, buttons.label[i]);
        }
        fflush(stdout);
        k = key();
        if (k == K_ESC || k == K_EOF || k == 'c' || k == 'C' || k == 'n' || k == 'N') return 0;
        if (k == 'o' || k == 'O' || k == 'y' || k == 'Y') return 1;
        if (k == 9 || k == K_BTAB || k == K_LEFT || k == K_RIGHT || k == K_UP || k == K_DOWN) at = !at;
        if (k == 13 || k == 10 || k == ' ') return at;
        if (k == K_MOUSE && my == y + h - 2 && !(mb & 96)) {
            hit = appearance_confirm_hit( &buttons, mx);
            if (hit >= 0) return hit;
        }
    }
}

static int confirm(const char *message) {
    return confirm_detail(message, NULL, NULL);
}

static int fieldclip(char *out, size_t cap, int k)
{
    Buf text = {0}, rich = {0};
    OfficeClip c;
    char id[64];
    size_t i;
    if (k == 3 || k == 24) {
        str(&text, out);
        if (officeclip_put(OFFCLIP_TEXT, &text, &rich, id)) {
            if (k == 24) *out = 0;
        } else msg(error_msg);
        free(text.s);
        return 1;
    }
    if (k != 22) return 0;
    if (!officeclip_get(&c)) { msg(error_msg); return 1; }
    if (strlen(out) + c.text.n < cap) {
        size_t n = strlen(out);
        for (i = 0; i < c.text.n; i++) {
            unsigned char ch = c.text.s[i];
            out[n+i] = ch < 32 || ch == 127 ? ' ' : ch;
        }
        out[n+c.text.n] = 0;
    } else msg("Clipboard text does not fit.");
    officeclip_free(&c);
    return 1;
}

static int prompt(const char *label, char *out, size_t cap) {
    size_t n;
    int k, w = cols > 64 ? 64: cols - 2, x = (cols - w) / 2 + 1, y = rows / 2 - 3;
    for (; ; ) {
        box(y, x, w, 6, label);
        n = strlen(out);
        line(y + 2, x + 2, w - 4, C_DIALOG_SEL, out + (n > (size_t)(w - 5) ? n - w + 5: 0));
        line(y + 4, x + 2, w - 4, C_DIALOG, "Enter OK     Esc Cancel");
        fflush(stdout);
        k = key();
        if (k == K_ESC || k == K_EOF) return 0;
        if (k == 13 || k == 10) return 1;
        if (fieldclip(out, cap, k)) continue;
        if ((k == 127 || k == 8) && n) out[n - 1] = 0;
        else if (k >= 32 && k < 256 && n + 1 < cap) {
            out[n] = k;
            out[n + 1] = 0;
        }
    }
}

/* Search settings are session-local and staged until Apply. */
static int search_dialog(void) {
    char text[256], label[300];
    int scope = search_scope, sensitive = search_case, at = 0, k, i;
    const char *scopes[] = {"Title and content", "Content only", "Title only"};
    strcpy(text, query);
    for (;;) {
        int w = cols > 64 ? 64 : cols - 2, x = (cols-w)/2+1, y = (rows-10)/2+1;
        if (w < 30 || rows < 12) return 0;
        box(y,x,w,10," Search notes ");
        for (i=0;i<5;i++) {
            if (i==0) snprintf(label,sizeof label,"Text: %s",text);
            else if(i==1) snprintf(label,sizeof label,"Scope: %s",scopes[scope]);
            else if(i==2) snprintf(label,sizeof label,"[%c] Case sensitive",sensitive?'x':' ');
            else strcpy(label,i==3?"Apply search":"Clear search");
            line(y+2+i,x+2,w-4,i==at?C_DIALOG_SEL:C_DIALOG,label);
        }
        line(y+8,x+2,w-4,C_DIALOG,"Enter Select   Esc Cancel");
        fflush(stdout); k=key();
        if(k==K_ESC || k==K_EOF) return 0;
        if(k==K_UP || k==K_BTAB) at=(at+4)%5;
        if(k==K_DOWN || k==9) at=(at+1)%5;
        if(k==K_MOUSE && !(mb&96) && mx>=x+2 && mx<x+w-2 && my>=y+2 && my<y+7) { at=my-y-2; k=13; }
        if(k==13 || k==10 || k==' ') {
            if(at==0) { char temp[256]; strcpy(temp,text); if(prompt("Search text",temp,sizeof temp)) strcpy(text,temp); }
            else if(at==1) scope=(scope+1)%3;
            else if(at==2) sensitive=!sensitive;
            else { strcpy(query,at==4?"":text); search_scope=at==4?0:scope; search_case=at==4?0:sensitive; return 1; }
        }
    }
}

/* Read shared then application preferences; append changed settings to the local RC. */
static void prefs(int writing) {
    char p[4096], local[4096], b[4096], *v, *s, *end, *old;
    const char *h = getenv("HOME"), *override = getenv("ODDJOB_CONFIG");
    FILE *f;
    int i, pass;
    size_t n;
    Buf out;
    if (!h) h = ".";
    if (override && *override) snprintf(local, sizeof local, "%s", override);
    else snprintf(local, sizeof local, "%s/.oddjobrc", h);
    if (writing) {
        memset(&out, 0, sizeof out);
        old = load(local, &n);
        if (old) {
            add(&out, old, n);
            free(old);
        }
        if (writing == 1) snprintf(b, sizeof b, "\ntheme = %s\n", themes[theme].id);
        else if (writing == 2) snprintf(b, sizeof b, "\nborders = %s\n", border_names[borders]);
        else if (writing == 3) snprintf(b, sizeof b, "\nmouse = %s\n", mouse_pref == 1 ? "on": mouse_pref == 2 ? "off": "auto");
        else if (writing == 4) snprintf(b, sizeof b, "\npane-width = %d\n", pane_percent);
        else if (writing == 5) snprintf(b, sizeof b, "\nprogress = %d\n", progress);
        else snprintf(b, sizeof b, "\n%s = %s\n", collapsed(group_setting) ? "collapse": "expand", group_setting);
        str(&out, b);
        savefile(local, out.s, out.n);
        free(out.s);
        return;
    }
    suite_defaults(bindings, NB);
    for (pass = 0; pass < 2; pass++) {
        if (!pass) suite_config_path(p, sizeof p);
        else strcpy(p, local);
        f = fopen(p, "r");
        if (!f) continue;
        while (fgets(b, sizeof b, f)) {
            s = b;
            while (isspace((unsigned char) * s)) s++;
            if (*s == '#' || !(v = strchr(s, '='))) continue;
            * v++ = 0;
            end = s + strlen(s);
            while (end > s && isspace((unsigned char) end[ - 1])) * --end = 0;
            while (isspace((unsigned char) * v)) v++;
            end = v + strlen(v);
            while (end > v && isspace((unsigned char) end[ - 1])) * --end = 0;
            if (!strncmp(s, "bind.", 5)) suite_bind(bindings, NB, s + 5, v);
            else if (!strncmp(s, "palette.", 8)) appearance_palette_config(s, v);
            else if (!strcmp(s, "clipboard")) officeclip_config(v);
            else if (!strcmp(s, "calendar-command")) snprintf(calendar_command, sizeof calendar_command, "%s", v);
            else if (!strcmp(s, "theme")) {
                i = appearance_theme(v);
                if (i >= 0) theme = i;
            } else if (!strcmp(s, "borders")) {
                for (i = 0; i < BORDER_COUNT; i++) if (!strcmp(v, border_names[i])) borders = i;
            } else if (!strcmp(s, "pane-width")) {
                i = atoi(v);
                if (i >= 15 && i <= 75) pane_percent = i;
            } else if (!strcmp(s, "progress")) progress = atoi(v) != 0;
            else if (!strcmp(s, "collapse")) setcollapsed(v, 1);
            else if (!strcmp(s, "expand")) setcollapsed(v, 0);
            else if (!strcmp(s, "mouse")) mouse_pref = !strcmp(v, "on") ? 1: !strcmp(v, "off") ? 2: 0;
        }
        fclose(f);
    }
}

static void picker(int border) {
    Appearance a;
    Buf b;
    int r, k;
    appearance_start( &a, border, border ? borders: theme);
    for (; ; ) {
        memset(&b, 0, sizeof b);
        appearance_draw( &a, &b, rows, cols, theme, borders, MB_CUR_MAX > 1);
        if (b.s) {
            fputs(b.s, stdout);
            free(b.s);
        }
        fflush(stdout);
        k = key();
        if (k == K_EOF) return;
        r = appearance_key( &a, k, k == K_MOUSE ? my: 0);
        if (r < 0) return;
        if (r > 0) {
            if (border) borders = a.selected;
            else theme = a.selected;
            prefs(border ? 2: 1);
            return;
        }
    }
}

/* Read-only help viewer, shared by the three Help commands. */
static void text_view(const char *title, const char *const * lines, int count) {
    int top = 0, height, width, k, i, y, n, total, section;
    const char *p;
    char part[512];
    while (!stop) {
        struct winsize ws;
        if (!ioctl(1, TIOCGWINSZ, &ws)) {
            if (ws.ws_row) rows = ws.ws_row;
            if (ws.ws_col) cols = ws.ws_col;
        }
        if (rows < 5 || cols < 12) return;
        height = rows - 3;
        width = cols - 4;
        if (width > (int) sizeof part - 1) width = sizeof part - 1;
        /* Count wrapped rows first, then paint only the visible slice. */
        total = 0;
        for (i = 0; i < count; i++) {
            p = lines[i];
            if (p[0] == '#' && p[1] == ' ') p += 2;
            do {
                n = (int) strlen(p);
                if (n > width) {
                    n = width;
                    while (n && p[n] != ' ') n--;
                    if (!n) n = width;
                }
                total++;
                p += n;
                while (*p == ' ') p++;
            } while (*p);
        }
        if (top > total - height) top = total > height ? total - height: 0;
        for (y = 1; y <= rows; y++) line(y, 1, cols, y == 1 || y == rows ? C_BAR: C_NORMAL, "");
        line(1, 2, cols - 2, C_BAR, title);
        total = 0;
        for (i = 0; i < count; i++) {
            p = lines[i];
            section = p[0] == '#' && p[1] == ' ';
            if (section) p += 2;
            do {
                n = (int) strlen(p);
                if (n > width) {
                    n = width;
                    while (n && p[n] != ' ') n--;
                    if (!n) n = width;
                }
                if (total >= top && total < top + height) {
                    memcpy(part, p, (size_t) n);
                    part[n] = 0;
                    line(total - top + 2, 2, cols - 2, section ? C_ACCENT: C_NORMAL, part);
                }
                total++;
                p += n;
                while (*p == ' ') p++;
            } while (*p);
        }
        line(rows, 2, cols - 2, C_BAR, cols < 56 ? "Arrows/PgUp/PgDn  Esc/Enter return": "Arrows / PgUp / PgDn / wheel   Esc or Enter return");
        fflush(stdout);
        k = key();
        if (k == K_ESC || k == K_EOF || k == 13 || k == 10 || k == 3) return;
        if (k == K_UP && top) top--;
        else if (k == K_DOWN) top++;
        else if (k == K_PGUP) top = top > height ? top - height: 0;
        else if (k == K_PGDN) top += height;
        else if (k == K_HOME) top = 0;
        else if (k == K_END) top = total;
        else if (k == K_MOUSE && (mb & 64)) top += (mb & 1) ? 3: - 3;
        if (top < 0) top = 0;
    }
}

static void help_page(void)
{
    const char *lines[] = {
        "Oddjob is the local Markdown notebook in Oddoffice.", "",
        "# Getting around",
        "Alt and the underlined menu letter opens a menu. Arrows and Enter select; Esc closes it. Help > Key bindings lists the effective shortcuts.",
        "Tab switches panes. Up/Down selects notes, categories or checklist lines. Home/End and Page Up/Down navigate the tree. Enter or Space on a category expands or collapses it. Click the category marker to toggle it.",
        "M or F2 on a category opens Rename/Merge. Right-click a category for the same action. Drag the divider or use [ and ] to resize the panes.", "",
        "# Notes and checklists",
        "New opens a title dialog. Enter on a note opens the built-in Markdown editor. Ctrl-S saves and closes; Esc cancels. Long lines soft-wrap in the editor and preview. E opens the external editor.",
        "Ctrl-X/C/V cut, copy and paste notes. In the editor Ctrl-A selects all; otherwise copy/cut operates on the current line. Text prompts copy/cut the whole field.",
        "Space in the right pane toggles a checkbox. J/K move sibling checklist subtrees; </> outdent or indent. Z resets checkboxes after confirmation. Show completed items before moving or indenting.", "",
        "# Properties and organisation",
        "M on a note opens Note Properties: title, labels, colour, pin and archive. A note with multiple labels appears in multiple categories but remains a single file.",
        "Y or Edit > Copy to Calendar sends the note title and body to the configured command. Successful copies set the calendar event flag; clear it in Note Properties.",
        "Manage Labels renames, merges or removes labels across all notes, including archived notes. Removing a label does not delete notes.",
        "Search offers title/content scope and case sensitivity; Filter tag opens a label picker. Select All labels to clear the filter. View switches between active and archived notes and controls checklist progress.", "",
        "# Local files and preferences",
        "Notes are ordinary Markdown files with optional metadata. The default directory is ~/.oddjob. Run oddjob DIRECTORY to use another notebook. Avoid concurrent edits or synchronisation while editing.",
        "Options controls the theme, line drawing and mouse support. Preferences: ~/.oddofficerc and ~/.oddjobrc. Use --default-config or --keybindings to print settings."
    };
    text_view("Using Oddjob", lines, sizeof lines / sizeof *lines);
}

static void about_page(void)
{
    const char *lines[] = {
        "Oddjob 1.0pl2", "Won't be big and professional like GNU",
        "Bobbi + GPT6.2", "Local-first Markdown notebook and checklist manager",
        "Portable C / POSIX / ANSI terminals", "No linked dependencies other than libc.",
        "Ordinary files, no mandatory network services."
    };
    text_view("About Oddjob", lines, sizeof lines / sizeof *lines);
}

static void keys_page(void) {
    char storage[NB][512], keyname[32], label[64];
    const char *lines[NB + 1];
    int i, j, used;
    lines[0] = "Esc cancels dialogs. Editor and dialog navigation use fixed keys.";
    for (i = 0; i < NB; i++) {
        snprintf(label, sizeof label, "%s", bindings[i].name);
        for (j = 0; label[j]; j++) if (label[j] == '-' || label[j] == '.') label[j] = ' ';
        label[0] = (char) toupper((unsigned char) label[0]);
        used = snprintf(storage[i], sizeof storage[i], "%-26s ", label);
        for (j = 0; j < 12 && bindings[i].keys[j] >= 0; j++) {
            suite_keyname(bindings[i].keys[j], keyname, sizeof keyname);
            if (used >= (int) sizeof storage[i] - 40) break;
            used += snprintf(storage[i] + used, sizeof storage[i] - used, "%s%s", j ? ", ": "", keyname);
        }
        if (!j) snprintf(storage[i] + used, sizeof storage[i] - used, "(menu only / unbound)");
        lines[i + 1] = storage[i];
    }
    text_view("Current key bindings", lines, NB + 1);
}

/* Menu navigation and command dispatch. */
/* Keep checklist operations discoverable without requiring memorised keys. */
static int checklist_menu(void) {
    const char *labels[] = {"Toggle checkbox", "Move item up", "Move item down", "Indent item", "Outdent item", "Reset all checkboxes"};
    const char *actions = " kj><z";
    int at = 0, k, i;
    for (;;) {
        int w = cols > 48 ? 48 : cols-2, x = (cols-w)/2+1, y = (rows-10)/2+1;
        if (rows < 12 || w < 25) return 0;
        box(y,x,w,10," Checklist commands ");
        for(i=0;i<6;i++) line(y+2+i,x+2,w-4,i==at?C_DIALOG_SEL:C_DIALOG,labels[i]);
        line(y+8,x+2,w-4,C_DIALOG,"Enter Select   Esc Cancel");
        fflush(stdout); k=key();
        if(k==K_ESC || k==K_EOF) return 0;
        if(k==K_UP || k==K_BTAB) at=(at+5)%6;
        if(k==K_DOWN || k==9) at=(at+1)%6;
        if(k==K_MOUSE && !(mb&96) && mx>=x+2 && mx<x+w-2 && my>=y+2 && my<y+8) { at=my-y-2; k=13; }
        if(k==13 || k==10) return actions[at];
    }
}

static int menu(int g) {
    static const char *items[5][12] = {
        {
            "New note", "Reload", "Quit"
        }, {
            "Edit note", "External editor", "Note Properties", "Delete", "Pin", "Archive", "Manage Labels...", "Checklist commands...", "Cut note", "Copy note", "Paste note", "Copy to Calendar"
        }, {
            "Search...", "Filter tag...", "Archived notes", "Hide completed", "Checklist progress"
        }, {
            "Colour theme...", "Line drawing...", "Mouse support"
        }, {
            "Using Oddjob", "Key bindings...", "About Oddjob"
        }
    };
    static const char *actions[] = {
        "nrq", "\remdpaL!\030\003\026Y", "/gvhC", "tbl", ""
    };
    static int ns[] = {
        3, 12, 5, 3, 3
    }, xs[] = {
        1, 8, 15, 22, 32
    };
    static const char *acc[] = {
        "nrq", "exmdpalctoyr", "sfahc", "clm", "uka"
    };
    int i, k, j = 0, x, w = 32;
    char lab[64], keylabel[32];
    for (; ; ) {
        draw();
        if (rows < ns[g] + 5 || cols < 37) return 0;
        if (w > cols) w = cols;
        x = xs[g];
        if (x + w > cols) x = cols - w + 1;
        if (x < 1) x = 1;
        line(2, x, strlen(g == 0 ? " File ": g == 1 ? " Edit ": g == 2 ? " View ": g == 3 ? " Options ": " Help "), C_PULL_SEL, g == 0 ? " File ": g == 1 ? " Edit ": g == 2 ? " View ": g == 3 ? " Options ": " Help ");
        {
            int r;
            char hot[2];
            hot[0] = "FEVOH"[g];
            hot[1] = 0;
            line(2, xs[g] + 1, 1, C_PULL_HOT_SEL, hot);
            for (r = 0; r < ns[g] + 2; r++) line(3 + r, x, w, C_MENU, "");
            art_role(3, x, 'l', 1, C_PULL_BORDER);
            art_role(3, x + 1, 'q', w - 2, C_PULL_BORDER);
            art_role(3, x + w - 1, 'k', 1, C_PULL_BORDER);
            for (r = 0; r < ns[g]; r++) {
                art_role(4 + r, x, 'x', 1, C_PULL_BORDER);
                art_role(4 + r, x + w - 1, 'x', 1, C_PULL_BORDER);
            }
            art_role(4 + ns[g], x, 'm', 1, C_PULL_BORDER);
            art_role(4 + ns[g], x + 1, 'q', w - 2, C_PULL_BORDER);
            art_role(4 + ns[g], x + w - 1, 'j', 1, C_PULL_BORDER);
        }
        for (i = 0; i < ns[g]; i++) {
            const char *p = items[g][i];
            int checked = (g == 1 && note_selected() && ((i == 4 && meta[sel].pinned) || (i == 5 && meta[sel].archived))) || (g == 2 && ((i == 0 && *query) || (i == 1 && *tag) || (i == 2 && archived) || (i == 3 && hide_done) || (i == 4 && progress))) || (g == 3 && i == 2 && appearance_mouse_enabled(mouse_pref));
            char hot[2];
            suite_shortcut(bindings, NB, g == 1 ? "\remdpaL!\030\003\026Y"[i]: g == 4 ? (i == 0 ? K_F1: i == 1 ? K_F4: 'i'): actions[g][i], keylabel, sizeof keylabel);
            if ((int)(strlen(p) + strlen(keylabel) + 2) < w - 4) snprintf(lab, sizeof lab, "%-*s%s", w - 4 - (int) strlen(keylabel), p, keylabel);
            else snprintf(lab, sizeof lab, "%s", p);
            printf("\033[%d;%dH%s%s ", 4 + i, x + 1, themes[theme].sgr[i == j ? C_PULL_SEL : C_MENU],
                appearance_pip(checked, wcwidth((wchar_t) 0x2022) == 1));
            line(4 + i, x + 3, w - 4, i == j ? C_PULL_SEL: C_MENU, lab);
            while (*p && tolower((unsigned char) * p) != acc[g][i]) p++;
            if (*p) {
                hot[0] = *p;
                hot[1] = 0;
                line(4 + i, x + 3 + (int)(p - items[g][i]), 1, i == j ? C_PULL_HOT_SEL: C_PULL_HOT, hot);
            }
        }
        fflush(stdout);
        k = key();
        if (k == K_ESC || k == K_EOF) return 0;
        if (k == K_LEFT || k == K_RIGHT) {
            g = (g + (k == K_LEFT ? 4: 1)) % 5;
            j = 0;
        } else if (k == K_UP) j = (j + ns[g] - 1) % ns[g];
        else if (k == K_DOWN) j = (j + 1) % ns[g];
        else if (k == K_MOUSE) {
            if (mb & 224) continue;
            if (my == 2) {
                int m = menu_at(mx);
                if (m < 0 || m == g) return 0;
                g = m;
                j = 0;
            } else if (my >= 4 && my < 4 + ns[g] && mx >= x && mx < x + w) {
                j = my - 4;
                k = 13;
            } else return 0;
        } else if (k >= 32 && k < 127) {
            const char *p = strchr(acc[g], tolower(k));
            if (p && p - acc[g] < ns[g]) {
                j = (int)(p - acc[g]);
                k = 13;
            }
        }
        if (k == 13 || k == 10) {
            if (g == 1) return "\remdpaL!\030\003\026Y"[j];
            if (g == 4) return j == 0 ? K_F1: j == 1 ? K_F4: 'i';
            return actions[g][j];
        }
    }
}

/* Collect labels from the entire notebook, including archived notes. */
typedef struct {
    char name[256];
    int selected;
} Label;
static int labelcmp(const void *a, const void *b) {
    return strcasecmp(((const Label *) a)->name, ((const Label *) b)->name);
}

static int labeladd(Label **list, int *num, const char *name, int selected) {
    int i;
    Label *v;
    if (!* name) return 1;
    for (i = 0; i < * num; i++) if (!strcasecmp(( *list) [i].name, name)) {
        if (selected)( *list) [i].selected = 1;
        return 1;
    }
    v = realloc( *list, ( *num + 1) * sizeof **list);
    if (!v) return 0;
    * list = v;
    strcpy(v[ * num].name, name);
    v[ * num].selected = selected;
    ( *num)++;
    return 1;
}

static int collect(Label **list, int *num, const char *tags, int selected) {
    const char *a;
    char v[256];
    while (*tags) {
        while (*tags == '[' || *tags == ',' || isspace((unsigned char) * tags)) tags++;
        a = tags;
        while (*tags && *tags != ',' && *tags != ']') tags++;
        value(v, sizeof v, a, tags - a);
        if (!labeladd(list, num, v, selected)) return 0;
        if (*tags) tags++;
    }
    return 1;
}

static int all_labels(Label **list, int *num) {
    DIR *d;
    struct dirent * e;
    char p[4096], *s;
    size_t n, z;
    Meta m;
    struct stat st;
    d = opendir(root);
    if (!d) return 0;
    while ((e = readdir(d))) {
        n = strlen(e->d_name);
        if (n < 4 || strcmp(e->d_name + n - 3, ".md")) continue;
        path(p, e->d_name);
        if (lstat(p, &st) || !S_ISREG(st.st_mode)) continue;
        s = load(p, &z);
        if (!s) continue;
        m = parse(s, e->d_name);
        free(s);
        if (!collect(list, num, m.tags, 0)) {
            closedir(d);
            return 0;
        }
    }
    closedir(d);
    return 1;
}

/* Select one existing label, or clear the filter. */
static int pick_filter(void) {
    Label *list = NULL;
    int n = 0, at = 0, top = 0, h, w, x, y, i, k, ok = 0;
    if (!all_labels(&list, &n)) { free(list); msg("Cannot read labels."); return 0; }
    if (n) qsort(list, n, sizeof *list, labelcmp);
    for (i = 0; i < n; i++) if (!strcasecmp(tag, list[i].name)) at = i + 1;
    for (;;) {
        draw();
        h = rows - 8; if (h > 14) h = 14;
        if (h < 2 || cols < 30) break;
        w = cols > 64 ? 64 : cols - 2;
        x = (cols - w) / 2 + 1; y = (rows - h - 4) / 2 + 1;
        if (at < top) top = at;
        if (at >= top + h) top = at - h + 1;
        box(y, x, w, h + 4, "Filter by label");
        for (i = 0; i < h; i++) {
            int j = top + i;
            line(y + 1 + i, x + 2, w - 4, j == at ? C_DIALOG_SEL : C_DIALOG,
                j == 0 ? "All labels (no filter)" : j <= n ? list[j - 1].name : "");
        }
        line(y + h + 2, x + 2, w - 4, C_DIALOG, "Enter Apply   Esc Cancel");
        fflush(stdout); k = key();
        if (k == K_ESC || k == K_EOF) break;
        if (k == K_UP && at > 0) at--;
        if (k == K_DOWN && at < n) at++;
        if (k == K_PGUP) at = at > h ? at - h : 0;
        if (k == K_PGDN) at = at + h < n ? at + h : n;
        if (k == K_MOUSE && !(mb & 224) && my > y && my <= y + h && mx > x && mx < x + w && top + my - y - 1 <= n) at = top + my - y - 1;
        if (k == 13 || k == 10) { strcpy(tag, at ? list[at - 1].name : ""); ok = 1; break; }
    }
    free(list); return ok;
}

/* Edit a temporary metadata record; commit only after OK. */
static int properties(Meta *m, const char *p) {
    static const char *colours[] = {
        "", "red", "green", "yellow", "blue", "magenta", "cyan"
    };
    Label *list = NULL;
    int num = 0, at = 0, first = 0, focus = 0, colour = 0, k, i, h, w, x, y, shown, ok = 0;
    char buf[512], name[256], tags[256];
    size_t used, len;
    struct stat st;
    struct tm * tm;
    if (!all_labels( &list, &num) || !collect( &list, &num, m->tags, 1)) goto done;
    if (num) qsort(list, num, sizeof * list, labelcmp);
    for (i = 0; i < 7; i++) if (!strcmp(m->colour, colours[i])) colour = i;
    if (rows < 17 || cols < 40) {
        msg("Properties requires a 40x17 terminal.");
        goto done;
    }
    for (; ; ) {
        w = cols > 64 ? 64: cols - 2;
        shown = rows - 14;
        if (shown > 9) shown = 9;
        h = shown + 13;
        x = (cols - w) / 2 + 1;
        y = (rows - h) / 2 + 1;
        if (at < first) first = at;
        if (at >= first + shown) first = at - shown + 1;
        draw();
        box(y, x, w, h, "Note Properties");
        snprintf(buf, sizeof buf, "Title: %s", m->title);
        line(y + 1, x + 2, w - 4, focus == 0 ? C_DIALOG_SEL: C_DIALOG, buf);
        line(y + 2, x + 2, w - 4, C_DIALOG_HEAD, "Labels (Space toggles):");
        for (i = 0; i < shown; i++) {
            buf[0] = 0;
            if (first + i < num) snprintf(buf, sizeof buf, "[%c] %s", list[first + i].selected ? 'x': ' ', list[first + i].name);
            line(y + 3 + i, x + 2, w - 4, focus == 1 && first + i == at ? C_DIALOG_SEL: C_DIALOG, buf);
        }
        line(y + 3 + shown, x + 2, w - 4, focus == 2 ? C_BUTTON_SEL: C_BUTTON, "[ New label... ]");
        snprintf(buf, sizeof buf, "Colour: %s", colour ? colours[colour]: "Default");
        line(y + 4 + shown, x + 2, w - 4, focus == 3 ? C_DIALOG_SEL: C_DIALOG, buf);
        if (colour) {
            static const int ansi[] = {
                0, 31, 32, 33, 34, 35, 36
            };
            printf("\033[%d;%dH\033[%dm####", y + 4 + shown, x + w - 8, ansi[colour]);
        }
        snprintf(buf, sizeof buf, "[%c] Pinned", m->pinned ? 'x': ' ');
        line(y + 5 + shown, x + 2, w - 4, focus == 4 ? C_DIALOG_SEL: C_DIALOG, buf);
        snprintf(buf, sizeof buf, "[%c] Archived", m->archived ? 'x': ' ');
        line(y + 6 + shown, x + 2, w - 4, focus == 5 ? C_DIALOG_SEL: C_DIALOG, buf);
        snprintf(buf, sizeof buf, "[%c] Calendar event", m->calendar_event ? 'x' : ' ');
        line(y + 7 + shown, x + 2, w - 4, focus == 6 ? C_DIALOG_SEL : C_DIALOG, buf);
        buf[0] = 0;
        if (!stat(p, &st) && (tm = localtime( &st.st_mtime))) strftime(buf, sizeof buf, "Modified: %Y-%m-%d %H:%M", tm);
        line(y + 8 + shown, x + 2, w - 4, C_DIALOG, buf);
        snprintf(buf, sizeof buf, "Created: %s", *m->created ? m->created: "Unknown (recorded on save)");
        line(y + 9 + shown, x + 2, w - 4, C_DIALOG, buf);
        line(y + 10 + shown, x + 2, 12, focus == 7 ? C_BUTTON_SEL: C_BUTTON, "[ OK ]");
        line(y + 10 + shown, x + 16, 12, focus == 8 ? C_BUTTON_SEL: C_BUTTON, "[ Cancel ]");
        fflush(stdout);
        k = key();
        if (k == K_ESC || k == K_EOF) break;
        if (k == 9 || k == K_BTAB) {
            focus = (focus + (k == 9 ? 1: 8)) % 9;
            continue;
        }
        if (k == K_MOUSE) {
            if ((mb & 96) || mx < x + 1 || mx >= x + w - 1) continue;
            i = my - y;
            if (i == 1) focus = 0;
            else if (i >= 3 && i < 3 + shown) {
                focus = 1;
                at = first + i - 3;
                if (at >= num) at = num ? num - 1: 0;
            } else if (i >= 3 + shown && i <= 7 + shown) focus = i - shown - 1;
            else if (i == 10 + shown) focus = mx < x + 16 ? 7: 8;
            else continue;
            k = 13;
        }
        if (focus == 1 && (k == K_UP || k == K_DOWN)) {
            if (k == K_UP && at > 0) at--;
            if (k == K_DOWN && at + 1 < num) at++;
            continue;
        }
        if (focus == 3 && (k == K_LEFT || k == K_RIGHT || k == K_UP || k == K_DOWN)) {
            colour = (colour + ((k == K_LEFT || k == K_UP) ? 6: 1)) % 7;
            continue;
        }
        if (k != 13 && k != 10 && k != ' ') continue;
        if (focus == 0) prompt("Note title", m->title, sizeof m->title);
        else if (focus == 1 && num) list[at].selected = !list[at].selected;
        else if (focus == 2) {
            name[0] = 0;
            if (prompt("New label", name, sizeof name) && *name) {
                if (strpbrk(name, ",[]\"\\")) {
                    msg("Label cannot contain commas, brackets, quotes or backslashes.");
                    continue;
                }
                if (!labeladd(&list, &num, name, 1)) goto done;
                qsort(list, num, sizeof * list, labelcmp);
                for (i = 0; i < num; i++) if (!strcasecmp(list[i].name, name)) at = i;
            }
        } else if (focus == 3) colour = (colour + 1) % 7;
        else if (focus == 4) m->pinned = !m->pinned;
        else if (focus == 5) m->archived = !m->archived;
        else if (focus == 6) m->calendar_event = !m->calendar_event;
        else if (focus == 8) break;
        else if (focus == 7) {
            used = 1;
            tags[0] = '[';
            tags[1] = 0;
            for (i = 0; i < num; i++) if (list[i].selected) {
                len = strlen(list[i].name);
                if (used + len + 5 >= sizeof tags) break;
                if (used > 1) {
                    tags[used++] = ',';
                    tags[used++] = ' ';
                }
                memcpy(tags + used, list[i].name, len);
                used += len;
            }
            if (i < num) {
                msg("Too many labels for this note.");
                continue;
            }
            tags[used++] = ']';
            tags[used] = 0;
            if (strpbrk(m->title, "\"\\")) {
                msg("Title cannot contain quotes or backslashes yet.");
                continue;
            }
            strcpy(m->tags, tags);
            strcpy(m->colour, colours[colour]);
            ok = 1;
            break;
        }
    }
    done: free(list);
    return ok;
}

static void creation(Meta *m, const char *p) {
    struct stat st;
    time_t t;
    struct tm * tm;
    if (*m->created) return;
    t = time(NULL);
    if (!stat(p, &st)) t = st.st_mtime;
    tm = gmtime( &t);
    if (tm) strftime(m->created, sizeof m->created, "%Y-%m-%dT%H:%M:%SZ", tm);
}

/* Rewrite known metadata while preserving unknown header lines and the body. */
static int write_meta(const char *p, const char *s, size_t n, Meta m) {
    char buf[1024];
    size_t a, b, z;
    Buf out;
    int ok;
    creation( &m, p);
    memset(&out, 0, sizeof out);
    str(&out, "---\n");
    if (m.body) {
        a = nextline(s, 0);
        while (a < m.body) {
            b = endline(s, a);
            z = nextline(s, a);
            if ((b - a == 3 && !memcmp(s + a, "---", 3)) || (b - a == 4 && !memcmp(s + a, "---\r", 4))) break;
            if (strncmp(s + a, "title:", 6) && strncmp(s + a, "tags:", 5) && strncmp(s + a, "labels:", 7) && strncmp(s + a, "colour:", 7) && strncmp(s + a, "pinned:", 7) && strncmp(s + a, "calendar_event:", 15) && strncmp(s + a, "archived:", 9) && strncmp(s + a, "created:", 8)) add(&out, s + a, z - a);
            a = z;
        }
    }
    snprintf(buf, sizeof buf, "title: \"%s\"\ntags: %s\ncolour: \"%s\"\npinned: %s\narchived: %s\ncalendar_event: %s\ncreated: %s\n---\n", m.title, *m.tags ? m.tags: "[]", m.colour, m.pinned ? "true": "false", m.archived ? "true": "false", m.calendar_event ? "true" : "false", m.created);
    str(&out, buf);
    add(&out, s + m.body, n - m.body);
    ok = savefile(p, out.s, out.n);
    free(out.s);
    return ok;
}

/* The configured shell command receives note data separately from its
 * source text. A successful child must mean that the event was saved. */
static void copy_to_calendar(void)
{
    char p[4096], *s, *current;
    size_t n, current_size;
    Meta m;
    pid_t pid, waited;
    int result = 0;

    if (!*calendar_command) {
        msg("Calendar command is disabled.");
        return;
    }
    path(p, names[sel]);
    s = load(p, &n);
    if (!s) {
        msg("Cannot read note.");
        return;
    }
    m = parse(s, names[sel]);
    if (m.calendar_event && !confirm("Already copied to calendar. Copy again?")) {
        free(s);
        return;
    }
    restore();
    pid = fork();
    if (!pid) {
        if (setenv("ODDJOB_TITLE", m.title, 1) ||
            setenv("ODDJOB_BODY", s + m.body, 1) ||
            setenv("ODDJOB_FILE", p, 1))
            _exit(127);
        execl("/bin/sh", "sh", "-c", calendar_command, (char *)0);
        _exit(127);
    }
    waited = -1;
    if (pid > 0) {
        do { waited = waitpid(pid, &result, 0); }
        while (waited < 0 && errno == EINTR);
    }
    if (!enter()) stop = 1;
    if (waited != pid || pid < 0 || !WIFEXITED(result) || WEXITSTATUS(result)) {
        free(s);
        msg("Calendar copy cancelled or failed; note unchanged.");
        return;
    }
    current = load(p, &current_size);
    if (!current || current_size != n || memcmp(current, s, n)) {
        msg("Event saved; note changed externally, flag not set.");
    } else {
        m.calendar_event = 1;
        if (!write_meta(p, current, current_size, m))
            msg("Event saved; could not set note flag.");
        else
            msg("Copied to calendar.");
    }
    free(current);
    free(s);
    scan();
}

static void metadata(int k) {
    char p[4096], *s;
    size_t n;
    Meta m;
    path(p, names[sel]);
    s = load(p, &n);
    if (!s) return;
    m = parse(s, names[sel]);
    if (k == 'p') m.pinned = !m.pinned;
    else if (k == 'a') m.archived = !m.archived;
    else if (!properties( &m, p)) {
        free(s);
        return;
    }
    if (!write_meta(p, s, n, m)) msg("Metadata save failed.");
    free(s);
    scan();
}

/* Global label changes scan the entire notebook, not just the filtered index. */
static void manage_labels(const char *initial) {
    Label *list = NULL, *note = NULL;
    int num = 0, at = 0, first = 0, i, k, w, x, y, h, nn, changed = 0, failed = 0;
    char old[256], replacement[256], buf[512], p[4096], *s;
    size_t n, z, used, len;
    DIR *d;
    struct dirent * e;
    struct stat st;
    Meta m;
    if (!all_labels( &list, &num) || !num) {
        free(list);
        msg("No labels available.");
        return;
    }
    qsort(list, num, sizeof * list, labelcmp);
    if (initial) {
        for (at = 0; at < num; at++) if (!strcasecmp(initial, list[at].name)) break;
        if (at == num) {
            msg("This category is not an editable label.");
            goto done;
        }
        k = 13;
        goto chosen;
    }
    for (; ; ) {
        h = rows - 8;
        if (h > 12) h = 12;
        if (h < 2 || cols < 40) goto done;
        w = cols > 64 ? 64: cols - 2;
        x = (cols - w) / 2 + 1;
        y = (rows - h - 5) / 2 + 1;
        if (at < first) first = at;
        if (at >= first + h) first = at - h + 1;
        draw();
        box(y, x, w, h + 5, "Manage Labels");
        for (i = 0; i < h; i++) line(y + 1 + i, x + 2, w - 4, i + first == at ? C_DIALOG_SEL: C_DIALOG, i + first < num ? list[i + first].name: "");
        line(y + h + 2, x + 2, w - 4, C_DIALOG, "Enter Rename/Merge   D Delete   Esc Close");
        fflush(stdout);
        k = key();
        if (k == K_ESC || k == K_EOF) goto done;
        if (k == K_UP && at > 0) at--;
        else if (k == K_DOWN && at + 1 < num) at++;
        else if (k == K_MOUSE && my > y && my <= y + h && mx > x && mx < x + w && first + my - y - 1 < num) at = first + my - y - 1;
        else if (k == 13 || k == 10 || k == 'd' || k == 'D') break;
    }
    chosen: strcpy(old, list[at].name);
    replacement[0] = 0;
    if (k == 13 || k == 10) {
        strcpy(replacement, old);
        if (!prompt("Rename or merge into label", replacement, sizeof replacement) || !* replacement || strpbrk(replacement, ",[]\"\\")) goto done;
    }
    if (!strcmp(old, replacement)) goto done;
    for (i = 0; i < num; i++) if (i != at && !strcasecmp(list[i].name, replacement)) break;
    {
        char from[280], to[280];
        snprintf(from, sizeof from, "From: %s", old);
        snprintf(to, sizeof to, "To: %s", replacement);
        draw();
        if (!confirm_detail( !* replacement ? "Remove label from all notes?": i < num ? "Merge labels in all notes?": "Rename label in all notes?", from, *replacement ? to: NULL)) goto done;
    }
    d = opendir(root);
    if (!d) goto done;
    while ((e = readdir(d))) {
        n = strlen(e->d_name);
        if (n < 4 || strcmp(e->d_name + n - 3, ".md")) continue;
        path(p, e->d_name);
        if (lstat(p, &st) || !S_ISREG(st.st_mode)) continue;
        s = load(p, &z);
        if (!s) {
            failed++;
            continue;
        }
        m = parse(s, e->d_name);
        if (!tagmatch(m.tags, old)) {
            free(s);
            continue;
        }
        nn = 0;
        note = NULL;
        if (!collect( &note, &nn, m.tags, 0)) {
            failed++;
            free(note);
            free(s);
            continue;
        }
        used = 1;
        buf[0] = '[';
        for (i = 0; i < nn; i++) {
            const char *v = note[i].name;
            if (!strcasecmp(v, old)) {
                if (!* replacement) continue;
                if (strcasecmp(old, replacement) && tagmatch(m.tags, replacement)) continue;
                v = replacement;
            }
            len = strlen(v);
            if (used + len + 4 >= sizeof m.tags) break;
            if (used > 1) {
                buf[used++] = ',';
                buf[used++] = ' ';
            }
            memcpy(buf + used, v, len);
            used += len;
        }
        if (i < nn) failed++;
        else {
            buf[used++] = ']';
            buf[used] = 0;
            strcpy(m.tags, buf);
            if (write_meta(p, s, z, m)) changed++;
            else failed++;
        }
        free(note);
        free(s);
    }
    closedir(d);
    scan();
    snprintf(buf, sizeof buf, "Updated %d notes; %d failed/skipped.", changed, failed);
    msg(buf);
    done: free(list);
}

static void edit(const char *n) {
    char p[4096];
    const char *ed = getenv("EDITOR");
    pid_t pid;
    int status;
    path(p, n);
    if (!ed || !* ed) ed = "vi";
    restore();
    pid = fork();
    if (pid == 0) {
        execlp(ed, ed, p, (char *) 0);
        perror(ed);
        _exit(127);
    }
    if (pid > 0) {
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR);
    }
    if (!enter()) stop = 1;
    scan();
}

/* Create a distinct file before opening the editor; never overwrite an existing note. */
static void create(void) {
    char n[256], p[4096];
    int i, fd;
    n[0] = 0;
    if (!prompt("New note title", n, sizeof n - 4)) return;
    for (i = 0; n[i]; i++) if (n[i] == '/' || n[i] == '\\' || (unsigned char) n[i] < 32) n[i] = '_';
    if (!* n || n[0] == '.') return;
    strcat(n, ".md");
    path(p, n);
    fd = open(p, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        msg("Cannot create note (possibly already exists).");
        return;
    }
    close(fd);
    {
        Meta m = parse("", n);
        if (!write_meta(p, "", 0, m)) msg("Could not initialise metadata.");
    }
    query[0] = tag[0] = 0;
    archived = 0;
    scan();
    for (i = 0; i < count; i++) if (!strcmp(names[i], n)) {
        sel = i;
        treebuild();
        cursor = offset = 0;
        builtin(names[i]);
        scan();
        break;
    }
}

static char cut_id[64], cut_path[4096];
static void notecopy(int cut)
{
    char p[4096], id[64];
    char *s;
    size_t n;
    Buf text = {0}, rich = {0};
    Meta m;
    if (!note_selected()) { msg("No note selected."); return; }
    path(p, names[sel]);
    s = load(p, &n);
    if (!s) { msg("Cannot read note."); return; }
    m = parse(s, names[sel]);
    str(&text, m.title); str(&text, "\n"); str(&text, s+m.body);
    /* Prefix title to native text so filename-only notes retain their title. */
    str(&rich, m.title); str(&rich, "\n"); add(&rich, s, n);
    if (!officeclip_put(OFFCLIP_NOTE, &text, &rich, id)) msg(error_msg);
    else {
        cut_id[0] = 0;
        if (cut) {
            strcpy(cut_id, id); strcpy(cut_path, p);
            msg("Note cut (pending move). Paste to move.");
        } else msg("Note copied.");
    }
    free(s); free(text.s); free(rich.s);
}

static void notepaste(void)
{
    OfficeClip c;
    char title[256], name[256], p[4096];
    const char *body, *nl;
    size_t n, i;
    int fd, k, ok;
    if (!officeclip_get(&c)) { msg(error_msg); return; }
    body = c.kind == OFFCLIP_NOTE ? c.rich.s : c.text.s;
    if (!body) goto done;
    nl = strchr(body, '\n');
    n = nl ? (size_t)(nl-body) : strlen(body);
    if (n > sizeof title-1) n = sizeof title-1;
    memcpy(title, body, n); title[n] = 0;
    if (!*title) strcpy(title, "Pasted note");
    for (i = 0; title[i]; i++)
        if (title[i] == '/' || title[i] == '\\' || (unsigned char)title[i] < 32 || title[i] == 127) title[i] = '_';
    if (title[0] == '.') title[0] = '_';
    if (!prompt("Paste note filename", title, sizeof title) || !*title) goto done;
    for (i = 0; title[i]; i++)
        if (title[i] == '/' || title[i] == '\\' || (unsigned char)title[i] < 32 || title[i] == 127) title[i] = '_';
    if (title[0] == '.') title[0] = '_';
    for (k = 0; k < 10000; k++) {
        if (k) snprintf(name, sizeof name, "%.220s-%d.md", title, k);
        else snprintf(name, sizeof name, "%.220s.md", title);
        path(p, name);
        fd = open(p, O_WRONLY|O_CREAT|O_EXCL, 0600);
        if (fd >= 0 || errno != EEXIST) break;
    }
    if (fd < 0) { msg("Cannot create pasted note."); goto done; }
    close(fd);
    if (c.kind == OFFCLIP_NOTE && nl) {
        body = nl+1;
        ok = savefile(p, body, strlen(body));
    } else {
        Meta m = parse("", name);
        snprintf(m.title, sizeof m.title, "%.255s", title);
        ok = write_meta(p, body, strlen(body), m);
    }
    if (!ok) { unlink(p); msg("Cannot save pasted note."); }
    else {
        msg("Note pasted.");
        if (*cut_id && !strcmp(cut_id, c.id) && c.kind == OFFCLIP_NOTE && nl) {
            size_t oldn;
            char *old = load(cut_path, &oldn);
            if (old && oldn == strlen(body) && !memcmp(old, body, oldn)) {
                if (confirm("Remove original note after move?") && unlink(cut_path))
                    msg("Original kept; removal failed.");
            } else msg("Original changed; copied instead.");
            free(old); cut_id[0] = 0;
        }
        query[0] = tag[0] = 0; archived = 0; scan(); offset = cursor = 0;
    }
done:
    officeclip_free(&c);
}

/* Application setup and main event loop. */
static void cleanup(void) {
    int i;
    for (i = 0; i < count; i++) free(names[i]);
    free(names);
    free(meta);
    free(tree);
    for (i = 0; i < nclosed; i++) free(closed_groups[i]);
    free(closed_groups);
    free(art_buffer.s);
}

int main(int argc, char **argv) {
    const char *home = getenv("HOME");
    int k;
    char p[4096];
    atexit(cleanup);
    setlocale(LC_CTYPE, "");
    if (argc == 2 && ( !strcmp(argv[1], "--keybindings") || !strcmp(argv[1], "--default-config"))) {
        prefs(0);
        if (!strcmp(argv[1], "--default-config")) {
            suite_defaults(bindings, NB);
            theme = 0;
            borders = 0;
            mouse_pref = 0;
            officeclip_config("auto");
        }
        printf("clipboard = %s\n", officeclip_mode());
        if (!strcmp(argv[1], "--keybindings")) appearance_palette_print();
        printf("theme = %s\nborders = %s\nmouse = %s\n", themes[theme].id, border_names[borders], mouse_pref == 1 ? "on": mouse_pref == 2 ? "off": "auto");
        printf("calendar-command = %s\n", !strcmp(argv[1], "--default-config") ? DEFAULT_CALENDAR_COMMAND : calendar_command);
        suite_print(bindings, NB);
        return 0;
    }
    if (argc > 2) {
        fprintf(stderr, "Usage: oddjob [notes-directory]\n");
        return 1;
    }
    if (argc == 2) {
        if (strlen(argv[1]) >= sizeof root) return 1;
        strcpy(root, argv[1]);
    } else {
        if (!home || strlen(home) > sizeof root - 20) return 1;
        sprintf(root, "%s/.oddjob", home);
    }
    if (mkdir(root, 0700) && errno != EEXIST) {
        perror(root);
        return 1;
    }
    prefs(0);
    scan();
    if (!enter()) {
        fprintf(stderr, "Terminal required\n");
        return 1;
    }
    atexit(restore);
    signal(SIGTERM, sig);
    signal(SIGINT, sig);
    signal(SIGHUP, sig);
    while (!stop) {
        if (focus) {
            int total = lines();
            if (cursor >= total) cursor = total - 1;
            if (cursor < offset) offset = cursor;
            if (cursor >= offset + rows - 5) offset = cursor - rows + 6;
        }
        draw();
        k = key();
        if (k != K_ESC && k != K_MOUSE && k != K_EOF) k = suite_dispatch(bindings, NB, k);
        if (k == K_F10 || k == K_ESC) k = menu(0);
        else if (k == ALT('f') || k == ALT('e') || k == ALT('v') || k == ALT('o') || k == ALT('h')) k = menu(k == ALT('f') ? 0: k == ALT('e') ? 1: k == ALT('v') ? 2: k == ALT('o') ? 3: 4);
        if (k == K_MOUSE) {
            if (mb & 128) {
                if (drag) prefs(4);
                drag = 0;
                continue;
            }
            if (drag && (mb & 32)) {
                pane_percent = mx * 100 / cols;
                if (pane_percent < 15) pane_percent = 15;
                if (pane_percent > 75) pane_percent = 75;
                continue;
            }
            if (mb & 96) continue;
            if (my == rows - 1 && cols >= 74 && mx >= cols - 21 && note_selected()) {
                k = 'Y';
            } else if (my == 2) {
                int m = menu_at(mx);
                k = m < 0 ? 0: menu(m);
            } else if (my >= 4 && my < rows - 1) {
                if (mx == pane_width() + 1) {
                    drag = 1;
                    continue;
                }
                if (mx <= pane_width()) {
                    if (top + my - 4 < ntree) {
                        treeselect(top + my - 4);
                        focus = 0;
                        if (tree[treepos].note < 0) {
                            if ((mb & 3) == 2) manage_labels(tree[treepos].group);
                            else if ((mb & 3) == 0 && mx == 1) toggle_group();
                        }
                    }
                } else if (note_selected()) {
                    focus = 1;
                    cursor = offset + my - 4;
                }
                continue;
            }
        }
        if (k == 3 || k == 24) { notecopy(k == 24); continue; }
        if (k == 22) { notepaste(); continue; }
        if (k == 12) {
            fputs("\033[2J\033[H", stdout);
            continue;
        }
        if (k == '[' || k == ']') {
            pane_percent += k == '[' ? - 5: 5;
            if (pane_percent < 15) pane_percent = 15;
            if (pane_percent > 75) pane_percent = 75;
            prefs(4);
            continue;
        }
        if (k == 'C') {
            progress = !progress;
            prefs(5);
            continue;
        }
        if (!focus && ntree && tree[treepos].note < 0 && (k == 'm' || k == K_F2)) {
            manage_labels(tree[treepos].group);
            continue;
        }
        if (!focus && ntree && tree[treepos].note < 0 && (k == ' ' || k == 13 || k == 10)) {
            toggle_group();
            continue;
        }
        if (k == '?' || k == K_F1) {
            help_page();
            continue;
        }
        if (k == K_F4) {
            keys_page();
            continue;
        }
        if (k == 'i') {
            about_page();
            continue;
        }
        if (k == 'b') {
            picker(1);
            continue;
        }
        if (k == 'l') {
            mouse_pref = appearance_mouse_enabled(mouse_pref) ? 2: 1;
            fputs(appearance_mouse_sequence(appearance_mouse_enabled(mouse_pref), 1), stdout);
            prefs(3);
            continue;
        }
        if (k == K_EOF) break;
        if (k == 'q' || k == 'Q') {
            if (confirm("Exit Oddjob?")) break;
            continue;
        }
        if (k == 9 || k == K_RIGHT || k == K_LEFT) {
            focus = k == 9 ? !focus: k == K_RIGHT;
            if (focus && !note_selected()) focus = 0;
            if (focus) cursor = offset;
        }
        if (k == K_UP) {
            if (focus) {
                if (cursor > 0) cursor--;
            } else treemove( - 1);
        }
        if (k == K_DOWN) {
            if (focus) {
                if (cursor + 1 < lines()) cursor++;
            } else treemove(1);
        }
        if (!focus && (k == K_HOME || k == K_END || k == K_PGUP || k == K_PGDN)) {
            int dest = k == K_HOME ? 0 : k == K_END ? ntree - 1 : treepos + (k == K_PGUP ? -(rows-5) : rows-5);
            if (dest < 0) dest = 0;
            if (dest >= ntree) dest = ntree - 1;
            treeselect(dest);
            continue;
        }
        if (focus && (k == K_HOME || k == K_END)) {
            cursor = k == K_HOME ? 0 : lines() - 1;
            continue;
        }
        if (k == K_PGUP) {
            offset -= rows - 5;
            if (offset < 0) offset = 0;
            cursor = offset;
        }
        if (k == K_PGDN) {
            offset += rows - 5;
            if (offset >= lines()) offset = lines() - 1;
            cursor = offset;
        }
        if (k == 't') picker(0);
        if (k == 'r') scan();
        if (k == 'g' && pick_filter()) scan();
        if (k == '/' && search_dialog()) scan();
        if (k == 'v') {
            archived = !archived;
            scan();
        }
        if (k == 'h') {
            hide_done = !hide_done;
            offset = cursor = 0;
        }
        if (note_selected() && k == 'Y') copy_to_calendar();
        if (note_selected() && (k == 'm' || k == 'p' || k == 'a')) metadata(k);
        if (k == 'L') manage_labels(NULL);
        if (k == 'n') create();
        if ((k == 10 || k == 13) && note_selected()) {
            builtin(names[sel]);
            scan();
        }
        if (k == 'e' && note_selected()) edit(names[sel]);
        if (k == '!') {
            if (!note_selected()) continue;
            k = checklist_menu();
            if (!k) continue;
            focus = 1;
        }
        if (note_selected() && k == 'z') {
            if (confirm("Reset all checkboxes?")) change('z');
        }
        if (focus && note_selected() && (k == ' ' || k == 'j' || k == 'k' || k == '<' || k == '>')) change(k);
        if (k == 'd' && note_selected()) {
            if (confirm("Delete selected note?")) {
                path(p, names[sel]);
                if (unlink(p)) msg("Delete failed.");
                scan();
                offset = cursor = 0;
            }
        }
    }
    return 0;
}

void add(Buf * b, const char *s, size_t n) {
    char *p;
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2 + 64;
        p = realloc(b->s, b->cap);
        if (!p) {
            perror("realloc");
            exit(1);
        }
        b->s = p;
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}

void str(Buf * b, const char *s) {
    add(b, s, strlen(s));
}

