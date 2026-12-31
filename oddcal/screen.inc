/* Retained terminal surface. Compose complete frames in RAM, then send only
 * final changed cells. No intermediate clears, no curses, no ANSI replay.
 * Cell style includes its originating theme; VT100 graphics and UTF-8
 * double-width characters are tracked independently of ordinary text. */
typedef struct {
    unsigned short style;
    unsigned char len, width, acs;
    char text[19];
} Cell;
static Cell *surface, *shown_surface, *calendar_surface;
static int sw, sh, screen_full = 1, calendar_valid, cursor_y, cursor_x;
static int sent_y, sent_x, sent_visible, sent_style = -1, sent_acs;

static int role_style(int role)
{
    return theme * C_COUNT + role;
}

/* Bold the existing semantic colour, without changing the palette. */
#define BOLD_ROLE_BASE 1024

static int bold_role_style(int role)
{
    return BOLD_ROLE_BASE + role_style(role);
}

static int event_style(int colour, int selected)
{
    return theme_count * C_COUNT + colour * 2 + selected + (colour == 4 && theme == 0 ? 16 : 0);
}

static void cellblank(Cell *p, int style)
{
    memset(p, 0, sizeof *p);
    p->style = (unsigned short) style;
    p->width = p->len = 1;
    p->text[0] = ' ';
}

static void screen_resize(int h, int w)
{
    size_t n, i;
    if (sw == w && sh == h)
        return;
    sw = w;
    sh = h;
    n = (size_t) w * h;
    surface = grow(surface, n * sizeof *surface);
    shown_surface = grow(shown_surface, n * sizeof *shown_surface);
    calendar_surface = grow(calendar_surface, n * sizeof *calendar_surface);
    for (i = 0; i < n; i++)
        cellblank(surface + i, role_style(C_NORMAL));
    calendar_valid = 0;
    screen_full = 1;
    sent_x = sent_y = 0;
    sent_style = -1;
}

static void screen_cursor(int y, int x)
{
    cursor_y = y > sh ? sh : y;
    cursor_x = x > sw ? sw : x;
}

static void screen_hide(void)
{
    cursor_y = cursor_x = 0;
}

static void screen_invalidate(void)
{
    screen_full = 1;
    sent_x = sent_y = 0;
    sent_style = -1;
}

static size_t screen_bytes(void)
{
    return (size_t) sw * sh * sizeof *surface;
}

static void screen_save_calendar(void)
{
    memcpy(calendar_surface, surface, screen_bytes());
    calendar_valid = 1;
}

static void screen_restore_calendar(void)
{
    memcpy(surface, calendar_surface, screen_bytes());
}

/* A span may start/end in the middle of an old wide glyph. Erase the
 * untouched half in RAM, so no stale half-character remains on screen. */
static Cell *screen_span(int r, int c, int w, int style)
{
    Cell *p;
    int i;
    if (!surface || r < 1 || r > sh || c < 1 || w < 1 || c + w - 1 > sw)
        return NULL;
    p = surface + (r - 1) * sw + c - 1;
    if (c > 1 && p->width == 0)
        cellblank(p - 1, p[-1].style);
    if (c + w <= sw && p[w].width == 0)
        cellblank(p + w, p[w].style);
    for (i = 0; i < w; i++)
        cellblank(p + i, style);
    return p;
}

static void screen_text(int r, int c, int w, int style, const char *s)
{
    Cell *p = screen_span(r, c, w, style), *cell;
    int used = 0, n, k, prev = -1;
    wchar_t wc;
    const char *v;
    unsigned char ch;
    if (!p)
        return;
    while (*s && used < w) {
        ch = (unsigned char) *s;
        v = s;
        n = 1;
        k = 1;
        if (ch < 32 || ch == 127)
            v = " ";
        else if (ch < 128) {
        } else if (ascii) {
            v = "?";
            while (((unsigned char) s[n] & 192) == 128)
                n++;
        } else {
            n = mbtowc(&wc, s, MB_CUR_MAX);
            if (n < 1) {
                v = "?";
                n = 1;
                mbtowc(NULL, NULL, 0);
            } else {
                k = wcwidth(wc);
                if (k < 0 || n > (int) sizeof p->text) {
                    v = "?";
                    k = 1;
                }
            }
        }
        if (k == 0) {
            if (prev >= 0 && p[prev].len + n <= (int) sizeof p->text) {
                memcpy(p[prev].text + p[prev].len, s, (size_t) n);
                p[prev].len += (unsigned char) n;
            }
            s += n;
            continue;
        }
        if (used + k > w)
            break;
        cell = p + used;
        memset(cell->text, 0, sizeof cell->text);
        cell->len = (unsigned char)(v == s ? n : 1);
        cell->width = (unsigned char) k;
        memcpy(cell->text, v, cell->len);
        prev = used;
        if (k == 2) {
            p[used + 1].len = 0;
            p[used + 1].width = 0;
            memset(p[used + 1].text, 0, sizeof p[used + 1].text);
        }
        used += k;
        s += n;
    }
}

static void screen_art(int r, int c, int w, int style, const char *s, int acs)
{
    Cell *p = screen_span(r, c, w, style);
    int i, n = (int) strlen(s);
    if (!p)
        return;
    for (i = 0; i < w; i++) {
        memset(p[i].text, 0, sizeof p[i].text);
        memcpy(p[i].text, s, (size_t) n);
        p[i].len = (unsigned char) n;
        p[i].acs = (unsigned char) acs;
    }
}

static void screen_sgr(int style)
{
    int n = theme_count * C_COUNT, c, selected;
    if (style == sent_style)
        return;
    if (style >= BOLD_ROLE_BASE) {
        c = style - BOLD_ROLE_BASE;
        fputs(themes[c / C_COUNT].sgr[c % C_COUNT], stdout);
        fputs("\033[1m", stdout);
    } else if (style < n)
        fputs(themes[style / C_COUNT].sgr[style % C_COUNT], stdout);
    else {
        c = style - n;
        selected = c & 1;
        if (c >= 16)
            printf("\033[0;34;47%sm", selected ? ";1" : "");
        else {
            c /= 2;
            printf("\033[0;%d;%d%sm", c == 2 || c == 3 || c == 6 || c == 7 ? 30 : 37, 40 + c, selected ? ";1" : "");
        }
    }
    sent_style = style;
}

static int screen_changed(int i)
{
    return screen_full || memcmp(surface + i, shown_surface + i, sizeof *surface) != 0;
}

static void screen_move(int y, int x)
{
    if (sent_y != y || sent_x != x) {
        printf("\033[%d;%dH", y, x);
        sent_y = y;
        sent_x = x;
    }
}

static void screen_present(void)
{
    int r, c, i, dirty = 0, desired = cursor_y > 0 && cursor_x > 0;
    Cell *p;
    if (!surface)
        return;
    for (r = 0; r < sh; r++)
        for (c = 0; c < sw;) {
            i = r * sw + c;
            p = surface + i;
            if (p->width == 0) {
                c++;
                continue;
            }
            if (screen_changed(i) || (p->width == 2 && screen_changed(i + 1))) {
                if (!dirty && sent_visible) {
                    fputs("\033[?25l", stdout);
                    sent_visible = 0;
                }
                dirty = 1;
                screen_move(r + 1, c + 1);
                screen_sgr(p->style);
                if (sent_acs != p->acs) {
                    fputs(p->acs ? "\033(0" : "\033(B", stdout);
                    sent_acs = p->acs;
                }
                fwrite(p->text, 1, p->len, stdout);
                sent_x += p->width;
                if (sent_x > sw)
                    sent_x = 0;
                /* no wrap; right margin cursor is ambiguous */
            }
            c += p->width;
        }
    if (sent_acs) {
        fputs("\033(B", stdout);
        sent_acs = 0;
    }
    if (dirty)
        memcpy(shown_surface, surface, screen_bytes());
    screen_full = 0;
    if (desired) {
        screen_move(cursor_y, cursor_x);
        if (!sent_visible) {
            fputs("\033[?25h", stdout);
            sent_visible = 1;
        }
    } else if (sent_visible) {
        fputs("\033[?25l", stdout);
        sent_visible = 0;
    }
    fflush(stdout);
}

static void screen_free(void)
{
    free(surface);
    free(shown_surface);
    free(calendar_surface);
}
