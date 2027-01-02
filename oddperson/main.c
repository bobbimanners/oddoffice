#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE
#include "card.h"
#include "../common/appearance.h"
#include "../common/keys.h"
#include "../common/suite.h"
#include "../common/officeclip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <fcntl.h>
#include <termios.h>
#include <signal.h>
#include <errno.h>
#include <locale.h>
#include <limits.h>
#include <wchar.h>
static int rows = 24, cols = 80, theme, borders = BORDER_AUTO, mouse_pref, raw, mx, my, mb, drag;
static SuiteStatus status;
static int pick_email_mode;
static void prefs(int writing);

static void msg(const char *s)
{
    suite_status_set( &status, s);
}
static struct termios saved;
static volatile sig_atomic_t stop;

static void restore(void)
{
    if (raw) {
        fputs(appearance_mouse_sequence(0, 0), stdout);
        tcsetattr(0, TCSAFLUSH, &saved);
        fputs("\033[0m\033[?25h\033[?1049l", stdout);
        fflush(stdout);
        raw = 0;
    }
}

static void sig(int n)
{
    (void) n;
    stop = 1;
}

static int enter(void)
{
    struct termios t;
    if (tcgetattr(0, &saved)) return 0;
    t = saved;
    t.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
    t.c_iflag &= ~(IXON | ICRNL);
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    if (tcsetattr(0, TCSAFLUSH, &t)) return 0;
    raw = 1;
    fputs(appearance_mouse_sequence(appearance_mouse_enabled(mouse_pref), 0), stdout);
    fputs("\033[?1049h\033[?25l", stdout);
    return 1;
}

/* Terminal rendering and character widths. */
static int glyph(const char *s, size_t n, int *cells)
{
    wchar_t wc;
    mbstate_t state;
    size_t used;
    unsigned char ch = (unsigned char) * s;
    memset( &state, 0, sizeof state);
    if (ch < 32 || ch == 127) {
        *cells = 1;
        return - 1;
    }
    if (ch < 128) {
        *cells = 1;
        return 1;
    }
    used = mbrtowc( &wc, s, n, &state);
    if (used == (size_t) - 1 || used == (size_t) - 2 || !used) {
        *cells = 1;
        return - 1;
    }
    *cells = wcwidth(wc);
    if (*cells < 0) {
        *cells = 1;
        return - (int) used;
    }
    return (int) used;
}

static int cellwidth(const char *s, size_t n)
{
    int cells, total = 0, k;
    while (n) {
        k = glyph(s, n, &cells);
        if (k < 0) k = - k;
        s += k;
        n -= k;
        total += cells;
    }
    return total;
}

static void text_span(const char *s, int w, int pad, int del)
{
    static const char spaces[] = "                                                                ";
    int k, cells;
    size_t n = strlen(s), run, limit;
    (void) del;
    while (n && w > 0) {
        limit = n < (size_t) w ? n : (size_t) w;
        for (run = 0; run < limit && ((unsigned char) s[run] >= 32 && (unsigned char) s[run] < 127); run++);
        if (run) {
            fwrite(s, 1, run, stdout);
            s += run;
            n -= run;
            w -= (int) run;
            continue;
        }
        k = glyph(s, n, &cells);
        if (cells > w) break;
        if (k < 0) {
            putchar(' ');
            k = - k;
        } else fwrite(s, 1, k, stdout);
        s += k;
        n -= k;
        w -= cells;
    }
    if (pad) while (w > 0) {
        k = w < (int) sizeof spaces - 1 ? w : (int) sizeof spaces - 1;
        fwrite(spaces, 1, k, stdout);
        w -= k;
    }
}

static void line(int y, int x, int w, int role, const char *s)
{
    if (w < 1) return;
    printf("\033[%d;%dH%s", y, x, themes[theme].sgr[role]);
    text_span(s, w, 1, 1);
}
/* Reuse the scratch buffer instead of allocating for every border glyph. */
static Buf art_buffer;

static void art_role(int y, int x, char ch, int n, int role)
{
    art_buffer.n = 0;
    if (art_buffer.s) art_buffer.s[0] = 0;
    appearance_art( &art_buffer, appearance_mode(borders, MB_CUR_MAX > 1), ch, n);
    printf("\033[%d;%dH%s%s", y, x, themes[theme].sgr[role], art_buffer.s ? art_buffer.s : "");
}

static void art(int y, int x, char ch, int n)
{
    art_role(y, x, ch, n, C_DIALOG_BORDER);
}

/* Terminal input and escape decoding. */
static int more(void)
{
    fd_set f;
    struct timeval t;
    FD_ZERO( &f);
    FD_SET(0, &f);
    t.tv_sec = 0;
    t.tv_usec = 100000;
    return select(1, &f, NULL, NULL, &t) > 0;
}

static int key(void)
{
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
        case 'A' : return K_UP;
        case 'B' : return K_DOWN;
        case 'C' : return K_RIGHT;
        case 'D' : return K_LEFT;
        case 'H' : return K_HOME;
        case 'F' : return K_END;
    }
    if (b >= '1' && b <= '9') {
        int n = b - '0';
        while (more() && read(0, &a, 1) == 1) {
            if (a == '~') {
                switch (n) {
                    case 1 : case 7 : return K_HOME;
                    case 2 : return 0x110200;
                    case 3 : return K_DEL;
                    case 4 : case 8 : return K_END;
                    case 5 : return K_PGUP;
                    case 6 : return K_PGDN;
                    case 11 : return K_F1;
                    case 12 : return K_F2;
                    case 13 : return K_F3;
                    case 14 : return K_F4;
                    case 15 : return K_F5;
                    case 17 : return K_F6;
                    case 18 : return K_F7;
                    case 19 : return K_F8;
                    case 20 : return K_F9;
                    case 21 : return K_F10;
                    case 23 : return K_F11;
                    case 24 : return K_F12;
                }
                break;
            }
            if (a == ';' && n == 1) {
                unsigned char modifier, final;
                if (more() && read(0, &modifier, 1) == 1 && more() && read(0, &final, 1) == 1 && modifier == '2') {
                    switch (final) {
                        case 'A' : return K_SU;
                        case 'B' : return K_SD;
                        case 'C' : return K_SR;
                        case 'D' : return K_SL;
                        case 'H' : return ALT('[');
                        case 'F' : return ALT(']');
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

/* Modal drawing and incremental repaint. */
static void box(int y, int x, int w, int h, const char *title)
{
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
    if (*title) {
        int tw = cellwidth(title, strlen(title));
        if (tw > w - 8) tw = w - 8;
        line(y, x + 2, tw + 2, C_DIALOG_HIGHLIGHT, "");
        line(y, x + 3, tw, C_DIALOG_HIGHLIGHT, title);
    }
}

static void separator(int y, int x, int w)
{
    art(y, x, 't', 1);
    art(y, x + 1, 'q', w - 2);
    art(y, x + w - 1, 'u', 1);
}

static void dialog_row(int y, int x, int w, int focused, const char *text)
{
    int role = focused ? C_DIALOG_HIGHLIGHT : C_DIALOG;
    line(y, x, 2, role, focused ? "> " : "  ");
    line(y, x + 2, w - 2, role, text);
}
typedef struct {
    int w, h, x, y, top, at, n, valid;
}
DialogPaint;
/* Return 1 when a popup needs its frame repainted. Cursor moves alone
* must not erase the background, border, or unchanged rows. */

static int dialog_full(const DialogPaint * p, int w, int h, int x, int y, int n)
{
    return !p->valid || p->w != w || p->h != h || p->x != x || p->y != y || p->n != n;
}

static void dialog_remember(DialogPaint * p, int w, int h, int x, int y, int n, int top, int at)
{
    p->w = w;
    p->h = h;
    p->x = x;
    p->y = y;
    p->n = n;
    p->top = top;
    p->at = at;
    p->valid = 1;
}

static int dialog_row_dirty(const DialogPaint * p, int full, int top, int index, int at)
{
    return full || top != p->top || (p->at != at && (index == p->at || index == at));
}
/* Modal confirmation and input dialogs. */

static int confirm_detail(const char *message, const char *source, const char *destination)
{
    ConfirmButtons buttons;
    int w, x, y, h, k, at = 0, i, hit;
    for (;;) {
        w = cols > 62 ? 60 : cols - 2;
        h = rows < 11 ? rows - 2 : 9;
        x = (cols - w) / 2 + 1;
        y = (rows - h) / 2 + 1;
        if (h < (destination ? 7 : source ? 6 : 5) || !appearance_confirm_buttons( &buttons, x, w, 0)) return 0;
        box(y, x, w, h, "Confirm");
        line(y + 2, x + 2, w - 4, C_DIALOG, message);
        if (source) line(y + 3, x + 2, w - 4, C_DIALOG, source);
        if (destination) line(y + 4, x + 2, w - 4, C_DIALOG, destination);
        if (h >= 8) separator(y + h - 3, x, w);
        for (i = 0; i < buttons.count; i++) {
            line(y + h - 2, buttons.x[i] - 1, 1, C_DIALOG_ACCENT, i == at ? ">" : " ");
            line(y + h - 2, buttons.x[i], buttons.width[i], i == at ? C_BUTTON_SEL : C_BUTTON, buttons.label[i]);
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

static int confirm(const char *message)
{
    return confirm_detail(message, NULL, NULL);
}

static void picker(int border)
{
    Appearance a;
    Buf b;
    int r, k;
    appearance_start( &a, border, border ? borders : theme);
    for (;;) {
        memset( &b, 0, sizeof b);
        appearance_draw( &a, &b, rows, cols, theme, borders, MB_CUR_MAX > 1);
        if (b.s) {
            fputs(b.s, stdout);
            free(b.s);
        }
        fflush(stdout);
        k = key();
        if (k == K_EOF) return;
        r = appearance_key( &a, k, k == K_MOUSE ? my : 0);
        if (r < 0) return;
        if (r > 0) {
            if (border) borders = a.selected;
            else theme = a.selected;
            prefs(border ? 2 : 1);
            return;
        }
    }
}
typedef struct {
    char *path, * name, * search;
    int book;
}
Entry;
typedef struct {
    char *path, * name;
}
Book;
static Entry *entries;
static Book *books;
static int count, nb, skipped, scanerrors, * matches, nmatch, sel, top, filter = - 1, detail;
static char root[4096], query[1024], rcfile[4096];
static int filter_focus;
static size_t querypos, queryleft;
static Card preview;
static int preview_index = - 1;
static SuiteBinding bindings[] =  { { "new", 'n', "Ctrl-N, n",  { 0 } },  { "edit", 13, "Enter",  { 0 } },  { "duplicate", 'D', "D",  { 0 } },  { "delete", 'd', "Delete, d",  { 0 } },  { "find", '/', "Ctrl-F, F3, /",  { 0 } },  { "clear-filter", CTRL('G'), "Ctrl-G",  { 0 } },  { "refresh", 'r', "Ctrl-R, r",  { 0 } },  { "redraw", CTRL('L'), "Ctrl-L",  { 0 } },  { "address-book", 'b', "b",  { 0 } },  { "import", 'I', "I",  { 0 } },  { "export", 'E', "E",  { 0 } },  { "copy", CTRL('C'), "Ctrl-C",  { 0 } },  { "quit", 'q', "Alt-Q",  { 0 } },  { "menu", K_F10, "Alt-;, F10",  { 0 } },  { "help", K_F1, "F1, Alt-?, ?",  { 0 } },  { "keybindings", K_F4, "",  { 0 } },  { "about", 'i', "",  { 0 } },  { "theme", 't', "",  { 0 } },  { "borders", 'l', "",  { 0 } },  { "mouse", 'm', "",  { 0 } },  { "menu.file", ALT('f'), "Alt-F",  { 0 } },  { "menu.edit", ALT('e'), "Alt-E",  { 0 } },  { "menu.view", ALT('v'), "Alt-V",  { 0 } },  { "menu.options", ALT('o'), "Alt-O",  { 0 } },  { "menu.help", ALT('h'), "Alt-H",  { 0 } },  { "up", K_UP, "Up, k",  { 0 } },  { "down", K_DOWN, "Down, j",  { 0 } },  { "page-up", K_PGUP, "PageUp",  { 0 } },  { "page-down", K_PGDN, "PageDown",  { 0 } },  { "home", K_HOME, "Home",  { 0 } },  { "end", K_END, "End",  { 0 } },  { "details-up", K_LEFT, "Left",  { 0 } },  { "details-down", K_RIGHT, "Right",  { 0 } },  };
#define NB ((int)(sizeof bindings/sizeof *bindings))

static void *grow(void *p, size_t n)
{
    p = realloc(p, n ? n : 1);
    if (!p) {
        perror("realloc");
        exit(2);
    }
    return p;
}

static char *join(const char *a, const char *b)
{
    char *p = grow(NULL, strlen(a) + strlen(b) + 2);
    sprintf(p, "%s/%s", a, b);
    return p;
}

static int isfile(const char *p, int dir)
{
    struct stat st;
    return !lstat(p, &st) && (dir ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}

static int mkdirs(const char *p)
{
    char *s = copystr(p), * q;
    int ok = 1;
    for (q = s + (*s == '/'); * q; q++) if (*q == '/') {
        *q = 0;
        if (*s && mkdir(s, 0700) && errno != EEXIST) ok = 0;
        *q = '/';
    }
    if (mkdir(s, 0700) && errno != EEXIST) ok = 0;
    free(s);
    return ok;
}

/* Address book index and filtering. */
static void clear_index(void)
{
    int i;
    for (i = 0; i < count; i++) {
        free(entries[i].path);
        free(entries[i].name);
        free(entries[i].search);
    }
    for (i = 0; i < nb; i++) {
        free(books[i].path);
        free(books[i].name);
    }
    free(entries);
    free(books);
    free(matches);
    entries = NULL;
    books = NULL;
    matches = NULL;
    count = nb = nmatch = skipped = scanerrors = 0;
    card_free( &preview);
    preview_index = - 1;
}

static int bookcmp(const void *a, const void *b)
{
    return strcasecmp(((const Book *) a)->name, ((const Book *) b)->name);
}

static int entrycmp(const void *a, const void *b)
{
    const Entry *x = a, * y = b;
    int n = strcasecmp(x->name, y->name);
    return n ? n : strcmp(x->path, y->path);
}

static void addbook(const char *p, const char *name)
{
    books = grow(books, (nb + 1) * sizeof * books);
    books[nb].path = copystr(p);
    books[nb++].name = copystr(name);
}

static int vcf(const char *s)
{
    size_t n = strlen(s);
    return n > 4 && !strcasecmp(s + n - 4, ".vcf");
}

static void scanbook(int b)
{
    DIR * d;
    struct dirent * e;
    char *p, * s, * t;
    Card c;
    Buf words;
    int i;
    Entry *en;
    d = opendir(books[b].path);
    if (!d) {
        scanerrors++;
        return;
    } while ((e = readdir(d))) {
        if (!vcf(e->d_name) || e->d_name[0] == '.') continue;
        p = join(books[b].path, e->d_name);
        if (!isfile(p, 0)) {
            free(p);
            continue;
        }
        s = readfile(p);
        if (!s || !card_parse( &c, s)) {
            free(s);
            free(p);
            skipped++;
            continue;
        }
        free(s);
        memset( &words, 0, sizeof words);
        entries = grow(entries, (count + 1) * sizeof * entries);
        en = entries + count++;
        en->path = p;
        en->book = b;
        en->name = card_display_name( &c);
        if (! * en->name) {
            free(en->name);
            en->name = copystr("(Unnamed contact)");
        }
        for (i = 0; i < c.n; i++) if (card_editable(c.p + i)) {
            t = card_display_value(c.p[i].name, c.p[i].value, 0);
            str( &words, t);
            str( &words, "\n");
            free(t);
        }
        en->search = words.s ? words.s : copystr("");
        card_free( &c);
    }
    closedir(d);
}

static Entry *selected(void)
{
    return sel >= 0 && sel < nmatch ? entries + matches[sel] : NULL;
}

static void rebuild(const char *keep)
{
    int i;
    free(matches);
    matches = grow(NULL, count * sizeof * matches);
    nmatch = sel = top = detail = 0;
    for (i = 0; i < count; i++) if ((filter < 0 || filter == entries[i].book) && (! * query || strcasestr(entries[i].name, query) || strcasestr(entries[i].search, query))) {
        if (keep && !strcmp(keep, entries[i].path)) sel = nmatch;
        matches[nmatch++] = i;
    }
    card_free( &preview);
    preview_index = - 1;
}

static void scan(const char *keep)
{
    DIR * d;
    struct dirent * e;
    char *p, * s, * oldbook = NULL;
    int direct = 0, i;
    if (filter >= 0 && filter < nb) oldbook = copystr(books[filter].path);
    s = keep ? copystr(keep) : NULL;
    clear_index();
    filter = - 1;
    d = opendir(root);
    if (d) {
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            p = join(root, e->d_name);
            if (isfile(p, 1)) {
                char *f = join(p, "displayname"), * name = readfile(f);
                free(f);
                if (name) {
                    name[strcspn(name, "\r\n")] = 0;
                }
                addbook(p, name && * name ? name : e->d_name);
                free(name);
            } else if (vcf(e->d_name) && isfile(p, 0)) direct = 1;
            free(p);
        }
        closedir(d);
    } else scanerrors++;
    if (direct || !nb) addbook(root, "Personal");
    qsort(books, nb, sizeof * books, bookcmp);
    for (i = 0; i < nb; i++) {
        if (oldbook && !strcmp(books[i].path, oldbook)) filter = i;
        scanbook(i);
    }
    free(oldbook);
    if (count) qsort(entries, count, sizeof * entries, entrycmp);
    rebuild(s);
    free(s);
    if (skipped || scanerrors) {
        char b[128];
        snprintf(b, sizeof b, "%d unreadable/unsupported cards; %d unreadable books", skipped, scanerrors);
        msg(b);
    }
}

static int readcard(Entry *e, Card *c)
{
    char *s;
    int ok;
    if (!e) return 0;
    s = readfile(e->path);
    if (!s) return 0;
    ok = card_parse(c, s);
    free(s);
    return ok;
}

static void dimensions(void)
{
    struct winsize ws;
    if (!ioctl(1, TIOCGWINSZ, &ws)) {
        if (ws.ws_row) rows = ws.ws_row;
        if (ws.ws_col) cols = ws.ws_col;
    }
}

static const char *label(const char *n)
{
    static const char *names[] =  { "FN", "N", "NICKNAME", "TEL", "EMAIL", "ADR", "ORG", "TITLE", "ROLE", "BDAY", "ANNIVERSARY", "URL", "NOTE", "CATEGORIES", "IMPP", "PHOTO" };
    static const char *labels[] =  { "Name", "Structured name", "Nickname", "Phone", "Email", "Address", "Organisation", "Job title", "Role", "Birthday", "Anniversary", "Website", "Notes", "Categories", "IM", "Photo" };
    unsigned i;
    for (i = 0; i < sizeof names / sizeof * names; i++) if (!strcasecmp(n, names[i])) return labels[i];
    return n;
}

static int shown(const Property *p)
{
    return strcasecmp(p->name, "BEGIN") && strcasecmp(p->name, "END") && strcasecmp(p->name, "VERSION") && strcasecmp(p->name, "UID") && strcasecmp(p->name, "REV");
}

static void append_types(Buf *b, const char *head)
{
    const char *p = head, * q, * e;
    int quoted = 0, first = 1;
    static const char *types[] =  { "CELL", "HOME", "WORK", "PREF", "VOICE", "FAX", "INTERNET", "OTHER" };
    static const char *names[] =  { "Mobile", "Home", "Work", "Preferred", "Voice", "Fax", "Internet", "Other" };
    unsigned i;
    size_t len;
    while (*p) {
        if (*p == '"') quoted = !quoted;
        if (!quoted && * p == ';' && !strncasecmp(p + 1, "TYPE=", 5)) {
            q = p + 6;
            if (*q == '"') q++;
            while (*q && * q != ';' && * q != '"') {
                e = q + strcspn(q, ",;\"");
                len = e - q;
                if (len) {
                    str(b, first ? " (" : ", ");
                    first = 0;
                    for (i = 0; i < sizeof types / sizeof * types; i++) if (strlen(types[i]) == len && !strncasecmp(q, types[i], len)) break;
                    if (i < sizeof types / sizeof * types) str(b, names[i]);
                    else add(b, q, len);
                }
                q = e;
                if (*q == ',') q++;
                else break;
            }
        }
        p++;
    }
    if (!first) str(b, ")");
}

static char *propdisplay(const Property *p, int multiline)
{
    Buf b =  { 0 };
    char *v;
    str( &b, label(p->name));
    if (card_editable(p)) append_types( &b, p->head);
    str( &b, ":");
    if (!card_editable(p)) str( &b, " [preserved]");
    else {
        v = card_display_value(p->name, p->value, multiline);
        if (*v) {
            str( &b, multiline && !strcasecmp(p->name, "ADR") ? "\n" : " ");
            str( &b, v);
        }
        free(v);
    }
    return b.s;
}
/* Format for display only. Empty structured fields are suppressed in the
* preview, but remain accessible in the editor. Wrap at word boundaries and
* respect the terminal's actual character widths. */

static size_t wrap(const char *p, int width)
{
    size_t n = strcspn(p, "\n"), used = 0, space = 0;
    int cells, k, total = 0;
    while (used < n) {
        k = glyph(p + used, n - used, &cells);
        if (k < 0) k = - k;
        if (total + cells > width) break;
        if (p[used] == ' ') space = used;
        used += k;
        total += cells;
    }
    if (used < n && space > 0) return space;
    return used ? used : (n ? 1 : 0);
}
/* Order the preview by semantic groups, not the server's property order.
* The underlying card and its editable property order are untouched. */
enum {
    DETAIL_IDENTITY, DETAIL_ORG, DETAIL_ADDRESS, DETAIL_PHONE, DETAIL_EMAIL, DETAIL_ONLINE, DETAIL_NOTES, DETAIL_OTHER, DETAIL_GROUPS
};

/* Contact preview and semantic grouping. */
static int detail_group(const Property *p)
{
    const char *n = p->name;
    if (!card_editable(p)) return DETAIL_OTHER;
    if (!strcasecmp(n, "FN") || !strcasecmp(n, "N") || !strcasecmp(n, "NICKNAME") || !strcasecmp(n, "BDAY") || !strcasecmp(n, "ANNIVERSARY")) return DETAIL_IDENTITY;
    if (!strcasecmp(n, "ORG") || !strcasecmp(n, "TITLE") || !strcasecmp(n, "ROLE")) return DETAIL_ORG;
    if (!strcasecmp(n, "ADR")) return DETAIL_ADDRESS;
    if (!strcasecmp(n, "TEL")) return DETAIL_PHONE;
    if (!strcasecmp(n, "EMAIL")) return DETAIL_EMAIL;
    if (!strcasecmp(n, "URL") || !strcasecmp(n, "IMPP")) return DETAIL_ONLINE;
    if (!strcasecmp(n, "NOTE") || !strcasecmp(n, "CATEGORIES")) return DETAIL_NOTES;
    return DETAIL_OTHER;
}

static void details(Card *c, int x, int w, int h)
{
    int i, g, r = 0, k = 0, indent, previous = - 1, * groups;
    char *d, * p, * e, * v;
    size_t len;
    groups = grow(NULL, c->n * sizeof * groups);
    for (i = 0; i < c->n; i++) groups[i] = shown(c->p + i) ? detail_group(c->p + i) : - 1;
    /* Keep all rows of an address together and add a single blank row
    * between populated groups (and separate multiple postal addresses).
    * Blank rows count towards the logical scroll position, but are
    * already cleared by draw(), so require no terminal output. */
    for (g = 0; g < DETAIL_GROUPS && r < h; g++) {
        for (i = 0; i < c->n && r < h; i++) {
            if (groups[i] != g) continue;
            if (card_editable(c->p + i)) {
                v = card_display_value(c->p[i].name, c->p[i].value, 0);
                if (! * v || strspn(v, " \t\r\n") == strlen(v)) {
                    free(v);
                    continue;
                }
                /* FN already presents this same name. */
                if (!strcasecmp(c->p[i].name, "N")) {
                    char *fn = card_text(card_get(c, "FN"));
                    int same = !strcmp(fn, v);
                    free(fn);
                    if (same) {
                        free(v);
                        continue;
                    }
                }
                free(v);
            }
            if (previous >= 0 && (previous != g || g == DETAIL_ADDRESS)) {
                if (k >= detail) r++;
                k++;
                if (r >= h) break;
            }
            previous = g;
            d = propdisplay(c->p + i, 1);
            p = d;
            indent = 3;
            do {
                len = wrap(p, w - 1 - indent);
                e = copyn(p, len);
                if (k >= detail && r < h) {
                    if (p == d)
                        line(5 + r, x + 1, 1, C_NORMAL,
                             appearance_pip(1, wcwidth((wchar_t)0x2022) == 1));
                    line(5 + r, x + indent, w - indent, C_NORMAL, e);
                    r++;
                }
                free(e);
                k++;
                p += len;
                while (*p == ' ') p++;
                if (*p == '\n') {
                    p++;
                    if (!strcasecmp(c->p[i].name, "ADR")) indent = 5;
                }
            } while (*p && r < h);
            free(d);
        }
    }
    free(groups);
    /* A contact that fits entirely should not scroll into empty space.
    * When the last page is reached, clamp rather than wrapping to the top. */
    if (r < h && detail > 0 && detail > (k > h ? k - h : 0)) {
        detail = k > h ? k - h : 0;
        for (i = 0; i < h; i++) line(5 + i, x, w, C_NORMAL, "");
        details(c, x, w, h);
    }
}

static int pane(void)
{
    return cols * 38 / 100;
}

static void filterbar(void)
{
    int width = cols - 22;
    const char *caption = * query ? " Filter ON: " : " Filter:    ";
    if (!filter_focus) queryleft = 0;
    if (querypos < queryleft) queryleft = querypos;
    while (filter_focus && queryleft < querypos && cellwidth(query + queryleft, querypos - queryleft) >= width) {
        queryleft++;
        while (queryleft < querypos && ((unsigned char) query[queryleft] & 0xc0) == 0x80) queryleft++;
    }
    line(3, 1, cols, C_BAR, "");
    line(3, 1, 12, * query ? C_DIALOG_HIGHLIGHT : C_BAR, caption);
    line(3, 13, width, filter_focus ? C_DIALOG_SEL : C_NORMAL, * query ? query + queryleft : filter_focus ? "" : "(Ctrl-F to filter)");
    line(3, cols - 9, 10, * query ? C_BUTTON_SEL : C_BUTTON, "[ Clear ]");
    if (filter_focus) printf("\033[3;%dH\033[?25h", 13 + cellwidth(query + queryleft, querypos - queryleft));
    else fputs("\033[?25l", stdout);
}

static void draw(void)
{
    int i, j, w, h;
    char buf[4096];
    Entry *e = selected();
    dimensions();
    if (rows < 12 || cols < 44) {
        fputs("\033[?25l\033[2J\033[HTerminal too small (44x12)", stdout);
        fflush(stdout);
        return;
    }
    w = pane();
    h = rows - 6;
    if (sel < top) top = sel;
    if (sel >= top + h) top = sel - h + 1;
    if (preview_index != (e ? matches[sel] : - 1)) {
        card_free( &preview);
        preview_index = e ? matches[sel] : - 1;
        detail = 0;
        if (e && !readcard(e, &preview)) msg("Contact no longer readable; reload the address book.");
    }
    if (pick_email_mode) {
        line(1, 1, cols, C_BAR, " Oddperson - Select email contact");
        line(2, 1, cols, C_MENU, " Choose a contact and email address");
        line(2, cols - 10, 10, C_BUTTON, "[ Cancel ]");
    } else {
        line(1, 1, cols, C_BAR, " Oddperson 0.1pl7");
        line(1, 2, 16, C_APP_NAME, "Oddperson 0.1pl7");
        line(2, 1, cols, C_MENU, " File   Edit   View   Options   Help");
        for (i = 0; i < 5; i++) {
            static const int x[] =  { 2, 9, 16, 23, 33 };
            char s[2];
            s[0] = "FEVOH"[i];
            s[1] = 0;
            line(2, x[i], 1, C_PULL_HOT, s);
        }
    }
    snprintf(buf, sizeof buf, " %s (%d/%d)", filter < 0 ? "All contacts" : books[filter].name, nmatch, count);
    line(4, 1, w, C_BAR, buf);
    art_role(4, w + 1, 'x', 1, C_BAR);
    if (e) snprintf(buf, sizeof buf, " %s [%s]", e->name, books[e->book].name);
    else strcpy(buf, " No contact selected");
    line(4, w + 2, cols - w - 1, C_BUTTON_SEL, buf);
    for (i = 0; i < h; i++) {
        j = top + i;
        line(5 + i, 1, 1, j == sel && j < nmatch ? C_SELECT : C_NORMAL, " ");
        line(5 + i, 2, w - 1, j == sel && j < nmatch ? C_SELECT : C_NORMAL, j < nmatch ? entries[matches[j]].name : "");
        art_role(5 + i, w + 1, 'x', 1, C_NORMAL);
        line(5 + i, w + 2, cols - w - 1, C_NORMAL, "");
    }
    if (e) details( &preview, w + 2, cols - w - 1, h);
    if (pick_email_mode) {
        line(rows - 1, 1, cols, C_BAR, filter_focus ?
             " Type to filter  Enter Select  Down List  Esc Cancel" :
             " Enter Select  Ctrl-F Filter  Ctrl-G Clear  B Books  Esc Cancel");
    } else line(rows - 1, 1, cols, C_BAR, filter_focus ? " Type to filter  Enter/Esc Done  Ctrl-U Clear" : " Ctrl-N New  Enter Edit  Ctrl-F Filter  Ctrl-G Clear  B Books  Alt-Q Quit");
    snprintf(buf, sizeof buf, pick_email_mode ? " %d contacts | Enter selects email | Esc cancels" : " %d contacts | F1 Help  F10 Menu  Ctrl-R Reload", nmatch);
    line(rows, 1, cols, * suite_status_text( &status, NULL) ? C_BAR : C_NORMAL, * suite_status_text( &status, NULL) ? suite_status_text( &status, NULL) : buf);
    filterbar();
    fflush(stdout);
}
/* Live filter edits the query without opening a modal. */

/* Live filter and text entry. */
static void filterkey(int k)
{
    size_t n = strlen(query), a, b, i;
    int changed = 0;
    OfficeClip clip;
    Buf text =  { 0 }, rich =  { 0 };
    char id[64];
    if (k == K_ESC || k == 13 || k == 10 || k == 9 || k == K_UP || k == K_DOWN) {
        filter_focus = 0;
        return;
    }
    if (k == K_LEFT && querypos) {
        do {
            querypos--;
        } while (querypos && ((unsigned char) query[querypos] & 0xc0) == 0x80);
    } else if (k == K_RIGHT && querypos < n) {
        do {
            querypos++;
        } while (querypos < n && ((unsigned char) query[querypos] & 0xc0) == 0x80);
    } else if (k == K_HOME) querypos = 0;
    else if (k == K_END) querypos = n;
    else if (k == CTRL('U') || k == CTRL('G')) {
        query[0] = 0;
        querypos = queryleft = 0;
        changed = 1;
    } else if ((k == 127 || k == 8) && querypos) {
        a = querypos - 1;
        while (a && ((unsigned char) query[a] & 0xc0) == 0x80) a--;
        memmove(query + a, query + querypos, n - querypos + 1);
        querypos = a;
        changed = 1;
    } else if (k == K_DEL && querypos < n) {
        b = querypos + 1;
        while (b < n && ((unsigned char) query[b] & 0xc0) == 0x80) b++;
        memmove(query + querypos, query + b, n - b + 1);
        changed = 1;
    } else if (k == CTRL('C') || k == CTRL('X')) {
        text.s = query;
        text.n = n;
        text.cap = sizeof query;
        if (officeclip_put(OFFCLIP_TEXT, &text, &rich, id) && k == CTRL('X')) {
            query[0] = 0;
            querypos = queryleft = 0;
            changed = 1;
        }
    } else if (k == CTRL('V')) {
        if (officeclip_get( &clip)) {
            if (clip.text.n < sizeof query - n) {
                memmove(query + querypos + clip.text.n, query + querypos, n - querypos + 1);
                for (i = 0; i < clip.text.n; i++) {
                    unsigned char ch = clip.text.s[i];
                    query[querypos + i] = ch < 32 || ch == 127 ? ' ' : ch;
                }
                querypos += clip.text.n;
                changed = 1;
            }
            officeclip_free( &clip);
        }
    } else if (k >= 32 && k < 256 && k != 127 && n + 1 < sizeof query) {
        memmove(query + querypos + 1, query + querypos, n - querypos + 1);
        query[querypos++] = (char) k;
        changed = 1;
    }
    if (changed) rebuild(NULL);
}
/* Single-line input, with cursor movement and suite clipboard. */

static int prompt(const char *title, char *s, size_t cap)
{
    size_t n = strlen(s), pos = n, left = 0, a, b, i;
    int k, w, x, y, field;
    DialogPaint paint =  { 0 };
    OfficeClip clip;
    Buf text =  { 0 }, rich =  { 0 };
    char id[64];
    for (;;) {
        dimensions();
        w = cols > 78 ? 78 : cols - 2;
        x = (cols - w) / 2 + 1;
        y = rows / 2 - 3;
        field = w - 4;
        if (w < 32 || rows < 10) return 0;
        if (dialog_full( &paint, w, 7, x, y, 0)) {
            if (paint.valid) draw();
            box(y, x, w, 7, title);
            separator(y + 4, x, w);
            line(y + 5, x + 2, field, C_DIALOG, "Enter OK  Esc Cancel  Ctrl-U Clear");
            dialog_remember( &paint, w, 7, x, y, 0, 0, 0);
        }
        if (pos < left) left = pos;
        while (left < pos && cellwidth(s + left, pos - left) >= field) {
            left++;
            while (left < pos && ((unsigned char) s[left] & 0xc0) == 0x80) left++;
        }
        line(y + 2, x + 2, field, C_DIALOG_HIGHLIGHT, s + left);
        printf("\033[%d;%dH\033[?25h", y + 2, x + 2 + cellwidth(s + left, pos - left));
        fflush(stdout);
        k = key();
        fputs("\033[?25l", stdout);
        if (k == K_ESC || k == K_EOF) return 0;
        if (k == 13 || k == 10) return 1;
        if (k == K_LEFT && pos) {
            do {
                pos--;
            } while (pos && ((unsigned char) s[pos] & 0xc0) == 0x80);
        } else if (k == K_RIGHT && pos < n) {
            do {
                pos++;
            } while (pos < n && ((unsigned char) s[pos] & 0xc0) == 0x80);
        } else if (k == K_HOME) pos = 0;
        else if (k == K_END) pos = n;
        else if (k == CTRL('U')) {
            s[0] = 0;
            pos = n = left = 0;
        } else if ((k == 127 || k == 8) && pos) {
            a = pos - 1;
            while (a && ((unsigned char) s[a] & 0xc0) == 0x80) a--;
            memmove(s + a, s + pos, n - pos + 1);
            n -= pos - a;
            pos = a;
        } else if (k == K_DEL && pos < n) {
            b = pos + 1;
            while (b < n && ((unsigned char) s[b] & 0xc0) == 0x80) b++;
            memmove(s + pos, s + b, n - b + 1);
            n -= b - pos;
        } else if (k == CTRL('C') || k == CTRL('X')) {
            text.s = s;
            text.n = n;
            text.cap = cap;
            if (officeclip_put(OFFCLIP_TEXT, &text, &rich, id) && k == CTRL('X')) {
                s[0] = 0;
                pos = n = left = 0;
            }
        } else if (k == CTRL('V')) {
            if (officeclip_get( &clip)) {
                if (clip.text.n < cap - n) {
                    memmove(s + pos + clip.text.n, s + pos, n - pos + 1);
                    for (i = 0; i < clip.text.n; i++) {
                        unsigned char ch = clip.text.s[i];
                        s[pos + i] = ch < 32 || ch == 127 ? ' ' : ch;
                    }
                    pos += clip.text.n;
                    n += clip.text.n;
                }
                officeclip_free( &clip);
            }
        } else if (k >= 32 && k < 256 && k != 127 && n + 1 < cap) {
            memmove(s + pos + 1, s + pos, n - pos + 1);
            s[pos++] = (char) k;
            n++;
        }
    }
}
/* Choose lists keep the box in place. A scroll paints only the viewport;
* a selection move paints two rows. Optional final two entries are actions. */

/* Reusable list selectors. */
static int choose_ex(const char *title, const char *const * items, int n, int at, int actions)
{
    int i, k, w, h, x, y, t = 0, limit = n - actions, room, full, idx, save_x, cancel_x;
    DialogPaint paint =  { 0 };
    if (n <= 0) return - 1;
    for (;;) {
        dimensions();
        w = cols > 78 ? 70 : cols - 8;
        h = rows - 6;
        if (h > limit + (actions ? 5 : 4)) h = limit + (actions ? 5 : 4);
        if (w < 32 || h < (actions ? 6 : 5)) return - 1;
        x = (cols - w) / 2 + 1;
        y = (rows - h) / 2 + 1;
        room = h - (actions ? 5 : 4);
        if (at < limit) {
            if (at < t) t = at;
            if (at >= t + room) t = at - room + 1;
        }
        if (t > limit - room) t = limit > room ? limit - room : 0;
        full = dialog_full( &paint, w, h, x, y, n);
        if (full) {
            draw();
            box(y, x, w, h, title);
            if (actions) separator(y + h - 4, x, w);
            else separator(y + h - 3, x, w);
        }
        for (i = 0; i < room; i++) {
            idx = t + i;
            if (dialog_row_dirty( &paint, full, t, idx, at)) dialog_row(y + 1 + i, x + 2, w - 4, idx == at && idx < limit, idx < limit ? items[idx] : "");
        }
        save_x = x + (w - 19) / 2;
        cancel_x = save_x + 9;
        if (actions && (full || ((at >= limit || paint.at >= limit) && at != paint.at))) {
            line(y + h - 3, save_x, 8, at == limit ? C_BUTTON_SEL : C_BUTTON, items[limit]);
            line(y + h - 3, cancel_x, 10, at == limit + 1 ? C_BUTTON_SEL : C_BUTTON, items[limit + 1]);
        }
        if (full) line(y + h - 2, x + 2, w - 4, C_DIALOG, "Enter Select   Esc Cancel");
        dialog_remember( &paint, w, h, x, y, n, t, at);
        fflush(stdout);
        k = key();
        if (k == K_ESC || k == K_EOF) return - 1;
        if (k == K_UP || k == K_BTAB) at = (at + n - 1) % n;
        if (k == K_DOWN || k == 9) at = (at + 1) % n;
        if (actions && at >= limit && (k == K_LEFT || k == K_RIGHT)) at = at == limit ? limit + 1 : limit;
        if (k == K_HOME) at = 0;
        if (k == K_END) at = n - 1;
        if (k == K_PGUP) {
            at -= room;
            if (at < 0) at = 0;
        }
        if (k == K_PGDN) {
            at += room;
            if (at >= n) at = n - 1;
        }
        if (k == K_MOUSE) {
            if (mb & 64) {
                at = (mb & 1) ? (at + 1) % n : (at + n - 1) % n;
            } else if (!(mb & 32) && mx > x && mx < x + w - 1) {
                if (my > y && my <= y + room && t + my - y - 1 < limit) {
                    at = t + my - y - 1;
                    k = 13;
                } else if (actions && my == y + h - 3) {
                    if (mx >= save_x && mx < save_x + 8) {
                        at = limit;
                        k = 13;
                    } else if (mx >= cancel_x && mx < cancel_x + 10) {
                        at = limit + 1;
                        k = 13;
                    }
                }
            }
        }
        if (k == 13 || k == 10) return at;
    }
}

static int choose(const char *title, const char *const * items, int n, int at)
{
    return choose_ex(title, items, n, at, 0);
}

static int bookpicker(int all, int initial)
{
    const char * * names;
    int i, k;
    names = grow(NULL, (nb + all) * sizeof * names);
    if (all) names[0] = "All address books";
    for (i = 0; i < nb; i++) names[i + all] = books[i].name;
    k = choose(all ? "Address books" : "Destination address book", names, nb + all, initial + all < 0 ? 0 : initial + all);
    free(names);
    return k < 0 ? - 2 : k - all;
}

static int destbook(void)
{
    Entry *e = selected();
    if (nb == 1) return 0;
    if (nb < 1) return - 1;
    return bookpicker(0, filter >= 0 ? filter : e ? e->book : 0);
}

/* Structured property editing. */
static const char *partlabel(const char *name, int index, char *buf, size_t cap)
{
    static const char *names[] =  { "Family name", "Given name", "Additional names", "Prefix", "Suffix" };
    static const char *addresses[] =  { "PO box", "Extended address", "Street", "City", "Province / state", "Postal code", "Country" };
    if (!strcasecmp(name, "N") && index < 5) return names[index];
    if (!strcasecmp(name, "ADR") && index < 7) return addresses[index];
    if (!strcasecmp(name, "ORG")) {
        if (!index) return "Organisation";
        if (index == 1) return "Department";
        snprintf(buf, cap, "Division %d", index - 1);
    } else snprintf(buf, cap, "Additional component %d", index + 1);
    return buf;
}
/* Component editing is staged independently of the parent contact dialog.
* Unmodified escaped components (including comma lists) stay exactly as-is. */

static int structured_prompt(const char *name, char * * value)
{
    CardParts parts;
    char * * items, * decoded, * escaped, * out;
    char field[80], title[80], temp[16384];
    int min = card_structured(name), org = !strcasecmp(name, "ORG"), i, k, n, at = 0, changed = 0, ok = 0;
    if (!min || strlen(*value) >= sizeof temp) return 0;
    card_parts( &parts, * value, org ? 2 : min);
    snprintf(title, sizeof title, "Edit %s", label(name));
    for (;;) {
        n = parts.n + org + 2;
        items = grow(NULL, n * sizeof * items);
        for (i = 0; i < parts.n; i++) {
            Buf b =  { 0 };
            str( &b, partlabel(name, i, field, sizeof field));
            str( &b, ": ");
            decoded = card_text(parts.v[i]);
            str( &b, decoded);
            free(decoded);
            items[i] = b.s;
        }
        if (org) items[parts.n] = copystr("+ Add division");
        items[n - 2] = copystr("[ Save ]");
        items[n - 1] = copystr("[ Cancel ]");
        k = choose_ex(title, (const char *const *) items, n, at, 2);
        for (i = 0; i < n; i++) free(items[i]);
        free(items);
        if (k < 0 || k == n - 1) break;
        if (k == n - 2) {
            if (changed) {
                out = card_parts_join( &parts);
                free(*value);
                *value = out;
            }
            ok = 1;
            break;
        }
        at = k;
        if (org && k == parts.n) {
            parts.v = grow(parts.v, (parts.n + 1) * sizeof * parts.v);
            parts.v[parts.n++] = copystr("");
            continue;
        }
        decoded = card_text(parts.v[k]);
        if (strlen(decoded) < sizeof temp) {
            strcpy(temp, decoded);
            if (prompt(partlabel(name, k, field, sizeof field), temp, sizeof temp) && strcmp(temp, decoded)) {
                escaped = card_escape(temp);
                free(parts.v[k]);
                parts.v[k] = escaped;
                changed = 1;
            }
        }
        free(decoded);
    }
    card_parts_free( &parts);
    return ok;
}

static int editvalue(const char *name, const char *title, char * * value)
{
    char temp[16384];
    if (card_structured(name)) return structured_prompt(name, value);
    if (strlen(*value) >= sizeof temp) {
        confirm_detail("Field too long to edit safely.", NULL, NULL);
        return 0;
    }
    strcpy(temp, * value);
    if (!prompt(title, temp, sizeof temp)) return 0;
    free(*value);
    *value = copystr(temp);
    return 1;
}

static int addfield(Card *c)
{
    static const char *heads[] =  { "FN", "N", "NICKNAME", "TEL;TYPE=CELL", "TEL;TYPE=HOME", "TEL;TYPE=WORK", "TEL", "EMAIL;TYPE=HOME", "EMAIL;TYPE=WORK", "EMAIL", "ADR;TYPE=HOME", "ADR;TYPE=WORK", "ORG", "TITLE", "ROLE", "BDAY", "URL", "NOTE", "CATEGORIES", "IMPP" };
    static const char *names[] =  { "Name (display)", "Structured name", "Nickname", "Phone - mobile", "Phone - home", "Phone - work", "Phone - other", "Email - home", "Email - work", "Email - other", "Address - home", "Address - work", "Organisation", "Job title", "Role", "Birthday (YYYY-MM-DD)", "Website", "Notes", "Categories", "IM address" };
    char *value;
    const char *name;
    int i, k, ok, changed = 0;
    k = choose("Add contact field", names, sizeof heads / sizeof * heads, 0);
    if (k < 0) return 0;
    /* FN and N are singleton fields in vCard 3.0. */
    if (k < 2) for (i = 0; i < c->n; i++) if (!strcasecmp(c->p[i].name, heads[k])) {
        if (!card_editable(c->p + i)) return 0;
        value = copystr(c->p[i].value);
        if (editvalue(heads[k], names[k], &value) && strcmp(value, c->p[i].value)) {
            card_set(c->p + i, value);
            changed = 1;
        }
        free(value);
        return changed;
    }
    name = k == 10 || k == 11 ? "ADR" : heads[k];
    value = copystr(k == 10 || k == 11 ? ";;;;;;" : k == 1 ? ";;;;" : "");
    ok = editvalue(name, names[k], &value);
    if (ok) card_add(c, heads[k], value);
    free(value);
    return ok;
}

/* Explicit rather than automatic: a user's custom formatted name may
 * intentionally differ from its structured components. */
static int regenerate_name(Card *c)
{
    Property *fn = NULL;
    char *name, *escaped, *old;
    int i, result = 0;
    for (i = 0; i < c->n; i++) {
        if (!strcasecmp(c->p[i].name, "FN")) {
            fn = c->p + i;
            if (!card_editable(fn)) {
                confirm_detail("Encoded display name cannot be edited.", NULL, NULL);
                return 0;
            }
            break;
        }
    }
    name = card_regenerated_name(c);
    if (!*name) {
        confirm_detail("No name or organisation to use.", NULL, NULL);
        free(name);
        return 0;
    }
    escaped = card_escape(name);
    if (!fn || strcmp(fn->value, escaped)) {
        old = fn ? card_text(fn->value) : copystr("(No display name)");
        if (confirm_detail("Regenerate display name?", old, name)) {
            if (fn) card_set(fn, escaped);
            else card_add(c, "FN", escaped);
            result = 1;
        }
        free(old);
    } else confirm_detail("Display name is already up to date.", NULL, NULL);
    free(escaped);
    free(name);
    return result;
}

/* Contact editor and transactions. */
static int editcard(Card *c, const char *title)
{
    int i, j, k, at = 0, t = 0, h, w, x, y, n, * fields = NULL, changed = 0, result = 0, room, full;
    int add_x, save_x, cancel_x, add_w;
    const char *add_label;
    DialogPaint paint =  { 0 };
    char *s, * value, head[256];
    for (;;) {
        dimensions();
        if (rows < 12 || cols < 44) break;
        fields = grow(fields, c->n * sizeof * fields);
        n = 0;
        for (i = 0; i < c->n; i++) if (shown(c->p + i)) fields[n++] = i;
        w = cols - 8;
        if (w > 76) w = 76;
        h = rows - 6;
        if (h > n + 6) h = n + 6;
        if (h > 23) h = 23;
        if (h < 8) h = 8;
        x = (cols - w) / 2 + 1;
        y = (rows - h) / 2 + 1;
        room = h - 5;
        if (at >= n + 3) at = n + 2;
        if (at < n) {
            if (at < t) t = at;
            if (at >= t + room) t = at - room + 1;
        }
        if (t > n - room) t = n > room ? n - room : 0;
        full = dialog_full( &paint, w, h, x, y, n);
        if (full) {
            draw();
            box(y, x, w, h, title);
            separator(y + h - 4, x, w);
        }
        for (i = 0; i < room; i++) {
            j = i + t;
            if (dialog_row_dirty( &paint, full, t, j, at)) {
                s = j < n ? propdisplay(c->p + fields[j], 0) : copystr("");
                dialog_row(y + 1 + i, x + 2, w - 4, j < n && j == at, s);
                free(s);
            }
        }
        add_label = w >= 42 ? "[ Add field ]" : "[ Add ]";
        add_w = (int) strlen(add_label);
        add_x = x + 2;
        cancel_x = x + w - 12;
        save_x = cancel_x - 9;
        if (full || ((at >= n || paint.at >= n) && at != paint.at)) {
            line(y + h - 3, add_x, add_w, at == n ? C_BUTTON_SEL : C_BUTTON, add_label);
            line(y + h - 3, save_x, 8, at == n + 1 ? C_BUTTON_SEL : C_BUTTON, "[ Save ]");
            line(y + h - 3, cancel_x, 10, at == n + 2 ? C_BUTTON_SEL : C_BUTTON, "[ Cancel ]");
        }
        if (full) line(y + h - 2, x + 2, w - 4, C_DIALOG, w >= 64 ? "Enter Edit  A Add  R Name  Del Remove  Ctrl-S Save  Esc Cancel" : "R Name  Ctrl-S Save    Esc Cancel");
        dialog_remember( &paint, w, h, x, y, n, t, at);
        fflush(stdout);
        k = key();
        if (k == K_EOF) break;
        if (k == K_ESC) {
            if (!changed || confirm("Discard contact changes?")) break;
            paint.valid = 0;
            continue;
        }
        if (k == K_UP || k == K_BTAB) at = (at + n + 2) % (n + 3);
        if (k == K_DOWN || k == 9) at = (at + 1) % (n + 3);
        if (k == K_HOME) at = 0;
        if (k == K_END) at = n + 2;
        if (at >= n && k == K_LEFT) at = n + (at - n + 2) % 3;
        if (at >= n && k == K_RIGHT) at = n + (at - n + 1) % 3;
        if (k == K_PGUP) {
            at -= room;
            if (at < 0) at = 0;
        }
        if (k == K_PGDN) {
            at += room;
            if (at > n + 2) at = n + 2;
        }
        if (k == K_MOUSE) {
            if (mb & 64) at = (mb & 1) ? (at + 1) % (n + 3) : (at + n + 2) % (n + 3);
            else if (!(mb & 32) && mx > x && mx < x + w - 1) {
                if (my > y && my <= y + room && t + my - y - 1 < n) {
                    at = t + my - y - 1;
                    k = 13;
                } else if (my == y + h - 3) {
                    if (mx >= add_x && mx < add_x + add_w) {
                        at = n;
                        k = 13;
                    } else if (mx >= save_x && mx < save_x + 8) {
                        at = n + 1;
                        k = 13;
                    } else if (mx >= cancel_x && mx < cancel_x + 10) {
                        at = n + 2;
                        k = 13;
                    }
                }
            }
        }
        if (k == 'r' || k == 'R') {
            if (regenerate_name(c)) changed = 1;
            paint.valid = 0;
            continue;
        }
        if (k == 'a' || k == ALT('a') || k == 0x110200 || (k == 13 && at == n)) {
            if (addfield(c)) changed = 1;
            paint.valid = 0;
            continue;
        }
        if (k == K_DEL && at < n) {
            Property *p = c->p + fields[at];
            if (card_editable(p) && strcasecmp(p->name, "FN") && strcasecmp(p->name, "N")) {
                if (confirm("Remove this field?")) {
                    card_remove(c, fields[at]);
                    changed = 1;
                }
                paint.valid = 0;
            }
            continue;
        }
        if (k == CTRL('S') || (k == 13 && at == n + 1)) {
            if (!card_valid(c)) {
                confirm_detail("Name fields and a name, organisation or contact detail required.", NULL, NULL);
                paint.valid = 0;
                continue;
            }
            /* New contacts get a formatted name even when only ORG/N was
            * entered. Do not rewrite blank FN in Google's existing cards. */
            if (!c->original && ! * card_get(c, "FN")) {
                value = card_display_name(c);
                s = card_escape(value);
                free(value);
                for (j = 0; j < c->n; j++) if (!strcasecmp(c->p[j].name, "FN")) {
                    card_set(c->p + j, s);
                    break;
                }
                free(s);
            }
            result = 1;
            break;
        }
        if (k == 13 && at == n + 2) {
            if (!changed || confirm("Discard contact changes?")) break;
            paint.valid = 0;
        }
        if (k == 13 && at < n) {
            Property *p = c->p + fields[at];
            paint.valid = 0;
            if (!card_editable(p)) {
                confirm_detail("This property is preserved without editing.", NULL, NULL);
                continue;
            }
            value = copystr(p->value);
            snprintf(head, sizeof head, "Edit %s", label(p->name));
            if (editvalue(p->name, head, &value) && strcmp(value, p->value)) {
                card_set(p, value);
                changed = 1;
                /* For new contacts only, seed an otherwise empty N from FN. */
                if (!c->original && !strcasecmp(p->name, "FN") && !strcmp(card_get(c, "N"), ";;;;")) {
                    for (j = 0; j < c->n; j++) if (!strcasecmp(c->p[j].name, "N")) {
                        Buf b =  { 0 };
                        char *plain = card_text(value), * escaped = card_escape(plain);
                        str( &b, escaped);
                        str( &b, ";;;;");
                        card_set(c->p + j, b.s);
                        free(b.s);
                        free(plain);
                        free(escaped);
                        break;
                    }
                }
            }
            free(value);
        }
    }
    free(fields);
    return result;
}

static void savecard(Card *c, const char *path, int existing)
{
    char *s = card_write(c);
    if (existing && c->original && !strcmp(s, c->original)) {
        msg("Contact unchanged.");
    } else if (card_save(path, s, existing ? c->original : NULL)) {
        scan(path);
        msg("Contact saved.");
    } else msg("Not saved: file changed, already exists or write failed. Reload and retry.");
    free(s);
}

static void newcontact(int duplicate, int importing)
{
    Card c =  { 0 };
    char uid[64], filename[80], * path, * s, source[4096] = "";
    int b;
    Entry *e = selected();
    if (duplicate) {
        if (!readcard(e, &c)) {
            msg("No readable contact selected.");
            return;
        }
    } else if (importing) {
        if (!prompt("Import single vCard file", source, sizeof source)) return;
        s = readfile(source);
        if (!s || !card_parse( &c, s)) {
            free(s);
            msg("Unsupported or unreadable vCard (one v3/v4 card required).");
            return;
        }
        free(s);
    } else {
        card_add( &c, "BEGIN", "VCARD");
        card_add( &c, "VERSION", "3.0");
        card_add( &c, "FN", "");
        card_add( &c, "N", ";;;;");
        card_add( &c, "END", "VCARD");
    }
    b = destbook();
    if (b < 0) {
        card_free( &c);
        return;
    }
    if (!card_newid( &c, uid, sizeof uid)) {
        msg("Cannot generate contact UID.");
        card_free( &c);
        return;
    }
    if (editcard( &c, duplicate ? "Duplicate contact" : importing ? "Import contact" : "New contact")) {
        sprintf(filename, "%s.vcf", uid);
        path = join(books[b].path, filename);
        savecard( &c, path, 0);
        free(path);
    }
    card_free( &c);
}

static void editcontact(void)
{
    Entry *e = selected();
    Card c;
    char uid[64];
    if (!readcard(e, &c)) {
        msg("No readable contact selected.");
        return;
    }
    if (! * card_get( &c, "UID") && !card_newid( &c, uid, sizeof uid)) {
        card_free( &c);
        msg("Cannot generate UID.");
        return;
    }
    if (editcard( &c, "Edit contact")) savecard( &c, e->path, 1);
    card_free( &c);
}

static void deletecontact(void)
{
    Entry *e = selected();
    char *s, * now;
    if (!e) return;
    s = readfile(e->path);
    if (!s) {
        msg("Cannot read contact.");
        return;
    }
    if (confirm_detail("Delete selected contact?", e->name, "Deletion may synchronise to the server.")) {
        now = readfile(e->path);
        if (now && !strcmp(s, now) && isfile(e->path, 0) && !unlink(e->path)) {
            scan(NULL);
            msg("Contact deleted.");
        } else msg("Not deleted: contact changed or removal failed.");
        free(now);
    }
    free(s);
}

static void exportcontact(void)
{
    Entry *e = selected();
    char path[4096] = "", * s;
    if (!e) return;
    if (!prompt("Export vCard to new file", path, sizeof path) || ! * path) return;
    s = readfile(e->path);
    if (s && card_save(path, s, NULL)) msg("Exported vCard.");
    else msg("Export failed (destination must not exist).");
    free(s);
}

static void copycontact(void)
{
    Entry *e = selected();
    Card c;
    Buf b =  { 0 }, rich =  { 0 };
    char id[64], * v;
    int i;
    if (!readcard(e, &c)) return;
    v = card_display_name( &c);
    if (*v) {
        str( &b, v);
        str( &b, "\n");
    }
    free(v);
    for (i = 0; i < c.n; i++) if (!strcasecmp(c.p[i].name, "TEL") || !strcasecmp(c.p[i].name, "EMAIL")) {
        v = card_text(c.p[i].value);
        str( &b, v);
        str( &b, "\n");
        free(v);
    }
    if (b.n && officeclip_put(OFFCLIP_TEXT, &b, &rich, id)) msg("Contact details copied.");
    else msg("Clipboard unavailable.");
    free(b.s);
    card_free( &c);
}

/* Shared and local preferences. */
static void prefs(int writing)
{
    FILE *f;
    char path[4096], b[4096], * s, * v, * e;
    int i, pass;
    if (writing) {
        f = fopen(rcfile, "a");
        if (!f) {
            msg("Cannot save preferences.");
            return;
        }
        if (writing == 1) fprintf(f, "\ntheme = %s\n", themes[theme].id);
        if (writing == 2) fprintf(f, "\nborders = %s\n", border_names[borders]);
        if (writing == 3) fprintf(f, "\nmouse = %s\n", mouse_pref == 1 ? "on" : mouse_pref == 2 ? "off" : "auto");
        fclose(f);
        return;
    }
    suite_defaults(bindings, NB);
    for (pass = 0; pass < 2; pass++) {
        if (!pass) suite_config_path(path, sizeof path);
        else strcpy(path, rcfile);
        f = fopen(path, "r");
        if (!f) continue;
        while (fgets(b, sizeof b, f)) {
            s = b;
            while (isspace((unsigned char) * s)) s++;
            if (*s == '#' || !(v = strchr(s, '='))) continue;
            *v++ = 0;
            e = s + strlen(s);
            while (e > s && isspace((unsigned char) e[-1])) *-- e = 0;
            while (isspace((unsigned char) * v)) v++;
            e = v + strlen(v);
            while (e > v && isspace((unsigned char) e[-1])) *-- e = 0;
            if (!strncmp(s, "bind.", 5)) suite_bind(bindings, NB, s + 5, v);
            else if (!strncmp(s, "palette.", 8)) appearance_palette_config(s, v);
            else if (!strcmp(s, "clipboard")) officeclip_config(v);
            else if (!strcmp(s, "theme")) {
                i = appearance_theme(v);
                if (i >= 0) theme = i;
            } else if (!strcmp(s, "borders")) {
                for (i = 0; i < BORDER_COUNT; i++) if (!strcmp(v, border_names[i])) borders = i;
            } else if (!strcmp(s, "mouse")) mouse_pref = !strcmp(v, "on") ? 1 : !strcmp(v, "off") ? 2 : 0;
            else if (pass && !strcmp(s, "path") && strlen(v) < sizeof root) {
                if (!strncmp(v, "~/", 2)) {
                    const char *h = getenv("HOME");
                    if (h && strlen(h) + strlen(v) < sizeof root) {
                        strcpy(root, h);
                        strcat(root, v + 1);
                    }
                } else strcpy(root, v);
            }
        }
        fclose(f);
    }
}
/* Same read-only full-screen presentation as the other suite apps.
* Paint each visible row once, and skip repaint for keys that don't scroll. */

/* Read-only Help views. */
static void text_view(const char *title, const char *const * lines, int count)
{
    int top = 0, last_top = - 1, last_rows = 0, last_cols = 0, height, width, total, k, i, r, section, max;
    const char *p;
    size_t len;
    char *part;
    fputs("\033[?25l", stdout);
    while (!stop) {
        dimensions();
        if (rows < 5 || cols < 12) return;
        height = rows - 3;
        width = cols - 4;
        total = 0;
        for (i = 0; i < count; i++) {
            p = lines[i];
            if (p[0] == '#' && p[1] == ' ') p += 2;
            do {
                len = wrap(p, width);
                p += len;
                while (*p == ' ') p++;
                if (*p == '\n') p++;
                total++;
            } while (*p);
        }
        max = total > height ? total - height : 0;
        if (top > max) top = max;
        if (top < 0) top = 0;
        if (top != last_top || rows != last_rows || cols != last_cols) {
            if (rows != last_rows || cols != last_cols) {
                line(1, 1, cols, C_BAR, "");
                line(1, 2, cols - 2, C_BAR, title);
            }
            total = 0;
            r = 0;
            for (i = 0; i < count && r < height; i++) {
                p = lines[i];
                section = p[0] == '#' && p[1] == ' ';
                if (section) p += 2;
                do {
                    len = wrap(p, width);
                    if (total >= top && r < height) {
                        part = copyn(p, len);
                        line(2 + r, 1, 1, C_NORMAL, "");
                        line(2 + r, 2, cols - 2, section ? C_ACCENT : C_NORMAL, part);
                        line(2 + r, cols, 1, C_NORMAL, "");
                        free(part);
                        r++;
                    }
                    p += len;
                    while (*p == ' ') p++;
                    if (*p == '\n') p++;
                    total++;
                } while (*p && r < height);
            } while (r < height) {
                line(2 + r, 1, cols, C_NORMAL, "");
                r++;
            }
            line(rows - 1, 1, cols, C_NORMAL, "");
            if (rows != last_rows || cols != last_cols) {
                line(rows, 1, cols, C_BAR, "");
                line(rows, 2, cols - 2, C_BAR, cols < 56 ? "Arrows/PgUp/PgDn  Esc/Enter return" : "Arrows / PgUp / PgDn / wheel   Esc or Enter return");
            }
            last_top = top;
            last_rows = rows;
            last_cols = cols;
            fflush(stdout);
        }
        k = key();
        if (k == K_ESC || k == K_EOF || k == 13 || k == 10 || k == CTRL('C')) return;
        if (k == K_UP) top--;
        else if (k == K_DOWN) top++;
        else if (k == K_PGUP) top -= height;
        else if (k == K_PGDN) top += height;
        else if (k == K_HOME) top = 0;
        else if (k == K_END) top = INT_MAX;
        else if (k == K_MOUSE && (mb & 64)) top += (mb & 1) ? 3 : - 3;
    }
}

static void help(void)
{
    static const char *lines[] =  { "Oddperson is the local vCard address book in Oddoffice.", "", "# Getting around", "Alt and the underlined menu letter opens a menu. Arrows and Enter select; Esc closes it. Help > Key bindings lists the effective shortcuts.", "Up/Down, Home/End and PageUp/PageDown navigate the contact list. Left/Right scrolls contact details. Click a contact to select it; click the selected contact again to edit it.", "Ctrl-F or / focuses the live filter bar. Matches update as you type. Enter, Esc or Tab returns to the contact list; Ctrl-G or Clear removes the filter. B selects an address book.", "", "# Contacts", "Ctrl-N creates a contact; Enter edits it. A or Insert adds a field, Delete removes an optional field, Ctrl-S saves, Esc cancels. Use the labelled component editors for names, addresses and organisations. Ordinary text fields use vCard escape syntax. R regenerates the formatted display name from structured names or organisation after confirmation.", "D duplicates the selected contact with a new UID. Delete asks before removing a contact. Ctrl-C copies the display name, telephone numbers and email addresses. I imports a single vCard; E exports to a new file.", "", "# Local files and synchronisation", "Contact files are native vCards in a filesystem directory or vdirsyncer collections. Default: ~/.local/share/contacts. Set path in ~/.oddpersonrc or use --path for a temporary override.", "Ctrl-R reloads all address books. Avoid synchronising during edits or deletion; back up your contacts before enabling two-way synchronisation. Unrecognised and encoded properties are preserved.", "Options controls the theme, line drawing and mouse support. Preferences: ~/.oddofficerc and ~/.oddpersonrc. Use --default-config or --keybindings to print settings.", "", "# Command line", "oddperson --search TEXT lists matching names and books. --email TEXT and --phone TEXT list matching contact details. --pick-email opens a read-only contact and email chooser and prints name<Tab>email on success." };
    text_view("Using Oddperson", lines, sizeof lines / sizeof * lines);
}

static void about_page(void)
{
    static const char *lines[] =  { "Oddperson 0.1pl7", "Won't be big and professional like GNU", "Bobbi + GPT6.2", "Local-first vCard address book", "Portable C / POSIX / ANSI terminals", "No linked dependencies other than libc.", "Ordinary files, no mandatory network services.", "Optional vdirsyncer synchronisation with Google Contacts and CardDAV." };
    text_view("About Oddperson", lines, sizeof lines / sizeof * lines);
}

static void keys_page(void)
{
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
            used += snprintf(storage[i] + used, sizeof storage[i] - used, "%s%s", j ? ", " : "", keyname);
        }
        if (!j) snprintf(storage[i] + used, sizeof storage[i] - used, "(menu only / unbound)");
        lines[i + 1] = storage[i];
    }
    text_view("Current key bindings", lines, NB + 1);
}

/* Menu navigation and dispatch. */
static int menu_at(int x)
{
    return x < 8 ? 0 : x < 15 ? 1 : x < 22 ? 2 : x < 32 ? 3 : x < 39 ? 4 : - 1;
}

static int menu(int g)
{
    static const char *items[5][6] =  { { "New contact", "Import vCard...", "Export vCard...", "Reload", "Quit" },  { "Edit contact", "Duplicate contact", "Delete contact", "Copy details" },  { "Filter contacts", "Address books..." },  { "Colour theme...", "Line drawing...", "Mouse support" },  { "Using Oddperson", "Key bindings...", "About Oddperson" } };
    static const int actions[5][6] =  { { 'n', 'I', 'E', 'r', 'q' },  { 13, 'D', 'd', CTRL('C') },  { '/', 'b' },  { 't', 'l', 'm' },  { K_F1, K_F4, 'i' } };
    static const int ns[] =  { 5, 4, 2, 3, 3 }, xs[] =  { 1, 8, 15, 22, 32 };
    static const char *hot[] =  { "nierq", "edlc", "fa", "clm", "uka" };
    static const char *titles[] =  { " File ", " Edit ", " View ", " Options ", " Help " };
    int at = 0, k, i, x, w, role, checked, oldg = - 1, oldat = - 1, oldrows = 0, oldcols = 0, full, space;
    char buf[128], shortcut[32], letter[2];
    const char *p;
    for (;;) {
        dimensions();
        w = 32;
        x = xs[g];
        if (x + w > cols) x = cols - w + 1;
        if (cols < 44 || rows < 12) return 0;
        full = g != oldg || rows != oldrows || cols != oldcols;
        if (full) {
            draw();
            line(2, xs[g], (int) strlen(titles[g]), C_PULL_SEL, titles[g]);
            letter[0] = "FEVOH"[g];
            letter[1] = 0;
            line(2, xs[g] + 1, 1, C_PULL_HOT_SEL, letter);
            art_role(3, x, 'l', 1, C_PULL_BORDER);
            art_role(3, x + 1, 'q', w - 2, C_PULL_BORDER);
            art_role(3, x + w - 1, 'k', 1, C_PULL_BORDER);
            for (i = 0; i < ns[g]; i++) {
                art_role(4 + i, x, 'x', 1, C_PULL_BORDER);
                art_role(4 + i, x + w - 1, 'x', 1, C_PULL_BORDER);
            }
            art_role(4 + ns[g], x, 'm', 1, C_PULL_BORDER);
            art_role(4 + ns[g], x + 1, 'q', w - 2, C_PULL_BORDER);
            art_role(4 + ns[g], x + w - 1, 'j', 1, C_PULL_BORDER);
        }
        for (i = 0; i < ns[g]; i++) if (full || (oldat != at && (i == oldat || i == at))) {
            suite_shortcut(bindings, NB, actions[g][i], shortcut, sizeof shortcut);
            space = w - 4 - (int) strlen(shortcut);
            if (*shortcut && space > (int) strlen(items[g][i])) snprintf(buf, sizeof buf, "%-*s%s", space, items[g][i], shortcut);
            else snprintf(buf, sizeof buf, "%s", items[g][i]);
            role = i == at ? C_PULL_SEL : C_MENU;
            checked = g == 3 && i == 2 && appearance_mouse_enabled(mouse_pref);
            line(4 + i, x + 1, 2, role, appearance_pip(checked, wcwidth((wchar_t) 0x2022) == 1));
            line(4 + i, x + 3, w - 4, role, buf);
            p = items[g][i];
            while (*p && tolower((unsigned char) * p) != hot[g][i]) p++;
            if (*p) {
                letter[0] = * p;
                letter[1] = 0;
                line(4 + i, x + 3 + (int)(p - items[g][i]), 1, i == at ? C_PULL_HOT_SEL : C_PULL_HOT, letter);
            }
        }
        oldg = g;
        oldat = at;
        oldrows = rows;
        oldcols = cols;
        fflush(stdout);
        k = key();
        if (k == K_ESC || k == K_EOF) return 0;
        if (k == K_LEFT || k == K_RIGHT) {
            g = (g + (k == K_LEFT ? 4 : 1)) % 5;
            at = 0;
        } else if (k == K_UP) at = (at + ns[g] - 1) % ns[g];
        else if (k == K_DOWN) at = (at + 1) % ns[g];
        else if (k == K_MOUSE && !(mb & 96)) {
            if (my == 2) {
                i = menu_at(mx);
                if (i < 0) return 0;
                g = i;
                at = 0;
            } else if (mx >= x && mx < x + w && my >= 4 && my < 4 + ns[g]) {
                at = my - 4;
                k = 13;
            } else return 0;
        } else if (k > 31 && k < 127) {
            const char *p = strchr(hot[g], tolower(k));
            if (p) {
                at = p - hot[g];
                k = 13;
            }
        }
        if (k == 13 || k == 10) return actions[g][at];
    }
}

static void cleanup(void)
{
    clear_index();
    free(art_buffer.s);
    restore();
}

/* The picker returns one TSV record on its original stdout. All terminal
 * painting goes to the terminal instead, even when stdout is a pipe. */
static int picker_email_valid(const char *email)
{
    const unsigned char *p;
    const char *at = strchr(email, '@');
    if (!at || at == email || !at[1] || strchr(at + 1, '@') ||
        strpbrk(email, "<>;:,?#%") || strchr(email, 34) || strchr(email, 92)) return 0;
    for (p = (const unsigned char *)email; *p; p++)
        if (*p <= 32 || *p == 127) return 0;
    return 1;
}

static int pick_contact_email(int output)
{
    Card c;
    Entry *e = selected();
    char **emails = NULL, *name, *v, *p;
    int i, j, n = 0, at, ok = 0;
    FILE *f;
    if (!readcard(e, &c)) {
        msg("Select a readable contact.");
        return 0;
    }
    for (i = 0; i < c.n; i++) {
        if (strcasecmp(c.p[i].name, "EMAIL") || !card_editable(c.p + i)) continue;
        v = card_text(c.p[i].value);
        if (!picker_email_valid(v) || strlen(v) > 1024) {
            free(v);
            continue;
        }
        for (j = 0; j < n; j++) if (!strcasecmp(emails[j], v)) break;
        if (j != n) { free(v); continue; }
        emails = grow(emails, (n + 1) * sizeof *emails);
        emails[n++] = v;
    }
    if (!n) msg("This contact has no usable email address.");
    else {
        at = n == 1 ? 0 : choose("Choose email address", (const char *const *)emails, n, 0);
        if (at >= 0) {
            name = card_display_name(&c);
            for (p = name; *p; p++)
                if ((unsigned char)*p < 32 || *p == 127) *p = ' ';
            if (strlen(name) > 3000) msg("Contact name is too long.");
            else {
                /* Restore before emitting the result on the separate stream. */
                restore();
                f = fdopen(dup(output), "w");
                if (f) {
                    ok = fprintf(f, "%s\t%s\n", name, emails[at]) >= 0;
                    if (fclose(f)) ok = 0;
                }
                if (!ok) stop = 1;
            }
            free(name);
        }
    }
    for (i = 0; i < n; i++) free(emails[i]);
    free(emails);
    card_free(&c);
    return ok;
}

static int email_picker(void)
{
    int output, tty, k, i, b, result = 1;
    if (!isatty(0)) {
        fprintf(stderr, "Oddperson email picker requires a terminal.\n");
        return 1;
    }
    output = dup(1);
    tty = open("/dev/tty", O_WRONLY);
    if (tty < 0 && isatty(2)) tty = dup(2);
    if (output < 0 || tty < 0 || dup2(tty, 1) < 0) {
        if (output >= 0) close(output);
        if (tty >= 0) close(tty);
        return 1;
    }
    close(tty);
    pick_email_mode = 1;
    filter_focus = 1;
    scan(NULL);
    if (!enter()) { close(output); return 1; }
    signal(SIGINT, sig);
    signal(SIGTERM, sig);
    signal(SIGHUP, sig);
    while (!stop) {
        draw();
        k = key();
        if (k == K_EOF || k == K_ESC || k == ALT('q')) break;
        if (k == K_MOUSE) {
            if (mb & 32) continue;
            if (mb & 64) {
                filter_focus = 0;
                sel += (mb & 1) ? 1 : -1;
            } else if (my == 2 && mx >= cols - 10) break;
            else if (my == 3) {
                if (mx >= cols - 9) {
                    query[0] = 0;
                    querypos = queryleft = 0;
                    rebuild(NULL);
                } else {
                    filter_focus = 1;
                    querypos = strlen(query);
                }
                continue;
            } else if (my >= 5 && my < rows - 1 && mx <= pane() &&
                       top + my - 5 < nmatch) {
                i = top + my - 5;
                filter_focus = 0;
                if (i == sel) k = 13;
                else { sel = i; detail = 0; continue; }
            } else continue;
        }
        if (k == 13 || k == 10) {
            filter_focus = 0;
            if (pick_contact_email(output)) { result = 0; break; }
            continue;
        }
        if (filter_focus) {
            filterkey(k);
            continue;
        }
        if (k == CTRL('F') || k == '/' || k == K_F3) {
            filter_focus = 1;
            querypos = strlen(query);
        } else if (k == CTRL('G')) {
            query[0] = 0;
            querypos = queryleft = 0;
            rebuild(NULL);
        } else if (k == 'b' || k == 'B') {
            b = bookpicker(1, filter);
            if (b >= -1) { filter = b; rebuild(NULL); }
        } else if (k == K_UP) sel--;
        else if (k == K_DOWN) sel++;
        else if (k == K_PGUP) sel -= rows - 6;
        else if (k == K_PGDN) sel += rows - 6;
        else if (k == K_HOME) sel = 0;
        else if (k == K_END) sel = nmatch - 1;
        else if (k == K_LEFT && detail > 0) detail--;
        else if (k == K_RIGHT) detail++;
        if (sel >= nmatch) sel = nmatch - 1;
        if (sel < 0) sel = 0;
    }
    restore();
    close(output);
    return result;
}

static void usage(void)
{
    puts("Oddperson 0.1pl7\nUsage: oddperson [--path DIRECTORY] [--search TEXT | --email TEXT | --phone TEXT | --pick-email]\n       oddperson [DIRECTORY]\n       oddperson --keybindings | --default-config | --version");
}

int main(int argc, char * * argv)
{
    const char *home = getenv("HOME"), * cfg = getenv("ODDPERSON_CONFIG"), * mode = NULL, * p;
    int k, i, j, b;
    char *v;
    Card c;
    Entry *e;
    if (!home) home = ".";
    setlocale(LC_CTYPE, "");
    atexit(cleanup);
    snprintf(root, sizeof root, "%s/.local/share/contacts", home);
    if (cfg && * cfg) snprintf(rcfile, sizeof rcfile, "%s", cfg);
    else snprintf(rcfile, sizeof rcfile, "%s/.oddpersonrc", home);
    prefs(0);
    for (i = 1; i < argc; i++) {
        p = argv[i];
        if (!strcmp(p, "--help")) {
            usage();
            return 0;
        }
        if (!strcmp(p, "--version")) {
            puts("Oddperson 0.1pl7");
            return 0;
        }
        if (!strcmp(p, "--default-config") || !strcmp(p, "--keybindings")) {
            if (!strcmp(p, "--default-config")) {
                suite_defaults(bindings, NB);
                theme = borders = mouse_pref = 0;
                officeclip_config("auto");
            }
            printf("clipboard = %s\ntheme = %s\nborders = %s\nmouse = %s\n", officeclip_mode(), themes[theme].id, border_names[borders], mouse_pref == 1 ? "on" : mouse_pref == 2 ? "off" : "auto");
            if (!strcmp(p, "--keybindings")) appearance_palette_print();
            suite_print(bindings, NB);
            return 0;
        }
        if (!strcmp(p, "--path") && i + 1 < argc) {
            if (strlen(argv[++ i]) >= sizeof root) return 1;
            strcpy(root, argv[i]);
        } else if (!strcmp(p, "--pick-email")) {
            mode = p;
        } else if ((!strcmp(p, "--search") || !strcmp(p, "--email") || !strcmp(p, "--phone")) && i + 1 < argc) {
            mode = p;
            if (strlen(argv[++ i]) >= sizeof query) return 1;
            strcpy(query, argv[i]);
        } else if (*p != '-' && strlen(p) < sizeof root) strcpy(root, p);
        else {
            usage();
            return 1;
        }
    }
    if (mode && !strcmp(mode, "--pick-email")) return email_picker();
    if (mode) {
        scan(NULL);
        for (i = 0; i < nmatch; i++) {
            e = entries + matches[i];
            if (!strcmp(mode, "--search")) printf("%s\t%s\n", e->name, books[e->book].name);
            else if (readcard(e, &c)) {
                p = !strcmp(mode, "--email") ? "EMAIL" : "TEL";
                for (j = 0; j < c.n; j++) if (!strcasecmp(c.p[j].name, p)) {
                    v = card_text(c.p[j].value);
                    puts(v);
                    free(v);
                }
                card_free( &c);
            }
        }
        if (skipped || scanerrors) fprintf(stderr, "Oddperson: skipped %d cards, %d unreadable books\n", skipped, scanerrors);
        return scanerrors ? 1 : 0;
    }
    if (!mkdirs(root)) {
        perror(root);
        return 1;
    }
    scan(NULL);
    if (!enter()) {
        fprintf(stderr, "Terminal required\n");
        return 1;
    }
    signal(SIGINT, sig);
    signal(SIGTERM, sig);
    signal(SIGHUP, sig);
    while (!stop) {
        draw();
        k = key();
        if (k == K_EOF) break;
        if (k == K_MOUSE && my == 3 && !(mb & 96)) {
            if (mx >= cols - 9) {
                query[0] = 0;
                querypos = queryleft = 0;
                rebuild(NULL);
            } else {
                filter_focus = 1;
                querypos = strlen(query);
            }
            continue;
        }
        if (filter_focus) {
            if (k == K_MOUSE) {
                filter_focus = 0;
            } else {
                filterkey(k);
                continue;
            }
        }
        if (k != K_MOUSE && k != K_ESC) k = suite_dispatch(bindings, NB, k);
        if (k == K_ESC || k == K_F10) k = menu(0);
        else if (k == ALT('f') || k == ALT('e') || k == ALT('v') || k == ALT('o') || k == ALT('h')) k = menu(k == ALT('f') ? 0 : k == ALT('e') ? 1 : k == ALT('v') ? 2 : k == ALT('o') ? 3 : 4);
        if (k == K_MOUSE) {
            if (mb & 64) {
                if (mx > pane()) {
                    if ((mb & 1) || detail > 0) detail += (mb & 1) ? 1 : - 1;
                } else {
                    sel += (mb & 1) ? 1 : - 1;
                    if (sel < 0) sel = 0;
                    if (sel >= nmatch) sel = nmatch ? nmatch - 1 : 0;
                }
                continue;
            }
            if (mb & 32) continue;
            if (my == 2) {
                i = menu_at(mx);
                k = i >= 0 ? menu(i) : 0;
            } else if (my >= 5 && my < rows - 1 && mx <= pane() && top + my - 5 < nmatch) {
                i = top + my - 5;
                if (i == sel) k = 13;
                else {
                    sel = i;
                    detail = 0;
                    k = 0;
                }
            } else k = 0;
        }
        if (k == 'q') {
            if (confirm("Exit Oddperson?")) break;
        } else if (k == 'n') newcontact(0, 0);
        else if (k == 13) editcontact();
        else if (k == 'D') newcontact(1, 0);
        else if (k == 'd') deletecontact();
        else if (k == 'I') newcontact(0, 1);
        else if (k == 'E') exportcontact();
        else if (k == CTRL('C')) copycontact();
        else if (k == 'r') {
            e = selected();
            scan(e ? e->path : NULL);
            if (!skipped && !scanerrors) msg("Address books reloaded.");
        } else if (k == '/') {
            filter_focus = 1;
            querypos = strlen(query);
        } else if (k == CTRL('G')) {
            query[0] = 0;
            querypos = queryleft = 0;
            rebuild(NULL);
        } else if (k == 'b') {
            b = bookpicker(1, filter);
            if (b >= - 1) {
                filter = b;
                rebuild(NULL);
            }
        } else if (k == 't') picker(0);
        else if (k == 'l') picker(1);
        else if (k == 'm') {
            mouse_pref = appearance_mouse_enabled(mouse_pref) ? 2 : 1;
            fputs(appearance_mouse_sequence(appearance_mouse_enabled(mouse_pref), 0), stdout);
            prefs(3);
        } else if (k == K_F1) help();
        else if (k == K_F4) keys_page();
        else if (k == 'i') about_page();
        else if (k == K_LEFT) {
            if (detail > 0) detail--;
        } else if (k == K_RIGHT) detail++;
        else if (k == K_UP || k == K_DOWN || k == K_PGUP || k == K_PGDN || k == K_HOME || k == K_END) {
            if (k == K_UP) sel--;
            else if (k == K_DOWN) sel++;
            else if (k == K_PGUP) sel -= rows - 6;
            else if (k == K_PGDN) sel += rows - 6;
            else if (k == K_HOME) sel = 0;
            else sel = nmatch - 1;
            if (sel >= nmatch) sel = nmatch - 1;
            if (sel < 0) sel = 0;
            detail = 0;
        }
    }
    return 0;
}
