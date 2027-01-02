#include "cal.h"
#include "../common/officeclip.h"
#include "../common/appearance.h"
#include "../common/keys.h"
#include "../common/suite.h"
#undef ALT
#include "zones.h"
#include "layout.h"
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#include <locale.h>
#include <wchar.h>
#include <regex.h>
#define LEFT K_LEFT
#define RIGHT K_RIGHT
#define UP K_UP
#define DOWN K_DOWN
#define PGUP K_PGUP
#define PGDN K_PGDN
#define F1 K_F1
#define F10 K_F10
#define RESIZE K_RESIZE
#define DEL K_DEL
#define SHIFTLEFT K_SL
#define SHIFTRIGHT K_SR
#define BTAB K_BTAB
#define MOUSE K_MOUSE
#define ALT 0x110100
#define F2 K_F2
#define F3 K_F3
#define HOME K_HOME
#define END K_END
/* Application bindings and UI state. The shared suite code loads user overrides. */
static SuiteBinding bindings[] = {
    { "new", 'n', "Ctrl-N, n, N", { 0 } },
    { "quit", 'q', "Alt-Q", { 0 } },
    { "menu", F10, "Alt-;, F10", { 0 } },
    { "help", F1, "F1, Alt-?, ?", { 0 } },
    { "find", '/', "Ctrl-F, F3, /", { 0 } },
    { "undo", 26, "Ctrl-Z, F5", { 0 } },
    { "cut", 24, "Ctrl-X, Alt-X", { 0 } },
    { "copy", 3, "Ctrl-C, Alt-C", { 0 } },
    { "paste", 22, "Ctrl-V", { 0 } },
    { "refresh", 'r', "Ctrl-R", { 0 } },
    { "redraw", 12, "Ctrl-L", { 0 } },
    { "edit", 13, "Enter", { 0 } },
    { "delete", DEL, "Delete, d", { 0 } },
    { "details", 'i', "i", { 0 } },
    { "duplicate", 'b', "b, B", { 0 } },
    { "recurrence-inspector", 'j', "j, J", { 0 } },
    { "history", 'h', "h, H", { 0 } },
    { "template", 'm', "m, M", { 0 } },
    { "select-calendars", 'c', "c", { 0 } },
    { "advanced-search", 'a', "a, A", { 0 } },
    { "go-to-date", 'g', "g", { 0 } },
    { "today", 't', "t", { 0 } },
    { "next-event", 9, "Tab", { 0 } },
    { "menu.file", ALT + 'f', "Alt-F", { 0 } },
    { "menu.edit", ALT + 'e', "Alt-E", { 0 } },
    { "menu.view", ALT + 'v', "Alt-V", { 0 } },
    { "menu.options", ALT + 'o', "Alt-O", { 0 } },
    { "menu.help", ALT + 'h', "Alt-H", { 0 } },
    { "previous-day", LEFT, "Left", { 0 } },
    { "next-day", RIGHT, "Right", { 0 } },
    { "up", UP, "Up", { 0 } },
    { "down", DOWN, "Down", { 0 } },
    { "previous-period", PGUP, "PageUp", { 0 } },
    { "next-period", PGDN, "PageDown", { 0 } },
    { "agenda", '1', "1", { 0 } },
    { "day", '2', "2", { 0 } },
    { "three-day", '3', "3", { 0 } },
    { "week", '4', "4", { 0 } },
    { "two-week", '5', "5", { 0 } },
    { "month", '6', "6", { 0 } },
    { "year", '7', "7", { 0 } },
};
#define NB ((int)(sizeof bindings/sizeof *bindings))
static const char *weekdays[] = { "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun" };
static const char *views[] = { "Agenda", "Day", "Three day", "Week", "Two week", "Month", "Year" };
static const int span[] = { 30, 1, 3, 7, 14, 42, 366 };
static int theme, view, rows = 24, cols = 80, sel, calfilter = -1, writecal = 0, readonly, quit, ascii;
static long focus, lo, hi;
static int use_colours = 1, remember_view = 1;
static int new_minutes = -1;
static const char *colour_names[] = { "none", "red", "green", "yellow", "blue", "magenta", "cyan", "white" };
typedef struct {
    char *name;
    int colour;
} ColourRule;
static ColourRule *colour_rules;
static int ncolour;
static int *list, nlist;
static unsigned char *calmask;
static int calcount;
static unsigned char yearmarks[366];
static char root[4096], preferred_calendar[4096], msg[256], search[256], zone[128];
static SuiteStatus status;
static struct termios saved;
static volatile sig_atomic_t resizeflag, stopflag;
static int rawon, main_wait;
static long last_minute;
static int borders = BORDER_AUTO, mouse_pref, mouse_on, mx, my, mb;
/* Main-pane coordinates remain local to the renderer; only output is offset. */
static int xoff, record_hits, physcols, dialog_mode;
static long spinner_start, spinner_last;
static int spinner_frame, spinner_shown;
static int parent_x, parent_y, parent_w, parent_h;
enum {
    HIT_DAY = 1,
    HIT_EVENT,
    HIT_EDIT,
    HIT_INSPECT,
    HIT_TIME
};
typedef struct {
    int x, y, w, h, kind, oi;
    long day;
} Hit;
static Hit *hits;
static int nhits, hitcap;
static long hitday;

static void hitadd(int x, int y, int w, int h, int kind, int oi, long day)
{
    Hit *a;
    if (!record_hits || w < 1 || h < 1)
        return;
    if (nhits == hitcap) {
        hitcap = hitcap ? hitcap * 2 : 256;
        hits = grow(hits, (size_t) hitcap * sizeof *hits);
    }
    a = &hits[nhits++];
    a->x = x + xoff;
    a->y = y;
    a->w = w;
    a->h = h;
    a->kind = kind;
    a->oi = oi;
    a->day = day;
}

#include "screen.inc"
/* Build the next day's alarm queue only on reload or midnight. The
 * calendar view's expansion and selection remain untouched. */
typedef struct {
    long at;
    int event;
} Reminder;
static Reminder *alarms;
static int nalarms, reminders_on = 1;
static long alarm_day = -2147483647L, alarm_last = 0;

/* Reminder queue, rebuilt from the visible calendar data when needed. */
static void reminder_reset(void)
{
    alarm_day = -2147483647L;
    free(alarms);
    alarms = NULL;
    nalarms = 0;
}

static void reminder_queue(long now, long day)
{
    Occ *old = occ;
    int oldno = no, i, m, max = 0;
    const char *p;
    char *end;
    long at;
    reminder_reset();
    alarm_day = day;
    {
        int found = 0;
        for (i = 0; i < ne; i++)
            if (!events[i].cancelled) {
                p = events[i].reminders;
                while (*p) {
                    m = (int) strtol(p, &end, 10);
                    if (end == p)
                        break;
                    found = 1;
                    if (m > max)
                        max = m;
                    if (!*end)
                        break;
                    p = end + 1;
                }
            }
        if (!found)
            return;
    }
    occ = NULL;
    no = 0;
    expand(day, day + max / 1440 + 3);
    for (i = 0; i < no; i++) {
        Event *e = &events[occ[i].event];
        p = e->reminders;
        while (*p) {
            m = (int) strtol(p, &end, 10);
            if (end == p)
                break;
            at = (occ[i].original.kind == 3 ? epoch(occ[i].original) : occ[i].when) - (long) m * 60L;
            if (at >= now && at < now + 2 * 86400L) {
                alarms = grow(alarms, (size_t)(nalarms + 1) * sizeof *alarms);
                alarms[nalarms].at = at;
                alarms[nalarms++].event = occ[i].event;
            }
            if (!*end)
                break;
            p = end + 1;
        }
    }
    free(occ);
    occ = old;
    no = oldno;
}

static void reminder_tick(void)
{
    long now = (long) time(NULL), day;
    int i, n = 0, last = -1;
    struct timeval delay;
    if (!reminders_on || now == alarm_last)
        return;
    if (!alarm_last || now < alarm_last)
        alarm_last = now - 1;
    day = localdate(now).day;
    if (day != alarm_day)
        reminder_queue(alarm_last, day);
    for (i = 0; i < nalarms; i++)
        if (alarms[i].at > alarm_last && alarms[i].at <= now) {
            n++;
            last = alarms[i].event;
        }
    alarm_last = now;
    if (n) {
        for (i = 0; i < 3; i++) {
            fputs("\007\033[?5h", stdout);
            fflush(stdout);
            delay.tv_sec = 0;
            delay.tv_usec = 120000;
            select(0, NULL, NULL, NULL, &delay);
            fputs("\033[?5l", stdout);
            fflush(stdout);
            delay.tv_sec = 0;
            delay.tv_usec = 120000;
            select(0, NULL, NULL, NULL, &delay);
        }
        snprintf(msg, sizeof msg, "Reminder%s: %s", n > 1 ? "s" : "", events[last].title);
        /* Terminal notification without changing current editor or event. */
        fprintf(stdout, "\0337\033[%d;1H\033[0;30;43m", rows);
        for (i = 0; msg[i] && i < cols - 1; i++) {
            unsigned char c = (unsigned char) msg[i];
            if (c >= 32 && c != 127)
                putchar(c);
        }
        fputs("\033[K\033[0m\0338", stdout);
        fflush(stdout);
        screen_invalidate();
    }
}

/* Progress feedback and terminal lifecycle. */
static long progress_ms(void)
{
    struct timeval t;
    gettimeofday(&t, NULL);
    return (long)(t.tv_sec % 1000000L) * 1000L + t.tv_usec / 1000L;
}

static void progress_tick(void)
{
    long now = progress_ms();
    if (now - spinner_start < 250 || now - spinner_last < 180)
        return;
    spinner_last = now;
    spinner_shown = 1;
    if (rawon) {
        fprintf(stdout, "\0337\033[%d;1H\033[0m Working %c \0338", rows, "|/-\\"[spinner_frame++ % 4]);
        fflush(stdout);
    } else if (isatty(2)) {
        fprintf(stderr, "\rLoading calendars %c", "|/-\\"[spinner_frame++ % 4]);
        fflush(stderr);
    }
}

static void progress_begin(void)
{
    spinner_start = spinner_last = progress_ms();
    spinner_shown = 0;
    calendar_progress = progress_tick;
}

static void progress_end(void)
{
    calendar_progress = NULL;
    if (spinner_shown) {
        if (rawon)
            screen_invalidate();
        else if (isatty(2)) {
            fputs("\r                      \r", stderr);
            fflush(stderr);
        }
    }
}

static void mouse_mode(int on)
{
    if (on == mouse_on)
        return;
    fputs(appearance_mouse_sequence(on, 0), stdout);
    mouse_on = on;
    fflush(stdout);
}

static void mouse_apply(void)
{
    mouse_mode(appearance_mouse_enabled(mouse_pref));
}

static void restore(void)
{
    if (rawon) {
        mouse_mode(0);
        tcsetattr(0, TCSAFLUSH, &saved);
        fputs("\033(B\033[0m\033[?7h\033[2J\033[H\033[?25h\033[?1049l", stdout);
        fflush(stdout);
        rawon = 0;
    }
}

static void sig(int n)
{
    if (n == SIGWINCH)
        resizeflag = 1;
    else
        stopflag = 1;
}

static int enterraw(void)
{
    static int registered;
    struct termios t;
    if (tcgetattr(0, &saved))
        return 0;
    t = saved;
    t.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
    t.c_iflag &= ~(IXON | ICRNL | INLCR);
    t.c_oflag &= ~OPOST;
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    if (tcsetattr(0, TCSAFLUSH, &t))
        return 0;
    rawon = 1;
    if (!registered) {
        atexit(restore);
        registered = 1;
    }
    signal(SIGWINCH, sig);
    signal(SIGTERM, sig);
    signal(SIGHUP, sig);
    signal(SIGINT, sig);
    fputs("\033[?1049h\033[?7l\033[?25l\033(B\033[2J", stdout);
    mouse_apply();
    return 1;
}

static void size(void)
{
    struct winsize w;
    if (!ioctl(1, TIOCGWINSZ, &w)) {
        if (w.ws_row)
            rows = w.ws_row;
        if (w.ws_col)
            cols = w.ws_col;
    }
    if (rows > 300)
        rows = 300;
    if (cols > 500)
        cols = 500;
    screen_resize(rows, cols);
    resizeflag = 0;
}

static int byte(int ms)
{
    unsigned char c;
    fd_set f;
    struct timeval t;
    int n;
    FD_ZERO(&f);
    FD_SET(0, &f);
    t.tv_sec = ms / 1000;
    t.tv_usec = (ms % 1000) * 1000;
    n = select(1, &f, NULL, NULL, ms < 0 ? NULL : &t);
    if (n <= 0)
        return -1;
    return read(0, &c, 1) == 1 ? c : -2;
}

/* Terminal input: keys, mouse reports and resize notifications. */
static int read_key(int paint)
{
    int c, a, b, n, u, v, w;
    char s[64];
    if (paint)
        screen_present();
    while (!stopflag) {
        if (resizeflag) {
            screen_hide();
            return RESIZE;
        }
        reminder_tick();
        if (main_wait && view >= 1 && view <= 4 && (long) time(NULL) / 60 != last_minute) {
            last_minute = (long) time(NULL) / 60;
            return RESIZE;
        }
        c = byte(250);
        if (c == -2) {
            stopflag = 1;
            return 3;
        }
        if (c < 0)
            continue;
        if (c == 12) {
            if (!paint || main_wait)
                return 12;
            screen_invalidate();
            screen_present();
            continue;
        }
        if (c != 27)
            return c;
        a = byte(50);
        if (a < 0)
            return 27;
        if (a != '[' && a != 'O')
            return ALT + a;
        n = 0;
        while (n < 62 && (b = byte(50)) >= 0) {
            s[n++] = (char) b;
            if ((b >= 'A' && b <= 'Z') || b == 'm' || b == '~')
                break;
        }
        s[n] = 0;
        if (!n)
            return 27;
        b = s[n - 1];
        if (a == '[' && s[0] == '<' && (b == 'M' || b == 'm')) {
            if (sscanf(s + 1, "%d;%d;%d", &u, &v, &w) == 3 && b == 'M' && !(u & 32)) {
                mb = u;
                mx = v;
                my = w;
                return MOUSE;
            }
            continue;
        }
        if (a == '[' && !strcmp(s, "M")) {
            u = byte(50);
            v = byte(50);
            w = byte(50);
            if (u >= 32 && v >= 33 && w >= 33 && (u & 3) != 3) {
                mb = u - 32;
                mx = v - 32;
                my = w - 32;
                return MOUSE;
            }
            continue;
        }
        if (b == 'Q' || !strcmp(s, "12~") || !strcmp(s, "[B"))
            return F2;
        if (b == 'H' || !strcmp(s, "1~") || !strcmp(s, "7~"))
            return HOME;
        if (b == 'F' || !strcmp(s, "4~") || !strcmp(s, "8~"))
            return END;
        if (b == 'A')
            return UP;
        if (b == 'B')
            return DOWN;
        if (b == 'C')
            return strstr(s, ";2") ? SHIFTRIGHT : RIGHT;
        if (b == 'D')
            return strstr(s, ";2") ? SHIFTLEFT : LEFT;
        if (b == 'Z')
            return BTAB;
        if (b == 'P' || !strcmp(s, "11~") || !strcmp(s, "[[A"))
            return F1;
        if (!strcmp(s, "21~"))
            return F10;
        if (b == 'R' || !strcmp(s, "13~"))
            return K_F3;
        if (b == 'S' || !strcmp(s, "14~"))
            return K_F4;
        if (!strcmp(s, "15~"))
            return K_F5;
        if (!strcmp(s, "17~"))
            return K_F6;
        if (!strcmp(s, "18~"))
            return K_F7;
        if (!strcmp(s, "19~"))
            return K_F8;
        if (!strcmp(s, "20~"))
            return K_F9;
        if (!strcmp(s, "23~"))
            return K_F11;
        if (!strcmp(s, "24~"))
            return K_F12;
        if (!strcmp(s, "5~"))
            return PGUP;
        if (!strcmp(s, "6~"))
            return PGDN;
        if (!strcmp(s, "3~"))
            return DEL;
        return 27;
    }
    return 3;
}

static int key(void)
{
    return read_key(1);
}

static int wheel(void)
{
    return (mb & 64) ? ((mb & 1) ? 1 : -1) : 0;
}

static int leftclick(void)
{
    return !(mb & 64) && !(mb & 32) && (mb & 3) == 0;
}

/* Paint to the logical surface only. Screen output is deferred to key(). */
static int dialog_role(int role)
{
    if (!dialog_mode)
        return role;
    if (role == C_NORMAL)
        return C_DIALOG;
    if (role == C_ACCENT)
        return C_DIALOG_ACCENT;
    if (role == C_DIM)
        return C_DIALOG_DIM;
    if (role == C_SELECT)
        return C_DIALOG_SEL;
    return role;
}

static void put(int r, int c, int w, int role, const char *s)
{
    if (r < 1 || r > rows || c < 1 || c >= cols || w < 1)
        return;
    if (c + w > cols)
        w = cols - c;
    screen_text(r, c + xoff, w, role_style(dialog_role(role)), s);
}

/* Calendar colour configuration and per-event rendering styles. */
static int colourid(const char *s)
{
    int i;
    for (i = 0; i < 8; i++)
        if (!strcasecmp(s, colour_names[i]))
            return i;
    return -1;
}

static void colourrule(const char *name, int colour)
{
    int i;
    char *copy;
    /* Last assignment wins, including a repeated key after a name rule. */
    for (i = 0; i < ncolour; i++)
        if (!strcmp(colour_rules[i].name, name)) {
            copy = colour_rules[i].name;
            memmove(colour_rules + i, colour_rules + i + 1, (size_t)(ncolour - i - 1) * sizeof *colour_rules);
            colour_rules[ncolour - 1].name = copy;
            colour_rules[ncolour - 1].colour = colour;
            return;
        }
    colour_rules = grow(colour_rules, (ncolour + 1) * sizeof *colour_rules);
    colour_rules[ncolour].name = dupstr(name);
    colour_rules[ncolour++].colour = colour;
}

static void colourrules_free(void)
{
    int i;
    for (i = 0; i < ncolour; i++)
        free(colour_rules[i].name);
    free(colour_rules);
    colour_rules = NULL;
    ncolour = 0;
}

static int local_config_path(char *p, size_t cap)
{
    const char *home = getenv("HOME"), *local = getenv("ODDCAL_CONFIG");
    int n = local && *local ? snprintf(p, cap, "%s", local) : snprintf(p, cap, "%s/.oddcalrc", home ? home : ".");
    return n >= 0 && (size_t) n < cap;
}

/* Update only the selected path's colour rule. Preserve every other byte,
 * respect a symlinked rc file, and replace atomically in the same directory. */
static int preference_key(const char *s, const char *name)
{
    const char *e, *v;
    size_t n;
    if (!s)
        return 0;
    while (isspace((unsigned char) *s))
        s++;
    v = strchr(s, '=');
    if (!v)
        return 0;
    e = v;
    while (e > s && isspace((unsigned char) e[-1]))
        e--;
    n = (size_t)(e - s);
    return n == strlen(name) && !memcmp(s, name, n);
}

static int preference_save(const char *name, const char *value)
{
    char path[4096], target[4096], tmp[4096];
    struct stat before, now;
    FILE *in = NULL, *out = NULL;
    Buf line = { 0, 0, 0 };
    int exists = 0, fd = -1, c, ok = 1, last = '\n';
    if (!*name || strpbrk(name, "=\r\n") || isspace((unsigned char) name[strlen(name) - 1]) || strlen(name) + strlen(value) + 4 >= 4096 || strpbrk(value, "\r\n")
        || !local_config_path(path, sizeof path))
        return 0;
    if (lstat(path, &before) == 0) {
        if (!realpath(path, target) || stat(target, &before) || !S_ISREG(before.st_mode))
            return 0;
        exists = 1;
        in = fopen(target, "rb");
        if (!in)
            return 0;
    } else {
        if (errno != ENOENT)
            return 0;
        strcpy(target, path);
    }
    if (snprintf(tmp, sizeof tmp, "%s.oddcal-XXXXXX", target) >= (int) sizeof tmp)
        goto failed;
    fd = mkstemp(tmp);
    if (fd < 0)
        goto failed;
    if (exists && fchmod(fd, before.st_mode & 0777))
        goto failed;
    out = fdopen(fd, "wb");
    if (!out)
        goto failed;
    while (in && (c = fgetc(in)) != EOF) {
        char ch = (char) c;
        add(&line, &ch, 1);
        if (c != '\n')
            continue;
        if (!preference_key(line.s, name)) {
            if (fwrite(line.s, 1, line.n, out) != line.n)
                ok = 0;
            last = c;
        }
        line.n = 0;
        line.s[0] = 0;
    }
    if (in && ferror(in))
        ok = 0;
    if (line.n && !preference_key(line.s, name)) {
        if (fwrite(line.s, 1, line.n, out) != line.n)
            ok = 0;
        last = (unsigned char) line.s[line.n - 1];
    }
    if (last != '\n' && fputc('\n', out) == EOF)
        ok = 0;
    if (fprintf(out, "%s = %s\n", name, value) < 0)
        ok = 0;
    if (fflush(out) || fsync(fd))
        ok = 0;
    if (fclose(out))
        ok = 0;
    out = NULL;
    fd = -1;
    if (in) {
        if (fclose(in))
            ok = 0;
        in = NULL;
    }
    if (exists) {
        if (stat(target, &now) || now.st_dev != before.st_dev || now.st_ino != before.st_ino || now.st_size != before.st_size
            || now.st_mtime != before.st_mtime)
            ok = 0;
        if (ok && rename(tmp, target))
            ok = 0;
    } else if (ok && link(tmp, target))
        ok = 0;
    /* do not replace a newly-created rc */
    unlink(tmp);
    free(line.s);
    return ok;
failed:
    if (in)
        fclose(in);
    if (out)
        fclose(out);
    else if (fd >= 0)
        close(fd);
    if (fd >= 0)
        unlink(tmp);
    free(line.s);
    return 0;
}

static int colour_save(const char *name, int colour)
{
    char keyname[4096];
    if (snprintf(keyname, sizeof keyname, "colour.%s", name) >= (int) sizeof keyname) return 0;
    return preference_save(keyname, colour_names[colour]);
}

static void colours_apply(void)
{
    int i, j;
    unsigned long h;
    const char *p, *base;
    calendar_valid = 0;
    for (i = 0; i < nc; i++) {
        h = 0;
        for (p = cals[i].name; *p; p++)
            h = h * 33 + (unsigned char) *p;
        cals[i].colour = (int)(h % 6) + 1;
        base = strrchr(cals[i].path, '/');
        base = base ? base + 1 : cals[i].path;
        for (j = 0; j < ncolour; j++)
            if (!strcmp(colour_rules[j].name, cals[i].name) || !strcmp(colour_rules[j].name, cals[i].path) || !strcmp(colour_rules[j].name,
                base))
                cals[i].colour = colour_rules[j].colour;
    }
}

static void eventput(int r, int c, int w, int oi, int selected, const char *s)
{
    int colour = 0;
    char b[2048];
    if (r < 1 || r > rows || c < 1 || c >= cols || w < 1)
        return;
    if (c + w > cols)
        w = cols - c;
    if (oi >= 0)
        hitadd(c, r, w, 1, HIT_EVENT, oi, hitday);
    if (oi >= 0)
        colour = cals[files[events[occ[oi].event].file].calendar].colour;
    if (!use_colours || !colour || theme == 4) {
        screen_text(r, c + xoff, w, selected ? bold_role_style(C_SELECT) : role_style(weekday(hitday) >= 5 ? C_WEEKEND : C_WEEKDAY), s);
        return;
    }
    if (selected) {
        snprintf(b, sizeof b, ">%s", s);
        s = b;
    }
    /* Calendar colours share the retained screen's style table. */
    screen_text(r, c + xoff, w, event_style(colour, selected), s);
}

/* The marker belongs only on the first row; selection belongs to the block. */
static void blockput(int r, int c, int w, int oi, int selected, int marked, const char *s)
{
    int colour, style;
    char b[2048];
    if (r < 1 || r > rows || c < 1 || c >= cols || w < 1)
        return;
    if (c + w > cols)
        w = cols - c;
    hitadd(c, r, w, 1, HIT_EVENT, oi, hitday);
    colour = cals[files[events[occ[oi].event].file].calendar].colour;
    style = use_colours && colour && theme != 4 ? event_style(colour, selected) : selected ? bold_role_style(C_BAR)
        : role_style(C_SELECT);
    if (marked) {
        snprintf(b, sizeof b, ">%s", s);
        s = b;
    }
    screen_text(r, c + xoff, w, style, s);
}

static void clearrow(int r, int role)
{
    if (r < 1 || r > rows)
        return;
    if (xoff || cols != physcols)
        put(r, 1, cols - 1, role, "");
    else
        screen_text(r, 1, cols, role_style(role), "");
}

/* NULL mask means all calendars. Keep the single-calendar index only as
 * a convenience for default write targets and the status line. */
/* Calendar filtering, displayed date range and selection identity. */
static int calendar_selected(int ci)
{
    return !calmask || calmask[ci];
}

static void calendar_selection_update(void)
{
    int i;
    calcount = 0;
    calfilter = -1;
    if (calmask) {
        for (i = 0; i < nc; i++)
            if (calmask[i]) {
                calcount++;
                calfilter = i;
            }
        if (calcount == nc) {
            free(calmask);
            calmask = NULL;
        }
    } else
        calcount = nc;
    if (!calmask || calcount != 1)
        calfilter = -1;
    calendar_valid = 0;
}

static int calid(const char *name)
{
    int i, n = 0, j = -1;
    const char *b;
    if (!name)
        return nc == 1 ? 0 : -1;
    for (i = 0; i < nc; i++) {
        b = strrchr(cals[i].path, '/');
        b = b ? b + 1 : cals[i].path;
        if (!strcmp(name, cals[i].path) || !strcmp(name, cals[i].name) || !strcmp(name, b)) {
            n++;
            j = i;
        }
    }
    return n == 1 ? j : -1;
}

/* Explicit preference is independent of the active view and last write.
 * A bad setting must never silently redirect a new event. */
static int configured_calendar(void)
{
    int i = calid(preferred_calendar);
    return i >= 0 && cals[i].writable ? i : -1;
}

static int default_calendar(void)
{
    int i;
    if (*preferred_calendar)
        return configured_calendar();
    if (calfilter >= 0 && cals[calfilter].writable)
        return calfilter;
    if (writecal >= 0 && writecal < nc && calendar_selected(writecal) && cals[writecal].writable)
        return writecal;
    for (i = 0; i < nc; i++)
        if (calendar_selected(i) && cals[i].writable)
            return i;
    for (i = 0; i < nc; i++)
        if (cals[i].writable)
            return i;
    return -1;
}

static int visible(int i)
{
    Event *e = &events[occ[i].event];
    return calendar_selected(files[e->file].calendar) && query_all(search, e->title, e->location, e->notes);
}

static void bounds(void)
{
    int y, m, d;
    lo = focus;
    hi = lo + span[view];
    if (view == 3 || view == 4) {
        lo = focus - weekday(focus);
        hi = lo + span[view];
    }
    if (view == 6) {
        ymd(focus, &y, &m, &d);
        lo = civil(y, 1, 1);
        hi = civil(y + 1, 1, 1);
        return;
    }
    if (view == 5) {
        ymd(focus, &y, &m, &d);
        lo = civil(y, m, 1);
        lo -= weekday(lo);
        hi = civil(y, m, monthdays(y, m)) + 1;
        hi += (7 - weekday(hi)) % 7;
    }
}

static int grouped(void)
{
    return view == 0 || ((view >= 1 && view <= 4) && cols < 18) || (view == 5 && cols < 29);
}

static void rebuild(void)
{
    int i;
    long d, a, b;
    calendar_valid = 0;
    bounds();
    progress_begin();
    expand(lo, hi);
    progress_end();
    if (view == 6) {
        memset(yearmarks, 0, sizeof yearmarks);
        for (i = 0; i < no; i++)
            if (visible(i)) {
                a = occ[i].day < lo ? lo : occ[i].day;
                b = occ[i].last >= hi ? hi - 1 : occ[i].last;
                for (d = a; d <= b; d++)
                    yearmarks[d - lo] = 1;
            }
    }
    free(list);
    list = NULL;
    nlist = 0;
    for (i = 0; i < no; i++)
        if (visible(i) && (grouped() || hit(&occ[i], focus))) {
            list = grow(list, (nlist + 1) * sizeof *list);
            list[nlist++] = i;
        }
    if (sel >= nlist)
        sel = nlist - 1;
    if (sel < 0)
        sel = 0;
}

typedef struct {
    char *uid, *path;
    Date orig, rid;
    int valid;
} Selection;

static Selection remember(int oi)
{
    Selection a;
    memset(&a, 0, sizeof a);
    if (oi >= 0 && oi < no) {
        Event *e = &events[occ[oi].event];
        a.uid = dupstr(e->uid);
        a.path = dupstr(files[e->file].path);
        a.orig = occ[oi].original;
        a.rid = e->rid;
        a.valid = 1;
    }
    return a;
}

static Selection remember_selected(void)
{
    return remember(nlist && sel >= 0 && sel < nlist ? list[sel] : -1);
}

static void select_identity(Selection *a)
{
    int i;
    sel = 0;
    if (a->valid)
        for (i = 0; i < nlist; i++) {
            Occ *o = &occ[list[i]];
            Event *e = &events[o->event];
            if (!strcmp(e->uid, a->uid) && !strcmp(files[e->file].path, a->path) && samewall(o->original, a->orig)
                && (e->rid.kind < 0 ? a->rid.kind < 0 : samewall(e->rid, a->rid))) {
                sel = i;
                break;
            }
        }
    free(a->uid);
    free(a->path);
    a->valid = 0;
}

static void rebuild_keep(void)
{
    Selection a = remember_selected();
    rebuild();
    select_identity(&a);
}

/* Calendar rendering: headers, agenda, grids and time-positioned blocks. */
static void clockstr(int secs, char *s)
{
    if (secs < 0)
        strcpy(s, "All day");
    else
        sprintf(s, "%02d:%02d", secs / 3600, secs / 60 % 60);
}

static const char *repeat_mark(const Event *e)
{
    if (!*e->rule && !(e->rd && *e->rd))
        return "";
    return !ascii && wcwidth((wchar_t) 0x21bb) == 1 ? " \342\206\273" : " [R]";
}

static void eventline(int i, long d, char *s, size_t cap, int compact)
{
    Occ *o = &occ[i];
    Event *e = &events[o->event];
    char t[16], z[16];
    clockstr(o->day < d ? -1 : o->sec, t);
    clockstr(o->last > d ? 86400 : o->endsec, z);
    if (compact)
        snprintf(s, cap, "%s %s%s", o->sec < 0 ? "*" : o->day < d ? "<" : t, e->title, repeat_mark(e));
    else if (o->sec < 0 || o->day < d)
        snprintf(s, cap, "%-7s %s%s", o->sec < 0 ? "All day" : "Cont.", e->title, repeat_mark(e));
    else
        snprintf(s, cap, "%s-%s %s%s", t, z, e->title, repeat_mark(e));
}

static void header(void)
{
    char b[512], d[24], e[24], cs[80];
    const char *label;
    daystr(focus, d);
    daystr(hi - 1, e);
    clearrow(1, C_BAR);
    snprintf(b, sizeof b, " Oddcal 0.9pl9  |  %s  |  %s", views[view], d);
    put(1, 1, cols - 1, C_BAR, b);
    put(1, 2, 13, C_APP_NAME, "Oddcal 0.9pl9");
    clearrow(2, C_MENU);
    put(2, 1, cols - 1, C_MENU, " File  Event  View  Options  Help ");
    put(2, 2, 1, C_PULL_HOT, "F");
    put(2, 8, 1, C_PULL_HOT, "E");
    put(2, 15, 1, C_PULL_HOT, "V");
    put(2, 21, 1, C_PULL_HOT, "O");
    put(2, 30, 1, C_PULL_HOT, "H");
    clearrow(3, C_ACCENT);
    if (!calmask)
        label = "All calendars";
    else if (!calcount)
        label = "No calendars";
    else if (calfilter >= 0)
        label = cals[calfilter].name;
    else {
        snprintf(cs, sizeof cs, "%d of %d calendars", calcount, nc);
        label = cs;
    }
    snprintf(b, sizeof b, " %s %s [%s]%s", weekdays[weekday(focus)], d, label, readonly ? " RO" : "");
    put(3, 1, cols - 1, C_ACCENT, b);
}

static int titleend(const char *, int, int);
static int titlenext(const char *, int);
/* Measure and paint an agenda entry with the same wrap widths. Reserve a
 * marker column on every row so selecting an event never reflows its title.
 * A positive row paints; row zero only counts, stopping at the pane budget. */
static int agenda_entry(int oi, long day, int width, int maxrows, int row, int selected)
{
    Occ *o = &occ[oi];
    Event *e = &events[o->event];
    const char *text = e->title;
    char prefix[32], t[16], z[16], shorttext[512], part[512], *owned = NULL, *line;
    int indent, tw, p = 0, ep, n = 0, style = 0, colour, done = 0;
    size_t len;
    if (width < 1 || maxrows < 1)
        return 1;
    clockstr(o->day < day ? -1 : o->sec, t);
    clockstr(o->last > day ? 86400 : o->endsec, z);
    if (cols < 42)
        snprintf(prefix, sizeof prefix, "%s ", o->sec < 0 ? "*" : o->day < day ? "<" : t);
    else if (o->sec < 0 || o->day < day)
        snprintf(prefix, sizeof prefix, "%-7s ", o->sec < 0 ? "All day" : "Cont.");
    else
        snprintf(prefix, sizeof prefix, "%s-%s ", t, z);
    indent = 1 + (int) strlen(prefix);
    if (width - indent < 2) {
        prefix[0] = 0;
        indent = width > 2 ? 1 : 0;
    }
    tw = width - indent;
    if (*e->rule || (e->rd && *e->rd)) {
        len = strlen(text) + strlen(repeat_mark(e)) + 1;
        owned = len > sizeof shorttext ? grow(NULL, len) : NULL;
        line = owned ? owned : shorttext;
        snprintf(line, len, "%s%s", text, repeat_mark(e));
        text = line;
    }
    if (row) {
        colour = cals[files[e->file].calendar].colour;
        style = use_colours && colour && theme != 4 ? event_style(colour, selected) : selected ? bold_role_style(C_SELECT)
            : role_style(weekday(day) >= 5 ? C_WEEKEND : C_WEEKDAY);
    }
    while (n < maxrows) {
        ep = titleend(text, p, tw);
        done = !text[ep];
        if (row) {
            int r = row + n;
            screen_text(r, 2 + xoff, width, style, "");
            if (n == 0) {
                if (indent)
                    screen_text(r, 2 + xoff, 1, style, selected ? ">" : " ");
                if (*prefix)
                    screen_text(r, 3 + xoff, indent - 1, style, prefix);
            }
            len = (size_t)(ep - p);
            line = len >= sizeof part ? grow(NULL, len + 1) : part;
            memcpy(line, text + p, len);
            line[len] = 0;
            screen_text(r, 2 + xoff + indent, tw, style, line);
            if (line != part)
                free(line);
            if (!done && n + 1 == maxrows && width >= 4)
                screen_text(r, 2 + xoff + width - 3, 3, style, "...");
        }
        n++;
        if (done)
            break;
        p = titlenext(text, ep);
    }
    if (row)
        hitadd(2, row, width, n, HIT_EVENT, oi, day);
    free(owned);
    return n + (done ? 0 : 1);
}

static long agenda_day(int j)
{
    long d = occ[list[j]].day;
    return grouped() ? (d < lo ? lo : d) : focus;
}

static void agenda(int start, int end)
{
    int j, r = start, first = sel, width = cols - 3, used = 0, room = end - start + 1, lines, heading, group = grouped();
    long prev = -999999, d, next = -999999;
    char s[64], ds[32];
    if (!nlist) {
        put(start, 2, width, C_DIM, "No events in this view.");
        return;
    }
    if (width < 1 || room < 1)
        return;
    /* Count visual rows, not events. When possible fit the selected event
     * in its entirety, with complete preceding entries and date headings. */
    for (j = sel; j >= 0; j--) {
        d = agenda_day(j);
        /* Earlier day groups need a heading and a separator before the next group. */
        heading = group && d != next ? (j == sel ? 1 : 2) : 0;
        if (room - used - heading < 1)
            break;
        lines = agenda_entry(list[j], d, width, room - used - heading, 0, 0);
        if (used + lines + heading > room)
            break;
        used += lines + heading;
        first = j;
        next = d;
    }
    for (j = first; j < nlist && r <= end; j++) {
        d = agenda_day(j);
        if (group && d != prev && j != first) {
            /* Keep the separator out of hit testing and never leave a
             * stranded heading at the bottom of the pane. */
            if (end - r < 2) break;
            put(r++, 2, width, C_NORMAL, "");
        }
        if (group && d != prev && r < end) {
            daystr(d, ds);
            snprintf(s, sizeof s, "%s  %s", weekdays[weekday(d)], ds);
            put(r++, 2, width, weekday(d) >= 5 ? C_WEEKEND_HEAD : C_WEEKDAY_HEAD, s);
            prev = d;
        } else if (group && d != prev && j != sel)
            break;
        lines = agenda_entry(list[j], d, width, end - r + 1, r, j == sel);
        r += lines;
    }
}

static void horizontal(int, int, int);

static int weekend(long d)
{
    return weekday(d) >= 5;
}

static void day_area(int y, int x, int w, int h, int weekend_day)
{
    int r, c, i;
    for (r = y; r < y + h && r <= sh; r++)
        for (c = x + xoff; c < x + xoff + w && c <= sw; c++) {
            i = (r - 1) * sw + c - 1;
            if (surface[i].style == role_style(C_NORMAL))
                surface[i].style = (unsigned short) role_style(weekend_day ? C_WEEKEND : C_WEEKDAY);
            else if (surface[i].style == role_style(C_DIM))
                surface[i].style = (unsigned short) role_style(weekend_day ? C_WEEKEND_GRID : C_WEEKDAY_GRID);
        }
}

static void grid(int start, int end)
{
    int nd = (int)(hi - lo), ncol, ngroup, w, h, g, k, r, c, j, n, shown, count, y, m, d, role;
    long day;
    char s[1024], ds[24];
    int month = view == 5 || view == 4;
    if (view == 5 || view == 4)
        ncol = 7;
    else
        ncol = nd;
    if (cols < ncol * 12 && !month) {
        agenda(start, end);
        return;
    }
    if (month && cols < 29) {
        agenda(start, end);
        return;
    }
    ngroup = (nd + ncol - 1) / ncol;
    w = (cols - 1) / ncol;
    h = (end - start + 1 - (view == 4 ? 1 : 0)) / ngroup;
    if (h < 1) {
        agenda(start, end);
        return;
    }
    for (g = 0; g < ngroup; g++)
        for (k = 0; k < ncol; k++) {
            day = lo + g * ncol + k;
            if (day >= hi)
                continue;
            c = 1 + k * w;
            r = start + g * h + (view == 4 ? g : 0);
            hitday = day;
            hitadd(c, r, w - 1, h, HIT_DAY, -1, day);
            ymd(day, &y, &m, &d);
            day_area(r, c, w - 1, h, weekend(day));
            role = day == focus ? C_SELECT : day == today().day ? C_BAR : weekend(day) ? C_WEEKEND_HEAD : C_WEEKDAY_HEAD;
            if (w >= 12) {
                daystr(day, ds);
                snprintf(s, sizeof s, "%s %s", weekdays[weekday(day)], ds + 5);
            } else
                sprintf(s, "%s %d", weekdays[weekday(day)], d);
            count = 0;
            for (j = 0; j < no; j++)
                if (hit(&occ[j], day) && visible(j))
                    count++;
            if (w < 9 && count)
                sprintf(s, "%2d%c", d, day == focus ? '*' : '+');
            put(r, c, w - 1, role, s);
            shown = 0;
            n = h - 1;
            for (j = 0; j < no && shown < n; j++)
                if (hit(&occ[j], day) && visible(j)) {
                    eventline(j, day, s, sizeof s, 1);
                    if (shown == n - 1 && count > n) {
                        snprintf(s, sizeof s, "+%d more", count - shown);
                        put(r + 1 + shown, c, w - 1, C_ACCENT, s);
                    } else
                        eventput(r + 1 + shown, c, w - 1, j, day == focus && nlist && list[sel] == j, s);
                    shown++;
                }
            if (h == 1 && count) {
                sprintf(s, "%d+%d", d, count);
                put(r, c, w - 1, role, s);
            }
        }
    if (view == 4 && h > 0) {
        horizontal(start + h, 1, cols - 1);
        put(start + h, 1, 8, C_BAR, " Week 2 ");
    }
}

static int artmode(void)
{
    return appearance_mode(borders, !ascii && wcwidth((wchar_t) 0x2500) == 1);
}

static void art(int r, int c, int n, char ch, int role)
{
    int mode = artmode();
    if (r < 1 || r > rows || c < 1 || c >= cols || n < 1)
        return;
    if (n > cols - c)
        n = cols - c;
    if (mode == BORDER_VT100) {
        char acs[2];
        acs[0] = ch;
        acs[1] = 0;
        screen_art(r, c + xoff, n, role_style(role), acs, 1);
    } else
        screen_art(r, c + xoff, n, role_style(role), appearance_glyph(ch, mode), 0);
}

static void horizontal(int row, int col, int width)
{
    art(row, col, width, 'q', C_DIM);
}

static void titlepaint(const char *, int, int, int, int, int, int, int, int);

static void schedule(int start, int end)
{
    int nd = (int)(hi - lo), ncol, groups, g, k, h, r, c, w, shown, firstcol, avail, axis = 6;
    int j, alldays, maxall, band, body, bodytop, begin = 8 * 60, finish = 18 * 60, early = 1440, late = 0;
    int a, b, fr, lr, n, lanewidth, lanesfit, lane, ww, xx, moved, z, hidden;
    int selected = nlist ? list[sel] : -1, any = 0, focusidx = (int)(focus - lo);
    long d;
    char s[1024], ds[24], timebuf[16];
    Block *blocks = NULL;
    int *over = NULL;
    ncol = view == 4 || view == 5 ? 7 : nd;
    groups = (nd + ncol - 1) / ncol;
    if (view == 5 && ((end - start + 1) / groups < 11 || cols < 7 * 10 + 6)) {
        grid(start, end);
        return;
    }
    if (cols < 18 || end - start < 5) {
        agenda(start, end);
        return;
    }
    avail = cols - axis - 1;
    shown = avail / 10;
    if (shown < 1)
        shown = 1;
    if (shown > ncol)
        shown = ncol;
    firstcol = (focusidx % ncol / shown) * shown;
    if (firstcol + shown > ncol)
        firstcol = ncol - shown;
    h = (end - start + 1 - (view == 4 ? 1 : 0)) / groups;
    if (h < 6) {
        grid(start, end);
        return;
    }
    for (j = 0; j < no; j++)
        if (visible(j) && occ[j].sec >= 0 && occ[j].last >= lo && occ[j].day < hi) {
            a = occ[j].day < lo ? 0 : occ[j].sec / 60;
            b = occ[j].last > occ[j].day ? 1440 : (occ[j].endsec + 59) / 60;
            if (occ[j].last > occ[j].day)
                a = 0;
            if (a < early)
                early = a;
            if (b > late)
                late = b;
            any = 1;
        }
    if (any) {
        if (early < begin)
            begin = early / 60 * 60;
        if (late > finish)
            finish = (late + 59) / 60 * 60;
    }
    {
        Date now = today();
        if (now.day >= lo && now.day < hi) {
            int minute = now.sec / 60;
            if (minute < begin)
                begin = minute / 60 * 60;
            if (minute >= finish)
                finish = (minute / 60 + 1) * 60;
        }
    }
    if (h >= 30) {
        begin = 0;
        finish = 1440;
    }
    if (begin < 0)
        begin = 0;
    if (finish > 1440)
        finish = 1440;
    for (g = 0; g < groups; g++) {
        r = start + g * h + (view == 4 ? g : 0);
        maxall = 0;
        /* The axis header already names each week; keep the divider plain. */
        if (view == 4 && g)
            horizontal(r - 1, 1, cols - 1);
        for (k = 0; k < shown; k++) {
            d = lo + g * ncol + firstcol + k;
            alldays = 0;
            for (j = 0; j < no; j++)
                if (visible(j) && hit(&occ[j], d) && occ[j].sec < 0)
                    alldays++;
            if (alldays > maxall)
                maxall = alldays;
        }
        band = maxall;
        if (band > h / 5)
            band = h / 5;
        if (band > 5)
            band = 5;
        if (band < 1)
            band = 1;
        bodytop = r + band + 2;
        body = h - band - 2;
        if (body < 1)
            continue;
        put(r, 1, axis, C_BAR, view == 4 ? (g ? "Week 2" : "Week 1") : shown < ncol ? "Dates" : "Time");
        put(r + 1, 1, axis, C_ACCENT, "All");
        horizontal(r + band + 1, 1, cols - 1);
        /* Label exact hour ticks, quantised to their screen row. On a
         * compressed panel show every second/third hour as needed. */
        {
            int step = (finish - begin + body * 60 - 1) / (body * 60);
            if (step < 1)
                step = 1;
            for (a = begin; a < finish; a += step * 60) {
                z = (int)((long)(a - begin) * body / (finish - begin));
                if (z >= body)
                    z = body - 1;
                clockstr(a * 60, timebuf);
                put(bodytop + z, 1, axis - 1, C_DIM, timebuf);
                if (body >= 12)
                    horizontal(bodytop + z, axis + 1, cols - axis - 2);
            }
        }
        for (k = 0; k < shown; k++) {
            d = lo + g * ncol + firstcol + k;
            if (d >= hi)
                continue;
            c = axis + 1 + k * avail / shown;
            w = (k + 1) * avail / shown - k * avail / shown;
            hitday = d;
            hitadd(c, r, w - 1, h, HIT_DAY, -1, d);
            daystr(d, ds);
            snprintf(s, sizeof s, "%s %s", weekdays[weekday(d)], ds + 5);
            day_area(r, c, w - 1, h, weekend(d));
            put(r, c, w - 1, d == focus ? C_SELECT : d == today().day ? C_BAR : weekend(d) ? C_WEEKEND_HEAD : C_WEEKDAY_HEAD,
                s);
            if (view <= 4) {
                int step = (finish - begin + body * 60 - 1) / (body * 60);
                if (step < 1)
                    step = 1;
                for (z = 0; z < body; z++) {
                    int minute = begin + (int)((long) z * (finish - begin) / body);
                    int tick;
                    minute = (minute / 15) * 15;
                    for (tick = begin; tick < finish; tick += step * 60)
                        if ((long)(tick - begin) * body / (finish - begin) == z) {
                            minute = tick;
                            break;
                        }
                    hitadd(c, bodytop + z, w - 1, 1, HIT_TIME, minute, d);
                }
            }
            if (d == today().day) {
                Date now = today();
                int minute = now.sec / 60;
                if (minute >= begin && minute < finish) {
                    z = (int)((long)(minute - begin) * body / (finish - begin));
                    clockstr(now.sec, timebuf);
                    put(bodytop + z, 1, axis - 1, C_WEEKEND_HEAD, timebuf);
                    put(bodytop + z, c, w - 1, C_WEEKEND_HEAD, "-- now --");
                }
            }
            if (w > 1 && k + 1 < shown)
                for (z = 1; z < h; z++)
                    art(r + z, c + w - 1, 1, 'x', C_DIM);
            alldays = 0;
            for (j = 0; j < no; j++)
                if (visible(j) && hit(&occ[j], d) && occ[j].sec < 0)
                    alldays++;
            z = 0;
            for (j = 0; j < no && z < band; j++)
                if (visible(j) && hit(&occ[j], d) && occ[j].sec < 0) {
                    if (z == band - 1 && alldays > band) {
                        snprintf(s, sizeof s, "+%d all-day", alldays - z);
                        put(r + 1 + z, c, w - 1, C_ACCENT, s);
                    } else
                        eventput(r + 1 + z, c, w - 1, j, j == selected, events[occ[j].event].title);
                    z++;
                }
            n = 0;
            for (j = 0; j < no; j++)
                if (visible(j) && hit(&occ[j], d) && occ[j].sec >= 0) {
                    a = occ[j].day < d ? 0 : occ[j].sec / 60;
                    b = occ[j].last > d ? 1440 : (occ[j].endsec + 59) / 60;
                    if (a < begin)
                        a = begin;
                    if (b > finish)
                        b = finish;
                    if (a > finish || b < begin)
                        continue;
                    fr = (int)((long)(a - begin) * body / (finish - begin));
                    lr = (int)(((long)(b - begin) * body + finish - begin - 1) / (finish - begin));
                    if (fr >= body)
                        fr = body - 1;
                    if (fr < 0)
                        fr = 0;
                    if (lr <= fr)
                        lr = fr + 1;
                    if (lr > body)
                        lr = body;
                    blocks = grow(blocks, (n + 1) * sizeof *blocks);
                    blocks[n].id = j;
                    blocks[n].first = fr;
                    blocks[n].last = lr;
                    n++;
                }
            lanes(blocks, n);
            over = grow(over, (size_t) body * sizeof *over);
            memset(over, 0, (size_t) body * sizeof *over);
            for (j = 0; j < n; j++) {
                Block *v = &blocks[j];
                lanesfit = (w - 1) / 5;
                if (lanesfit < 1)
                    lanesfit = 1;
                if (lanesfit > v->lanes)
                    lanesfit = v->lanes;
                lane = v->lane;
                hidden = v->lanes > lanesfit;
                /* reserve rightmost lane for overflow if feasible */
                if (hidden && lanesfit > 1)
                    lanesfit--;
                moved = -1;
                if (hidden) {
                    for (z = v->group; z < n && blocks[z].group == v->group; z++)
                        if (blocks[z].id == selected && blocks[z].lane >= lanesfit)
                            moved = blocks[z].lane;
                }
                if (moved >= 0) {
                    if (lane == moved)
                        lane = lanesfit - 1;
                    else if (lane == lanesfit - 1)
                        lane = moved;
                }
                if (lane >= lanesfit) {
                    for (z = v->first; z < v->last; z++)
                        over[z]++;
                    continue;
                }
                lanewidth = (w - 1 - (hidden && w > 7 ? 3 : 0));
                xx = c + lane * lanewidth / lanesfit;
                ww = (lane + 1) * lanewidth / lanesfit - lane * lanewidth / lanesfit;
                if (ww > 2 && lanesfit > 1)
                    ww--;
                if (ww < 1)
                    ww = 1;
                {
                    Event *ev = &events[occ[v->id].event];
                    char *text, *part;
                    int p = 0, ep, limit, marked;
                    char saved;
                    size_t length = strlen(ev->title) + strlen(ev->notes) + 32;
                    text = grow(NULL, length);
                    if (ww >= 8) {
                        clockstr(occ[v->id].sec, timebuf);
                        snprintf(text, length, "%s %s", occ[v->id].day < d ? "<" : timebuf, ev->title);
                    } else
                        strcpy(text, ev->title);
                    if (*ev->notes) {
                        strcat(text, "\n");
                        strcat(text, ev->notes);
                    }
                    for (z = v->first; z < v->last; z++) {
                        marked = z == v->first && v->id == selected;
                        limit = ww - (marked && ww > 1 ? 1 : 0);
                        ep = titleend(text, p, limit);
                        part = text + p;
                        saved = text[ep];
                        text[ep] = 0;
                        blockput(bodytop + z, xx, ww, v->id, v->id == selected, marked, part);
                        text[ep] = saved;
                        p = titlenext(text, ep);
                    }
                    free(text);
                }
            }
            for (z = 0; z < body; z++)
                if (over[z]) {
                    snprintf(s, sizeof s, "+%d", over[z]);
                    put(bodytop + z, c + w - 1 - (w > 7 ? 3 : 2), w > 7 ? 3 : 2, C_ACCENT, s);
                }
        }
    }
    free(blocks);
    free(over);
}

static void detail(int r, int end)
{
    char s[1024], a[16], b[16];
    Event *e;
    Occ *o;
    int p = 0, ep, w = cols - 3;
    if (!nlist || r > end || w < 1)
        return;
    o = &occ[list[sel]];
    e = &events[o->event];
    clearrow(r, C_BAR);
    if (o->sec < 0)
        strcpy(a, "All day");
    else
        clockstr(o->sec, a);
    if (o->sec >= 0) {
        clockstr(o->endsec, b);
        snprintf(s, sizeof s, " %d/%d  %s-%s  [%s]", sel + 1, nlist, a, b, cals[files[e->file].calendar].name);
    } else
        snprintf(s, sizeof s, " %d/%d  %s  [%s]", sel + 1, nlist, a, cals[files[e->file].calendar].name);
    put(r++, 1, cols - 1, C_BAR, s);
    while (r <= end) {
        ep = titleend(e->title, p, w);
        titlepaint(e->title + p, r++, 2, w, 1, 0, C_NORMAL, 0, -1);
        if (!e->title[ep])
            break;
        p = titlenext(e->title, ep);
    }
    if (r <= end && *e->location) {
        snprintf(s, sizeof s, "Location: %s", e->location);
        put(r++, 2, w, C_NORMAL, s);
    }
    if (r <= end && *e->notes)
        titlepaint(e->notes, r, 2, w, end - r + 1, 0, C_DIM, 0, -1);
}

static void inspector(int, int, int, int, int);
static const char *monthnames[] = {
    "January",
    "February",
    "March",
    "April",
    "May",
    "June",
    "July",
    "August",
    "September",
    "October",
    "November",
    "December"
};

static void minimonth(int row, int col, int width, int y, int m)
{
    int i, j, day, x, role;
    long first = civil(y, m, 1), d, now = today().day;
    char s[80];
    if (width < 20)
        return;
    snprintf(s, sizeof s, "%s %d", monthnames[m - 1], y);
    put(row, col, width, C_BAR, s);
    put(row + 1, col, 20, C_ACCENT, "Mo Tu We Th Fr Sa Su");
    for (i = 0; i < 6; i++)
        for (j = 0; j < 7; j++) {
            day = i * 7 + j - weekday(first) + 1;
            x = col + j * 3;
            if (day < 1 || day > monthdays(y, m)) {
                put(row + 2 + i, x, 2, C_NORMAL, "");
                continue;
            }
            d = civil(y, m, day);
            role = d == focus ? C_SELECT : d == now ? C_BAR : view == 6 && d >= lo && d < hi && yearmarks[d - lo]
                ? C_ACCENT : weekend(d) ? C_WEEKEND_HEAD : C_WEEKDAY;
            sprintf(s, "%2d", day);
            put(row + 2 + i, x, 2, role, s);
            hitadd(x, row + 2 + i, 2, 1, HIT_DAY, -1, d);
        }
}

static void sidebar_months(int x, int top, int w, int height)
{
    int y, m, d, i, yy, mm, first = height >= 26 ? -1 : 0;
    ymd(focus, &y, &m, &d);
    for (i = first; i <= 1; i++) {
        yy = y;
        mm = m + i;
        if (mm < 1) {
            mm = 12;
            yy--;
        }
        if (mm > 12) {
            mm = 1;
            yy++;
        }
        if ((i - first) * 9 + 8 <= height)
            minimonth(top + (i - first) * 9, x, w, yy, mm);
    }
}

static void yearview(int top, int bottom)
{
    int y, m, d, ncol, nrow, total, first, i, w;
    ymd(focus, &y, &m, &d);
    ncol = (cols - 1) / 23;
    if (ncol < 1)
        ncol = 1;
    if (ncol > 6)
        ncol = 6;
    nrow = (bottom - top + 1) / 9;
    if (nrow < 1)
        nrow = 1;
    total = ncol * nrow;
    if (total > 12)
        total = 12;
    first = ((m - 1) / total) * total;
    if (first + total > 12)
        first = 12 - total;
    w = (cols - 1) / ncol;
    if (w < 20) {
        agenda(top, bottom);
        return;
    }
    for (i = 0; i < total; i++)
        minimonth(top + (i / ncol) * 9, 1 + (i % ncol) * w, w - 2, y, first + i + 1);
}

static void draw(void)
{
    int r, end, details = 0, side = 0, rail = 0, fullcols, px;
    static long lastfocus;
    static int lastview, lastsel, lasttheme, lastborders, lastcolours, lastfilter, lastwarnings;
    static char lastmsg[512];
    const char *notice = suite_status_text(&status, msg);
    size();
    physcols = cols;
    xoff = 0;
    screen_hide();
    dialog_mode = 0;
    if (calendar_valid && lastfocus == focus && lastview == view && lastsel == sel && lasttheme == theme &&
        lastborders == borders && lastcolours == use_colours && lastfilter == calfilter && lastwarnings == warnings
        && !strcmp(lastmsg, notice)) {
        screen_restore_calendar();
        return;
    }
    lastfocus = focus;
    lastview = view;
    lastsel = sel;
    lasttheme = theme;
    lastborders = borders;
    lastcolours = use_colours;
    lastfilter = calfilter;
    lastwarnings = warnings;
    strcpy(lastmsg, notice);
    record_hits = 1;
    nhits = 0;
    header();
    for (r = 4; r < rows; r++)
        clearrow(r, C_NORMAL);
    end = rows - 1;
    if (view != 6 && rows >= 13 && cols >= 70)
        rail = 23;
    if ((view == 0 || view == 1) && cols - rail >= 75 && rows >= 15) {
        side = (cols - rail) / 3;
        if (side < 35)
            side = 35;
        if (side > 64)
            side = 64;
    } else if (nlist && rows >= 32 && (view == 0 || view == 1))
        details = 20;
    else if (nlist && rows >= 26)
        details = 4;
    else if (nlist && rows >= 16)
        details = 2;
    fullcols = cols;
    if (rail) {
        sidebar_months(1, 4, rail - 1, end - 3);
        for (r = 4; r <= end; r++)
            art(r, rail, 1, 'x', C_DIM);
    }
    cols = fullcols - side - rail;
    xoff = rail;
    if (view == 6)
        yearview(4, end - details);
    else if (view > 0)
        schedule(4, end - details);
    else
        agenda(4, end - details);
    if (details >= 10)
        inspector(end - details + 1, 1, cols - 1, details, 0);
    else if (details)
        detail(end - details + 1, end);
    cols = fullcols;
    xoff = 0;
    if (side) {
        px = fullcols - side + 1;
        for (r = 4; r <= end; r++)
            art(r, px - 1, 1, 'x', C_DIM);
        if (nlist) {
            inspector(4, px, side - 1, end - 4, 0);
            hitadd(px, 4, side - 1, end - 4, HIT_INSPECT, -1, focus);
            if (!readonly) {
                put(end, px, side - 1, C_BAR, " [ Edit event ]");
                hitadd(px, end, side - 1, 1, HIT_EDIT, -1, focus);
            }
        } else
            put(4, px, side - 1, C_BAR, " Event details ");
    }
    record_hits = 0;
    clearrow(rows, C_BAR);
    if (*notice)
        put(rows, 1, cols - 1, C_BAR, notice);
    else if (warnings) {
        char s[128];
        sprintf(s, "%d import warnings | F1 Help | F10 Menu", warnings);
        put(rows, 1, cols - 1, C_BAR, s);
    } else
        put(rows, 1, cols - 1, C_BAR, cols < 65 ? " Arrows date  Tab event  / Search  F10 menu" : " Arrows date | Tab event | 1-7 views | N New | Enter Edit | / Search | A Advanced | F1 Help"
            );
    screen_save_calendar();
}

static void box(int *, int *, int *, int *, const char *, int, int);

/* Reusable modal dialogs and pickers. */
static int datepicker(char *, Date, int);
static int timepicker(char *, const char *, int);
static int prompt_mode(const char *title, const char *label, char *s, int cap, int pick, Date base)
{
    int k, n = (int) strlen(s), p = n, off, y, x, w, h;
    while (!stopflag) {
        box(&y, &x, &w, &h, title, 60, 8);
        if (h < 5 || w < 16)
            return 0;
        put(y + 1, x + 2, w - 4, C_MENU, label);
        off = p - w + 6;
        if (off < 0)
            off = 0;
        while (off < n && ((unsigned char) s[off] & 192) == 128)
            off++;
        put(y + 2, x + 2, w - 4, C_SELECT, s + off);
        put(y + h - 2, x + 2, w - 4, C_BAR, pick == 2 ? "Enter OK | F2 date | F3 time | Esc" :
            pick ? "Enter OK | F2 date picker | Esc" : " Enter OK  Esc Cancel  Ctrl-U clear");
        if (pick && w >= 35) put(y+3, x+2, 11, C_BUTTON, "[Pick date]");
        if (pick == 2 && w >= 35) put(y+3, x+14, 11, C_BUTTON, "[Pick time]");
        screen_cursor(y + 2, x + 2 + p - off);
        k = key();
        screen_hide();
        if (k == 27)
            return 0;
        if (k == 13 || k == 10)
            return 1;
        if (pick && k == MOUSE && leftclick() && my == y+3 && mx >= x+2 && mx < x+13) k = F2;
        if (pick == 2 && k == MOUSE && leftclick() && my == y+3 && mx >= x+14 && mx < x+25) k = F3;
        if (pick && (k == F2 || (pick == 2 && k == F3))) {
            Date d = parsedate(s, base);
            char date[32], tm[32], complete[80];
            int ok;
            if (d.kind < 0) d = base;
            daystr(d.day, date);
            if (d.kind != 3) snprintf(tm, sizeof tm, "%02d:%02d:%02d", d.sec/3600, d.sec/60%60, d.sec%60);
            else if (base.kind != 3) snprintf(tm, sizeof tm, "%02d:%02d", base.sec/3600, base.sec/60%60);
            else strcpy(tm, "09:00");
            if (k == F2) ok = datepicker(date, base, 0);
            else ok = timepicker(tm, "09:00", 0);
            if (ok) {
                if (pick == 2 && (k == F3 || d.kind != 3))
                    snprintf(complete, sizeof complete, "%sT%s%s", date, tm, d.kind == 1 ? "Z" : "");
                else strcpy(complete, date);
                if (strlen(complete) < (size_t)cap) { strcpy(s, complete); n = p = (int)strlen(s); }
            }
            continue;
        }
        if (k == 3 || k == 24) {
            Buf text = {0}, rich = {0};
            char id[64];
            str(&text, s);
            if (officeclip_put(OFFCLIP_TEXT, &text, &rich, id) && k == 24)
                s[0] = 0, n = p = 0;
            free(text.s);
            continue;
        }
        if (k == 22) {
            OfficeClip c;
            if (officeclip_get(&c)) {
                if (c.text.n < (size_t)(cap-n)) {
                    size_t i;
                    memmove(s+p+c.text.n, s+p, n-p+1);
                    for (i = 0; i < c.text.n; i++)
                        s[p+i] = (unsigned char)c.text.s[i] < 32 || c.text.s[i] == 127 ? ' ' : c.text.s[i];
                    p += c.text.n; n += c.text.n;
                }
                officeclip_free(&c);
            }
            continue;
        }
        if (k == MOUSE && leftclick() && my == y + 2 && mx >= x + 2 && mx < x + w - 2) {
            p = off + mx - x - 2;
            if (p > n)
                p = n;
            while (p > 0 && ((unsigned char) s[p] & 192) == 128)
                p--;
            continue;
        }
        if (k == 21) {
            n = p = 0;
            s[0] = 0;
        } else if (k == LEFT && p > 0) {
            p--;
            while (p > 0 && ((unsigned char) s[p] & 192) == 128)
                p--;
        } else if (k == RIGHT && p < n) {
            p++;
            while (p < n && ((unsigned char) s[p] & 192) == 128)
                p++;
        } else if ((k == 127 || k == 8) && p > 0) {
            int a = p - 1;
            while (a > 0 && ((unsigned char) s[a] & 192) == 128)
                a--;
            memmove(s + a, s + p, n - p + 1);
            n -= p - a;
            p = a;
        } else if (k == DEL && p < n) {
            int a = p + 1;
            while (a < n && ((unsigned char) s[a] & 192) == 128)
                a++;
            memmove(s + p, s + a, n - a + 1);
            n -= a - p;
        } else if (k >= 32 && k < 256 && n < cap - 1) {
            memmove(s + p + 1, s + p, n - p + 1);
            s[p++] = (char) k;
            n++;
        }
    }
    return 0;
}

static int prompt(const char *title, const char *label, char *s, int cap)
{
    return prompt_mode(title, label, s, cap, 0, today());
}
static int date_prompt(const char *title, const char *label, char *s, int cap, Date base, int with_time)
{
    return prompt_mode(title, label, s, cap, with_time ? 2 : 1, base);
}

static void colour_preview(int r, int c, int w, int colour, int selected, const char *s)
{
    if (w < 1)
        return;
    screen_text(r, c + xoff, w, colour && theme != 4 ? event_style(colour, selected) : role_style(selected ? C_SELECT
        : C_NORMAL), s);
}

static int choose_coloured(const char *title, const char **items, int n, int selected, const int *colours)
{
    int k, i, top = 0, h, w, y, x, room;
    if (n <= 0)
        return -1;
    if (selected < 0)
        selected = 0;
    if (selected >= n)
        selected = n - 1;
    while (!stopflag) {
        box(&y, &x, &w, &h, title, 52, n + 4 > 24 ? 24 : n + 4);
        room = h - 3;
        if (room < 1)
            return -1;
        if (selected < top)
            top = selected;
        if (selected >= top + room)
            top = selected - room + 1;
        for (i = 0; i < room && i + top < n; i++) {
            put(y + 1 + i, x + 2, 2, i + top == selected ? C_DIALOG_HIGHLIGHT : C_MENU, i + top == selected ? "> "
                : "  ");
            if (colours)
                colour_preview(y + 1 + i, x + 4, w - 6, colours[i + top], i + top == selected, items[i + top]);
            else
                put(y + 1 + i, x + 4, w - 6, i + top == selected ? C_DIALOG_HIGHLIGHT : C_MENU, items[i + top]);
        }
        put(y + h - 2, x + 2, w - 4, C_BAR, " Enter OK  Esc Cancel ");
        k = key();
        if (k == 27 || k == 3)
            return -1;
        if (k == 13 || k == 10)
            return selected;
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && mx >= x && mx < x + w && my > y && my < y + 1 + room && my - y - 1 + top < n)
                return my - y - 1 + top;
        }
        if (k == UP && selected > 0)
            selected--;
        if (k == DOWN && selected < n - 1)
            selected++;
        if (k == 9)
            selected = (selected + 1) % n;
        if (n == 2 && !strcmp(items[0], "Cancel") && !strcmp(items[1], "OK")) {
            if (k == 'o' || k == 'O')
                return 1;
            if (k == 'c' || k == 'C')
                return 0;
        }
        if (k >= '1' && k <= '9' && k - '1' < n)
            return k - '1';
        if (k >= ALT && k < ALT + 256)
            k -= ALT;
        if (k >= 0 && k < 256 && isalpha(k)) {
            int j = -1;
            for (i = 0; i < n; i++)
                if (tolower(k) == tolower((unsigned char) items[i][0])) {
                    if (j >= 0) {
                        j = -1;
                        break;
                    }
                    j = i;
                }
            if (j >= 0)
                return j;
        }
    }
    return -1;
}

static int choose(const char *title, const char **items, int n, int selected)
{
    return choose_coloured(title, items, n, selected, NULL);
}

static int choose_calendar(const char *title, int selected)
{
    const char **items;
    int *preview, i, k;
    if (!nc)
        return -1;
    items = grow(NULL, nc * sizeof *items);
    preview = grow(NULL, nc * sizeof *preview);
    for (i = 0; i < nc; i++) {
        items[i] = cals[i].name;
        preview[i] = cals[i].colour;
    }
    k = choose_coloured(title, items, nc, selected, preview);
    free(items);
    free(preview);
    return k;
}

/* Destructive confirmations default to Cancel; mouse and keyboard use
 * exactly the same two buttons. Body text wraps on narrow terminals. */
static int confirm_detail(const char *s, const char *detail)
{
    int y, x, w, h, k, selected = 0, i, hit, r, n, conflict, half;
    ConfirmButtons buttons;
    const char *p;
    char line[512];
    conflict = detail == error && !strncmp(error, "Both you and", 12);
    while (!stopflag) {
        box(&y, &x, &w, &h, "Confirm", conflict ? 78 : 60, conflict ? 16 : 8);
        if (h < 5 || !appearance_confirm_buttons(&buttons, x, w, 0))
            return 0;
        p = s;
        for (r = y + 1; r < y + h - 2 && *p; r++) {
            n = (int) strlen(p);
            if (n > w - 4) {
                int i = w - 4;
                while (i > 0 && p[i] != ' ')
                    i--;
                n = i ? i : w - 4;
            }
            if (n > 511)
                n = 511;
            memcpy(line, p, (size_t) n);
            line[n] = 0;
            put(r, x + 2, w - 4, C_NORMAL, line);
            p += n;
            while (*p == ' ')
                p++;
        }
        if (detail && *detail && r < y + h - 2) {
            put(r++, x + 2, w - 4, C_ACCENT, conflict ? detail : "Appointment:");
            if (conflict && y + h - 2 - r >= 4) {
                half = (y + h - 2 - r - 2) / 2;
                put(r++, x + 2, w - 4, C_ACCENT, "Your draft (excerpt):");
                titlepaint(*conflict_local ? conflict_local : "(empty)", r, x + 2, w - 4, half, 0, C_NORMAL, 0, -1);
                r += half;
                put(r++, x + 2, w - 4, C_ACCENT, "On disk (excerpt):");
                titlepaint(*conflict_disk ? conflict_disk : "(empty)", r, x + 2, w - 4, half, 0, C_NORMAL, 0, -1);
            } else if (!conflict && r < y + h - 2)
                titlepaint(detail, r, x + 2, w - 4, y + h - 2 - r, 0, C_NORMAL, 0, -1);
        }
        for (i = 0; i < buttons.count; i++) {
            put(y + h - 2, buttons.x[i] - 1, 1, C_DIALOG_ACCENT, i == selected ? ">" : " ");
            put(y + h - 2, buttons.x[i], buttons.width[i],
                i == selected ? C_BUTTON_SEL : C_BUTTON, buttons.label[i]);
        }
        k = key();
        if (k == 27 || k == 3 || k == 'c' || k == 'C' || k == '1')
            return 0;
        if (k == 'o' || k == 'O' || k == '2')
            return 1;
        if (k == 13 || k == 10)
            return selected;
        if (k == LEFT || k == RIGHT || k == UP || k == DOWN || k == 9 || k == BTAB)
            selected = !selected;
        if (k == MOUSE && leftclick() && my == y + h - 2) {
            hit = appearance_confirm_hit(&buttons, mx);
            if (hit >= 0)
                return hit;
        }
    }
    return 0;
}

static int confirm(const char *s)
{
    return confirm_detail(s, NULL);
}

/* Reload and mutation dispatch. Never keep stale indices across a reload. */
static int reload_data(void)
{
    char **paths = NULL, *write = writecal >= 0 && writecal < nc ? dupstr(cals[writecal].path) : NULL;
    int i, j, n = 0, partial = calmask != NULL;
    if (partial) {
        paths = grow(NULL, (size_t)(nc ? nc : 1) * sizeof *paths);
        for (i = 0; i < nc; i++)
            if (calmask[i])
                paths[n++] = dupstr(cals[i].path);
    }
    progress_begin();
    if (!load(root)) {
        progress_end();
        strcpy(msg, error);
        for (i = 0; i < n; i++)
            free(paths[i]);
        free(paths);
        free(write);
        return 0;
    }
    progress_end();
    free(calmask);
    calmask = NULL;
    if (partial) {
        calmask = grow(NULL, (size_t)(nc ? nc : 1));
        memset(calmask, 0, (size_t) nc);
        for (i = 0; i < nc; i++)
            for (j = 0; j < n; j++)
                if (!strcmp(paths[j], cals[i].path)) {
                    calmask[i] = 1;
                    break;
                }
    }
    for (i = 0; i < n; i++)
        free(paths[i]);
    free(paths);
    calendar_selection_update();
    colours_apply();
    writecal = 0;
    for (i = 0; i < nc; i++)
        if (write && !strcmp(write, cals[i].path))
            writecal = i;
    free(write);
    reminder_reset();
    rebuild();
    return 1;
}

static void reload(void)
{
    Selection a = remember_selected();
    if (reload_data())
        select_identity(&a);
    else {
        free(a.uid);
        free(a.path);
    }
}

static int recurring_event(int ei)
{
    Event *e = &events[ei];
    int i;
    if (*e->rule || (e->rd && *e->rd) || (e->ex && *e->ex) || e->rid.kind >= 0)
        return 1;
    for (i = 0; i < ne; i++)
        if (i != ei && events[i].rid.kind >= 0 && !strcmp(events[i].uid, e->uid) && files[events[i].file].calendar == files[e->file].calendar)
            return 1;
    return 0;
}

static Date selected_rid(int ei)
{
    if (events[ei].rid.kind >= 0)
        return events[ei].rid;
    if (nlist && occ[list[sel]].event == ei)
        return occ[list[sel]].original;
    return events[ei].start;
}

static int recurrence_scope(const char *title)
{
    const char *opts[] = { "This occurrence", "Following (including this one)", "Entire series", "Cancel" };
    int k = choose(title, opts, 4, 0);
    return k == 0 ? SCOPE_ONE : k == 1 ? SCOPE_FOLLOWING : k == 2 ? SCOPE_ALL : -1;
}

static int request_delete_scope(int ei, int scope, Date rid)
{
    int series = recurring_event(ei);
    const char *question = scope == SCOPE_ONE ? "Delete this occurrence?" : scope == SCOPE_FOLLOWING ? "Delete this and all following occurrences?"
        : series ? "Delete the entire repeating series?" : "Delete this appointment?";
    if (!confirm_detail(question, events[ei].title)) {
        strcpy(msg, "Deletion cancelled.");
        return 0;
    }
    if (series && scope != SCOPE_ONE && !confirm_detail("Are you really sure? This deletes multiple occurrences.",
        events[ei].title)) {
        strcpy(msg, "Deletion cancelled.");
        return 0;
    }
    if (!remove_scoped(ei, scope, rid)) {
        strcpy(msg, error);
        return 0;
    }
    parent_w = 0;
    reload();
    strcpy(msg, scope == SCOPE_ALL && series ? "Repeating series deleted. Sync using vdirsyncer." : scope == SCOPE_ONE
        || !series ? "Appointment deleted. Sync using vdirsyncer." : "Following occurrences deleted. Sync using vdirsyncer.");
    return 1;
}

static int request_delete(int ei)
{
    int scope = SCOPE_ALL;
    if (readonly) {
        strcpy(msg, "Read-only mode.");
        return 0;
    }
    if (ei < 0 || ei >= ne || events[ei].unsafe)
        return 0;
    if (!cals[files[events[ei].file].calendar].writable) {
        strcpy(msg, "Calendar is read-only.");
        return 0;
    }
    if (recurring_event(ei))
        scope = recurrence_scope("Delete recurring event");
    return scope < 0 ? 0 : request_delete_scope(ei, scope, selected_rid(ei));
}

static void reload_saved(int calendar, Date start)
{
    int i, j;
    long saved_day = start.kind == 3 ? start.day : localdate(epoch(start)).day;
    char *uid = dupstr(saved_uid), *path = calendar >= 0 && calendar < nc ? dupstr(cals[calendar].path) : NULL;
    Selection a = remember_selected();
    if (reload_data()) {
        /* Preserve an existing occurrence when editing its master; otherwise
         * select the saved resource, moving focus if its date changed. */
        select_identity(&a);
        if (nlist && path && !strcmp(events[occ[list[sel]].event].uid, uid) && !strcmp(cals[files[events[occ[list[sel]].event].file].calendar].path,
            path))
            goto done;
        for (j = 0; j < 2; j++) {
            for (i = 0; i < nlist; i++) {
                Event *e = &events[occ[list[i]].event];
                if (!strcmp(e->uid, uid) && path && !strcmp(cals[files[e->file].calendar].path, path)) {
                    sel = i;
                    goto done;
                }
            }
            if (j == 0) {
                focus = saved_day;
                sel = 0;
                rebuild();
            }
        }
    } else {
        free(a.uid);
        free(a.path);
    }
done:
    free(uid);
    free(path);
}

static void reload_saved_occurrence(int calendar, Date start, Date rid, int scope)
{
    int i;
    long saved_day = start.kind == 3 ? start.day : localdate(epoch(start)).day;
    char *uid = dupstr(saved_uid), *path = dupstr(cals[calendar].path);
    if (reload_data()) {
        focus = saved_day;
        sel = 0;
        rebuild();
        for (i = 0; i < nlist; i++) {
            Occ *o = &occ[list[i]];
            Event *e = &events[o->event];
            if (!strcmp(e->uid, uid) && !strcmp(cals[files[e->file].calendar].path, path) && (scope == SCOPE_ONE
                && e->rid.kind >= 0 ? samewall(e->rid, rid) : samewall(o->original, start))) {
                sel = i;
                break;
            }
        }
    }
    free(uid);
    free(path);
}

#include "editor.inc"

/* Read-only inspectors, history and recurrence management. */
static void textdialog(const char *title, const char *text)
{
    int y, x, w, h, k, off = 0, p, i;
    while (!stopflag) {
        box(&y, &x, &w, &h, title, 100, 32);
        titlepaint(text, y + 1, x + 2, w - 4, h - 3, off, C_NORMAL, 0, -1);
        put(y + h - 2, x + 2, w - 4, C_BAR, "Up/Down/PgUp/PgDn scroll | Esc close");
        k = key();
        if (k == UP || k == PGUP) {
            off -= k == UP ? 1 : h - 3;
            if (off < 0)
                off = 0;
        } else if (k == DOWN || k == PGDN) {
            p = 0;
            for (i = 0; i < off + h - 3 && text[p]; i++)
                p = titlenext(text, titleend(text, p, w - 4));
            if (text[p])
                off += k == DOWN ? 1 : h - 3;
        } else if (k != RESIZE)
            break;
    }
}

static void undo_action(void)
{
    if (readonly) {
        strcpy(msg, "Read-only mode.");
        return;
    }
    if (!confirm("Undo the most recent Oddcal change?"))
        return;
    if (journal_undo()) {
        reload();
        strcpy(msg, "Change undone. Sync using vdirsyncer.");
    } else
        strcpy(msg, error);
}

static void history_action(void)
{
    int n, i, k;
    char **v = journal_history(&n), *detail;
    if (!n) {
        strcpy(msg, "No recorded calendar changes.");
        free(v);
        return;
    }
    while ((k = choose("Event history - newest first", (const char **) v, n, 0)) >= 0) {
        detail = journal_detail(k);
        textdialog("Journal: before and after", detail);
        free(detail);
    }
    for (i = 0; i < n; i++)
        free(v[i]);
    free(v);
}

static void recurrence_inspector(void)
{
    int ei, m, i, n = 0, k, *kind = NULL, ok;
    Event *e;
    Date *slots = NULL, d;
    char **labels = NULL, buf[1024], ds[80];
    const char *p;
    size_t len;
    if (!nlist)
        return;
    ei = occ[list[sel]].event;
    m = event_master(ei);
    if (m < 0) {
        strcpy(msg, "Series master not found.");
        return;
    }
    e = &events[m];
    if (!recurrence_details_ex(e, e->rule, selected_rid(ei), 1))
        return;
    labels = grow(NULL, sizeof *labels);
    slots = grow(NULL, sizeof *slots);
    kind = grow(NULL, sizeof *kind);
    labels[n] = dupstr("[ Add extra occurrence (RDATE) ]");
    slots[n] = e->start;
    kind[n++] = 2;
    for (i = 0; i < 2; i++) {
        p = i ? e->rd : e->ex;
        while (p && *p) {
            len = strcspn(p, ",");
            if (len < sizeof ds) {
                memcpy(ds, p, len);
                ds[len] = 0;
                d = dateparse(ds, 0, "");
                if (d.kind >= 0) {
                    slots = grow(slots, (size_t)(n + 1) * sizeof *slots);
                    labels = grow(labels, (size_t)(n + 1) * sizeof *labels);
                    kind = grow(kind, (size_t)(n + 1) * sizeof *kind);
                    slots[n] = d;
                    kind[n] = i ? 1 : 0;
                    snprintf(buf, sizeof buf, "%s: %s", i ? "Additional date (RDATE)" : "Excluded (EXDATE)", ds);
                    labels[n++] = dupstr(buf);
                }
            }
            p += len;
            if (*p)
                p++;
        }
    }
    for (i = 0; i < ne; i++)
        if (events[i].file == e->file && events[i].rid.kind >= 0) {
            slots = grow(slots, (size_t)(n + 1) * sizeof *slots);
            labels = grow(labels, (size_t)(n + 1) * sizeof *labels);
            kind = grow(kind, (size_t)(n + 1) * sizeof *kind);
            slots[n] = events[i].rid;
            kind[n] = 0;
            datestr(slots[n], ds);
            snprintf(buf, sizeof buf, "%s %s: %.800s", events[i].cancelled ? "Cancelled" : "Modified", ds,
                events[i].title);
            labels[n++] = dupstr(buf);
        }
    if ((k = choose("Recurrence exceptions", (const char **) labels, n, 0)) >= 0) {
        if (readonly || !cals[files[e->file].calendar].writable)
            strcpy(msg, "Calendar is read-only.");
        else {
            ok = 0;
            if (kind[k] == 2) {
                daystr(focus, ds);
                if (date_prompt("Add RDATE", "ISO date or date/time (date alone uses master time)", ds, sizeof ds, e->start, e->start.kind != 3)) {
                    d = parsedate(ds, e->start);
                    if (d.kind == 3 && e->start.kind != 3) {
                        long day = d.day;
                        d = e->start;
                        d.day = day;
                    }
                    ok = recurrence_rdate(m, d, 1);
                    if (!ok)
                        strcpy(msg, error);
                }
            } else if (confirm_detail(kind[k] == 1 ? "Remove this additional date?" : "Restore original occurrence? This discards its exception.",
                labels[k])) {
                ok = kind[k] == 1 ? recurrence_rdate(m, slots[k], 0) : recurrence_restore(m, slots[k]);
                if (!ok)
                    strcpy(msg, error);
            }
            if (ok) {
                reload();
                strcpy(msg, "Recurrence relation updated. Ctrl-Z to undo.");
            }
        }
    }
    for (i = 0; i < n; i++)
        free(labels[i]);
    free(labels);
    free(slots);
    free(kind);
}

static void inspector(int y, int x, int w, int h, int offset)
{
    Event *e;
    Occ *o;
    EditForm f;
    int i, r, labelw, vw, th, p, end;
    char b[2048];
    const char *v;
    if (!nlist || w < 10 || h < 2)
        return;
    o = &occ[list[sel]];
    e = &events[o->event];
    memset(&f, 0, sizeof f);
    snprintf(f.title, sizeof f.title, "%s", e->title);
    snprintf(f.location, sizeof f.location, "%s", e->location);
    snprintf(f.notes, sizeof f.notes, "%s", e->notes);
    snprintf(f.rule, sizeof f.rule, "%s", e->rule);
    if (!attendee_display(f.attendees, sizeof f.attendees, e->attendees))
        snprintf(f.attendees, sizeof f.attendees, "%s", e->attendees);
    snprintf(f.reminders, sizeof f.reminders, "%s%s%s", e->reminders, e->other_alarms && *e->reminders ? "; " : "",
        e->other_alarms ? "Other alarms preserved" : "");
    f.calendar = files[e->file].calendar;
    f.all_day = e->start.kind == 3;
    f.rawbusy = e->transp;
    f.rawprivacy = e->visibility;
    f.rdates = e->rd && *e->rd;
    f.scope = e->rid.kind >= 0 ? SCOPE_ONE : SCOPE_ALL;
    f.busy = !strcmp(e->transp, "TRANSPARENT") ? 1 : *e->transp && strcmp(e->transp, "OPAQUE") ? 2 : 0;
    for (i = 0; i < 4; i++)
        if (!strcmp(e->visibility, privacy_values[i]))
            break;
    f.privacy = i;
    {
        Date a = o->original, z = e->finish;
        if (!samewall(a, e->start)) {
            if (a.kind == 3) {
                z = a;
                z.day += e->duration / 86400L;
            } else
                z = date_in_zone(epoch(a) + e->duration, e->finish);
        }
        datefield(a, f.sd, f.st, f.sz);
        datefield(z, f.ed, f.et, f.ez);
        if (f.all_day)
            daystr(z.day - 1, f.ed);
    }
    put(y, x, w, C_BAR, cals[files[e->file].calendar].writable ? " Event details (read only)" : " Event details (protected calendar)");
    labelw = w >= 42 ? 15 : 12;
    vw = w - labelw - 2;
    for (r = 1; r < h; r++)
        put(y + r, x, w, C_NORMAL, "");
    /* The same labels and format as the editor, plus local occurrence. */
    for (i = offset, r = 1; i < EF_SAVE && r < h; i++, r++) {
        if (multilinefield(i) && h - r >= 2 && *(v = showfield(&f, i, b, sizeof b))) {
            /* Reserve rows for the fields still below this one. */
            v = showfield(&f, i, b, sizeof b);
            th = 1;
            p = 0;
            end = h - r - 1 - (EF_SAVE - i - 1) - (i < EF_LOCATION && *f.location ? 2 : 0) - (i < EF_NOTES && *f.notes
                ? 2 : 0);
            if (i == EF_TITLE && end < 3)
                end = 3;
            else if (end < 1)
                end = 1;
            if (end > h - r - 1)
                end = h - r - 1;
            {
                int limit = end;
                while (th < limit) {
                    end = titleend(v, p, w - 2);
                    if (!v[end])
                        break;
                    p = titlenext(v, end);
                    th++;
                }
            }
            if (th > h - r - 1)
                th = h - r - 1;
            put(y + r, x + 1, w - 2, C_ACCENT, fieldnames[i]);
            titlepaint(v, y + r + 1, x + 1, w - 2, th, 0, C_NORMAL, 0, -1);
            p = titleline(v, w - 2, th);
            if (v[p])
                put(y + r + th, x + w - 5, 3, C_DIM, "...");
            r += th;
            continue;
        }
        v = showfield(&f, i, b, sizeof b);
        if (i == EF_NOTES)
            v = f.notes;
        put(y + r, x + 1, labelw - 1, C_ACCENT, i == EF_ED && f.all_day ? "End (incl.)" : fieldnames[i]);
        put(y + r, x + labelw, vw, C_NORMAL, v);
    }
}

static void info(void)
{
    int y, x, w, h, k, off = 0;
    if (!nlist)
        return;
    while (!stopflag) {
        box(&y, &x, &w, &h, "Event details", 84, 23);
        inspector(y + 1, x + 1, w - 2, h - 3, off);
        put(y + h - 2, x + 2, w - 4, C_BAR, "Read only | Up/Down scroll | Esc close");
        k = key();
        if (k == UP && off > 0)
            off--;
        else if (k == DOWN && off < EF_SAVE - 1)
            off++;
        else if (k != RESIZE && k != UP && k != DOWN)
            break;
    }
}

/* Full-screen, read-only pages in the suite style. Compose into the retained
 * surface so scrolling and resize never flash the underlying calendar. */
static void text_view(const char *title, const char *const *lines, int count)
{
    int top = 0, height, width, k, i, y, n, total, section;
    const char *p;
    char part[512];
    while (!stopflag) {
        size();
        physcols = cols;
        xoff = 0;
        dialog_mode = 0;
        screen_hide();
        if (rows < 5 || cols < 12)
            return;
        height = rows - 3;
        width = cols - 4;
        /* Count wrapped rows first, then paint only the visible slice. */
        total = 0;
        for (i = 0; i < count; i++) {
            p = lines[i];
            if (p[0] == '#' && p[1] == ' ')
                p += 2;
            do {
                n = (int)strlen(p);
                if (n > width) {
                    n = width;
                    while (n && p[n] != ' ')
                        n--;
                    if (!n)
                        n = width;
                }
                total++;
                p += n;
                while (*p == ' ')
                    p++;
            } while (*p);
        }
        if (top > total - height)
            top = total > height ? total - height : 0;
        for (y = 1; y <= rows; y++)
            clearrow(y, y == 1 || y == rows ? C_BAR : C_NORMAL);
        put(1, 2, cols - 2, C_BAR, title);
        total = 0;
        for (i = 0; i < count; i++) {
            p = lines[i];
            section = p[0] == '#' && p[1] == ' ';
            if (section)
                p += 2;
            do {
                n = (int)strlen(p);
                if (n > width) {
                    n = width;
                    while (n && p[n] != ' ')
                        n--;
                    if (!n)
                        n = width;
                }
                if (total >= top && total < top + height) {
                    memcpy(part, p, (size_t)n);
                    part[n] = 0;
                    put(total - top + 2, 2, cols - 2, section ? C_ACCENT : C_NORMAL, part);
                }
                total++;
                p += n;
                while (*p == ' ')
                    p++;
            } while (*p);
        }
        put(rows, 2, cols - 2, C_BAR, cols < 56 ?
            "Arrows/PgUp/PgDn  Esc/Enter return" :
            "Arrows / PgUp / PgDn / wheel   Esc or Enter return");
        k = key();
        if (k == 27 || k == K_EOF || k == 13 || k == 10 || k == 3)
            return;
        if (k == UP && top)
            top--;
        else if (k == DOWN)
            top++;
        else if (k == PGUP)
            top = top > height ? top - height : 0;
        else if (k == PGDN)
            top += height;
        else if (k == HOME)
            top = 0;
        else if (k == END)
            top = total;
        else if (k == MOUSE && wheel())
            top += wheel() > 0 ? 3 : -3;
        if (top < 0)
            top = 0;
    }
}

static void help(void)
{
    const char *lines[] = {
        "Oddcal is the local iCalendar client in Oddoffice.",
        "",
        "# Getting around",
        "Alt and the underlined menu letter opens a menu. Arrows and Enter select; Esc closes it. Help > Key bindings shows the effective shortcuts.",
        "Use Agenda, Day, Three day, Week, Two week, Month or Year. Left/Right changes dates; Up/Down selects events or moves by a week; Tab selects the next event. PageUp/PageDown moves by the view period.",
        "Mouse: click dates to navigate, events to edit, empty time cells to create. There is no drag and drop.",
        "",
        "# Events and recurrence",
        "New and Edit use the same form. Tab/Shift-Tab changes fields; Ctrl-S saves; Esc cancels. Enter opens pickers or inserts a newline in Location/Description.",
        "For repeating appointments choose this occurrence, this and following, or the entire series. Edit the recurrence count or end date; the other is calculated. Date and time fields accept typing or Enter to open a picker. Event > Edit recurrence opens the rule editor directly. The Repeat field offers series scope when editing an individual occurrence. The Recurrence inspector shows the RRULE and exceptions; E manages exceptions.",
        "All-day end dates in the editor are inclusive. The stored iCalendar end is exclusive.",
        "",
        "# Search and productivity",
        "Search finds all keywords in any order; quotes match a phrase. Advanced search supports dates, calendars, fields, a search mode selector (F2), and Clear criteria.",
        "Ctrl-F in Title, Location or timezone fields opens history. Copy and paste work on events or on text depending on context. Templates and Duplicate create new events.",
        "F2 in Location opens address lookup if nominatim_url is configured. Only the explicitly entered public-place query is sent; the event itself is not transmitted.",
        "F2 in Attendees opens the configured contact picker (Oddperson by default). Choose an email address to append a named attendee. Esc cancels; existing attendees are retained.",
        "Undo reverses the latest local transaction. Event history shows exact before/after resources.",
        "",
        "# Local files and synchronization",
        "Ordinary appointments refresh on edit; independent changes merge on save. Ctrl-R reloads all calendars. Avoid concurrent edits to recurring series. Options includes Manage calendars for visibility, colour and default destination.",
        "Preferences: oddcal --default-config and oddcal --keybindings. See ~/.oddofficerc and ~/.oddcalrc."
    };
    text_view("Using Oddcal", lines, sizeof lines / sizeof *lines);
}

static void about_page(void)
{
    const char *lines[] = {
        "Oddcal 0.9pl9",
        "Won't be big and professional like GNU",
        "Bobbi + GPT6.2",
        "Local-first iCalendar calendar client",
        "Portable C / POSIX / ANSI terminals",
        "No linked dependencies other than libc.",
        "Local calendars, no network services",
        "Optional vdirsyncer synchronization with Google Calendar and CalDAV."
    };
    text_view("About Oddcal", lines, sizeof lines / sizeof *lines);
}

static void keys_page(void)
{
    char *lines[NB + 1], keyname[32], label[64], line[512];
    int i, j, used;
    lines[0] = dupstr("Esc always cancels. Dialog navigation is fixed.");
    for (i = 0; i < NB; i++) {
        snprintf(label, sizeof label, "%s", bindings[i].name);
        for (j = 0; label[j]; j++)
            if (label[j] == '-' || label[j] == '.')
                label[j] = ' ';
        label[0] = (char)toupper((unsigned char)label[0]);
        used = snprintf(line, sizeof line, "%-26s ", label);
        for (j = 0; j < 12 && bindings[i].keys[j] >= 0; j++) {
            suite_keyname(bindings[i].keys[j], keyname, sizeof keyname);
            used += snprintf(line + used, sizeof line - used, "%s%s", j ? ", " : "", keyname);
        }
        if (!j)
            snprintf(line + used, sizeof line - used, "(menu only / unbound)");
        lines[i + 1] = dupstr(line);
    }
    text_view("Current key bindings", (const char *const *)lines, NB + 1);
    for (i = 0; i <= NB; i++)
        free(lines[i]);
}

static int calendar_checklist(unsigned char *, const char *);

static void filter(void)
{
    unsigned char *mask = grow(NULL, (size_t)(nc ? nc : 1));
    Selection a;
    int i;
    for (i = 0; i < nc; i++)
        mask[i] = (unsigned char) calendar_selected(i);
    if (calendar_checklist(mask, "Select Calendars")) {
        a = remember_selected();
        free(calmask);
        calmask = mask;
        calendar_selection_update();
        rebuild();
        select_identity(&a);
    } else
        free(mask);
}

/* The Oddoffice menu bar opens a drop-down immediately beneath its tab.
 * F10 starts at File, Alt accelerators open any group directly. */
/* Menu navigation and application actions. */
static int menugroup(int x)
{
    return x <= 6 ? 0 : x <= 13 ? 1 : x <= 19 ? 2 : x <= 28 ? 3 : x <= 34 ? 4 : -1;
}

/* Menus use their own roles, independent from modal-button colours.
 * Command groups are separated when there is sufficient vertical space. */
static int pull(int group, const char **items, const char *acc, int n)
{
    int selected = 0, top = 0, k, i, j, x, w, h, room, sep, role, off, len, sl, avail, idx, map[32];
    char label[128], hot[2], keylabel[32];
    const char *p, *q, *shortcut;
    static const int acts[5][14] = {
        { 'r', 'q' },
        { 'n', 13, 'i', DEL, 24, 3, 22, 'b', 'j', 26, 'h', 0, 'm', 0 },
        { '1', '2', '3', '4', '5', '6', '7', 't', 'g', 'c', '/', 'a' },
        { 0 },
        { F1, 0, 0 }
    };
    static const int xs[] = { 1, 7, 14, 20, 29 }, masks[] = { 2, 16, (1 << 7) | (1 << 9) | (1 << 10), 8, 0 };
    static const char *tabs[] = { " File ", " Event ", " View ", " Options ", " Help " };
    while (!stopflag) {
        draw();
        x = xs[group];
        w = 34;
        if (w > cols - 2)
            w = cols - 2;
        if (x + w >= cols)
            x = cols - w;
        if (x < 1)
            x = 1;
        room = rows - 5;
        if (room < 1 || w < 8)
            return -1;
        sep = 0;
        for (i = 1; i < n; i++)
            if (masks[group] & (1 << i))
                sep++;
        if (n + sep > room)
            sep = 0;
        /* on a very short terminal show more commands */
        if (selected < top)
            top = selected;
        if (selected >= top + room)
            top = selected - room + 1;
        h = 0;
        for (i = top; i < n && h < room; i++) {
            if (sep && i > top && (masks[group] & (1 << i)))
                map[h++] = -1;
            if (h < room)
                map[h++] = i;
        }
        put(2, xs[group], (int) strlen(tabs[group]), C_PULL_SEL, tabs[group]);
        hot[0] = tabs[group][1];
        hot[1] = 0;
        put(2, xs[group] + 1, 1, C_PULL_HOT_SEL, hot);
        /* Solid panel, including border cells; no underlying grid shows through. */
        for (i = 0; i < h + 2; i++)
            put(3 + i, x, w, C_MENU, "");
        art(3, x, 1, 'l', C_PULL_BORDER);
        art(3, x + 1, w - 2, 'q', C_PULL_BORDER);
        art(3, x + w - 1, 1, 'k', C_PULL_BORDER);
        for (i = 0; i < h; i++) {
            j = i + 4;
            idx = map[i];
            if (idx < 0) {
                art(j, x, 1, 't', C_PULL_BORDER);
                art(j, x + 1, w - 2, 'q', C_PULL_BORDER);
                art(j, x + w - 1, 1, 'u', C_PULL_BORDER);
                continue;
            }
            art(j, x, 1, 'x', C_PULL_BORDER);
            art(j, x + w - 1, 1, 'x', C_PULL_BORDER);
            role = idx == selected ? C_PULL_SEL : C_MENU;
            put(j, x + 1, w - 2, role, "");
            p = items[idx];
            q = strstr(p, "   ");
            suite_shortcut(bindings, NB, acts[group][idx], keylabel, sizeof keylabel);
            shortcut = keylabel;
            len = q ? (int)(q - p) : (int) strlen(p);
            if (len > 127)
                len = 127;
            memcpy(label, p, (size_t) len);
            label[len] = 0;
            off = w >= 20 ? 3 : 1;
            sl = (int) strlen(shortcut);
            avail = w - off - 2;
            if (sl && avail > sl + 3) {
                put(j, x + w - sl - 2, sl, role, shortcut);
                avail -= sl + 2;
            }
            if (off >= 3 && ((group == 2 && idx < 7 && view == idx) || (group == 3 && ((idx == 2 && mouse_on) || (idx == 4 && use_colours)))))
                put(j, x + 1, 1, role, appearance_pip(1, !ascii && wcwidth((wchar_t) 0x2022) == 1));
            put(j, x + off, avail, role, label);
            for (q = label; *q && tolower((unsigned char) *q) != tolower((unsigned char) acc[idx]); q++)
                ;
            if (*q && q - label < avail) {
                hot[0] = *q;
                hot[1] = 0;
                put(j, x + off + (int)(q - label), 1, idx == selected ? C_PULL_HOT_SEL : C_PULL_HOT, hot);
            }
        }
        art(4 + h, x, 1, 'm', C_PULL_BORDER);
        art(4 + h, x + 1, w - 2, 'q', C_PULL_BORDER);
        art(4 + h, x + w - 1, 1, 'j', C_PULL_BORDER);
        k = key();
        if (k == 27 || k == 3 || k == F10)
            return -1;
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick()) {
                if (my == 2 && menugroup(mx) >= 0)
                    return -10 - menugroup(mx);
                if (mx > x && mx < x + w - 1 && my >= 4 && my < 4 + h) {
                    if (map[my - 4] >= 0)
                        return map[my - 4];
                    continue;
                }
                return -1;
            }
        }
        if (k == LEFT)
            return -2;
        if (k == RIGHT)
            return -3;
        if (k == UP)
            selected = (selected + n - 1) % n;
        if (k == DOWN || k == 9)
            selected = (selected + 1) % n;
        if (k == 13 || k == 10)
            return selected;
        if (k >= '1' && k <= '9' && k - '1' < n)
            return k - '1';
        if (k >= ALT && k < ALT + 256)
            k -= ALT;
        if (k >= 0 && k < 256)
            for (i = 0; i < n; i++)
                if (tolower(k) == tolower((unsigned char) acc[i]))
                    return i;
    }
    return -1;
}

static void open_event(int ei);
#include "actions.inc"
#include "templates.inc"
/* The same live full-screen chooser as Oddtext and Oddsheet. It writes
 * ANSI directly, so suspend the retained calendar surface until it exits. */
static void appearance_picker(int line)
{
    Appearance a;
    int k, click, result, oldrows = rows, oldcols = cols;
    appearance_start(&a, line, line ? borders : theme);
    while (!stopflag) {
        Buf b = { 0, 0, 0 };
        size();
        if (rows < 5 || cols < 12)
            break;
        appearance_draw(&a, &b, rows, cols, theme, borders, !ascii && wcwidth((wchar_t) 0x2500) == 1);
        if (b.n) {
            fwrite(b.s, 1, b.n, stdout);
            fflush(stdout);
        }
        free(b.s);
        k = read_key(0);
        click = 0;
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? K_UP : K_DOWN;
            else {
                if (leftclick())
                    click = my;
                k = K_MOUSE;
            }
        } else if (k == UP)
            k = K_UP;
        else if (k == DOWN)
            k = K_DOWN;
        else if (k == LEFT)
            k = K_LEFT;
        else if (k == RIGHT)
            k = K_RIGHT;
        else if (k == HOME)
            k = K_HOME;
        else if (k == END)
            k = K_END;
        else if (k == 27)
            k = K_ESC;
        else if (k == 3)
            k = K_EOF;
        else if (k == 12) {
            a.drawn_rows = 0;
            continue;
        }
        result = appearance_key(&a, k, click);
        if (result < 0)
            break;
        if (result > 0) {
            if (line)
                borders = a.selected;
            else
                theme = a.selected;
            snprintf(msg, sizeof msg, "%s: %s (set %s in ~/.oddcalrc to persist)", line ? "Line drawing" : "Theme",
                line ? border_names[borders] : themes[theme].id, line ? "borders" : "theme");
            break;
        }
    }
    /* The real terminal was repainted independently of shown_surface. */
    screen_invalidate();
    sent_acs = 0;
    sent_visible = 0;
    if (oldrows != rows || oldcols != cols)
        rebuild_keep();
}

static void menu(int group)
{
    const char *f[] = {
        "Reload calendars   Ctrl-R",
        "Quit   Alt-Q" }, *e[] = { "New event   N",
        "Edit event   Enter",
        "Event details   I",
        "Delete event   Del",
        "Cut event   Ctrl-X",
        "Copy event   Ctrl-C",
        "Paste event   Ctrl-V",
        "Duplicate event   B",
        "Recurrence inspector   J",
        "Undo   Ctrl-Z",
        "Event history   H",
        "Save as template...",
        "New from template...", "Edit recurrence..." }, *v[] = { "Agenda   1",
        "Day   2",
        "Three day   3",
        "Week   4",
        "Two week   5",
        "Month   6",
        "Year   7",
        "Today   T",
        "Go to date   G",
        "Select Calendars...   C",
        "Search all events   /",
        "Advanced search   A" }, *o[] = { "Colour theme...",
        "Line drawing...",
        "Mouse support",
        "Calendar colour...",
        "Toggle calendar colours", "Manage calendars..." }, *h[] = { "Using Oddcal   F1",
        "Key bindings",
        "About Oddcal"
    };
    const char **items, *acc;
    int n, k;
    if (group < 0)
        group = 0;
again:
    switch (group) {
    case 0:
        items = f;
        acc = "rq";
        n = 2;
        break;
    case 1:
        items = e;
        acc = "neidtcpbjuhsmr";
        n = 14;
        break;
    case 2:
        items = v;
        acc = "adhwtmyogcsv";
        n = 12;
        break;
    case 3:
        items = o;
        acc = "clmatg";
        n = 6;
        break;
    default:
        items = h;
        acc = "uka";
        n = 3;
        break;
    }
    k = pull(group, items, acc, n);
    if (k <= -10) {
        group = -10 - k;
        goto again;
    }
    if (k == -2) {
        group = (group + 4) % 5;
        goto again;
    }
    if (k == -3) {
        group = (group + 1) % 5;
        goto again;
    }
    if (k < 0)
        return;
    if (group == 0) {
        if (k == 0)
            reload();
        else
            quit = confirm("Exit Oddcal?");
    } else if (group == 1) {
        if (k == 0)
            edit(-1);
        else if (k == 4)
            eventcopy(1);
        else if (k == 5)
            eventcopy(0);
        else if (k == 6)
            eventpaste();
        else if (k == 9)
            undo_action();
        else if (k == 10)
            history_action();
        else if (k == 12)
            template_new();
        else if (nlist) {
            if (k == 13) {
                edit_recurrence(occ[list[sel]].event);
                return;
            }
            if (k == 7) {
                duplicate_event();
                return;
            }
            if (k == 8) {
                recurrence_inspector();
                return;
            }
            if (k == 11) {
                template_save();
                return;
            }
            if (k == 1)
                edit(occ[list[sel]].event);
            else if (k == 2)
                info();
            else
                request_delete(occ[list[sel]].event);
        }
    } else if (group == 2) {
        if (k < 7) {
            view = k;
            sel = 0;
            rebuild();
        } else if (k == 7) {
            focus = today().day;
            sel = 0;
            rebuild();
        } else if (k == 8) {
            char s[80];
            Date a;
            daystr(focus, s);
            if (date_prompt("Go to date", "ISO date, today, next monday, etc.", s, sizeof s, today(), 0)) {
                a = parsedate(s, today());
                if (a.kind >= 0) {
                    focus = a.day;
                    sel = 0;
                    rebuild();
                }
            }
        } else if (k == 9)
            filter();
        else if (k == 10)
            globalsearch();
        else
            advancedsearch();
    } else if (group == 3) {
        if (k == 1) {
            appearance_picker(1);
            return;
        }
        if (k == 2) {
            mouse_mode(!mouse_on);
            snprintf(msg, sizeof msg, "Mouse %s (set mouse in ~/.oddcalrc to persist)", mouse_on ? "on" : "off");
            return;
        }
        if (k == 3) {
            calendarchoosecolour();
            return;
        }
        if (k == 5) {
            manage_calendars();
            return;
        }
        if (k == 4) {
            use_colours = !use_colours;
            return;
        }
        appearance_picker(0);
    } else if (k == 0)
        help();
    else if (k == 1)
        keys_page();
    else
        about_page();
}

static void open_event(int ei)
{
    if (readonly || events[ei].unsafe || !cals[files[events[ei].file].calendar].writable) {
        if (nlist && occ[list[sel]].event == ei)
            info();
        else
            strcpy(msg, "Event is not available in this view.");
    } else
        edit(ei);
}

static void mainmouse(void)
{
    int i, g, oi, ei;
    long d;
    Selection a;
    if (wheel()) {
        if (view <= 1 && nlist) {
            sel = (sel + (wheel() > 0 ? 1 : nlist - 1)) % nlist;
        } else {
            focus += wheel() * (view >= 3 ? 7 : 1);
            sel = 0;
            rebuild();
        }
        return;
    }
    if (!leftclick())
        return;
    if (my == 2 && (g = menugroup(mx)) >= 0) {
        menu(g);
        return;
    }
    for (i = nhits - 1; i >= 0; i--)
        if (mx >= hits[i].x && mx < hits[i].x + hits[i].w && my >= hits[i].y && my < hits[i].y + hits[i].h) {
            if (hits[i].kind == HIT_EDIT || hits[i].kind == HIT_INSPECT) {
                if (hits[i].kind == HIT_EDIT && nlist)
                    open_event(occ[list[sel]].event);
                return;
            }
            d = hits[i].day;
            oi = hits[i].oi;
            if (hits[i].kind == HIT_EVENT && oi >= 0 && oi < no) {
                ei = occ[oi].event;
                a = remember(oi);
                if (view != 0 && focus != d) {
                    focus = d;
                    sel = 0;
                    rebuild();
                }
                select_identity(&a);
                open_event(ei);
                return;
            }
            if (hits[i].kind == HIT_TIME) {
                focus = d;
                sel = 0;
                rebuild();
                new_minutes = oi;
                edit(-1);
                new_minutes = -1;
                return;
            }
            if (hits[i].kind == HIT_DAY) {
                focus = d;
                sel = 0;
                rebuild();
                return;
            }
        }
}

/* Persistent configuration and startup/exit. */
static int settheme(const char *s)
{
    int i = appearance_theme(s);
    if (i < 0)
        return 0;
    theme = i;
    return 1;
}

static void config(void)
{
    char p[4096], b[4096], *s, *v, *end;
    FILE *f;
    int pass;
    const char *home = getenv("HOME");
    suite_defaults(bindings, NB);
    if (!home)
        home = ".";
    snprintf(root, sizeof root, "%s/.local/share/calendars", home);
    for (pass = 0; pass < 2; pass++) {
        if (!pass)
            suite_config_path(p, sizeof p);
        else if (!local_config_path(p, sizeof p))
            continue;
        f = fopen(p, "r");
        if (!f)
            continue;
        while (fgets(b, sizeof b, f)) {
            s = b;
            while (isspace((unsigned char) *s))
                s++;
            if (*s == '#')
                continue;
            v = strchr(s, '=');
            if (!v)
                continue;
            *v++ = 0;
            end = s + strlen(s);
            while (end > s && isspace((unsigned char) end[-1]))
                *--end = 0;
            while (isspace((unsigned char) *v))
                v++;
            end = v + strlen(v);
            while (end > v && isspace((unsigned char) end[-1]))
                *--end = 0;
            if (!strncmp(s, "bind.", 5))
                suite_bind(bindings, NB, s + 5, v);
            else if (!strncmp(s, "palette.", 8))
                appearance_palette_config(s, v);
            else if (!strcmp(s, "clipboard"))
                officeclip_config(v);
            else if (!strcmp(s, "contact_picker"))
                snprintf(contact_picker, sizeof contact_picker, "%s", v);
            else if (!strcmp(s, "nominatim_url"))
                snprintf(nominatim_url, sizeof nominatim_url, "%s", v);
            else if (!strcmp(s, "path")) {
                if (!strncmp(v, "~/", 2))
                    snprintf(root, sizeof root, "%s/%s", home, v + 2);
                else
                    strncpy(root, v, sizeof root - 1);
            } else if (!strcmp(s, "theme"))
                settheme(v);
            else if (!strcmp(s, "timezone")) {
                strncpy(zone, v, 127);
                zone[127] = 0;
            } else if (!strcmp(s, "ascii"))
                ascii = atoi(v) != 0;
            else if (!strcmp(s, "borders")) {
                int b;
                for (b = 0; b < BORDER_COUNT; b++)
                    if (!strcasecmp(v, border_names[b]))
                        borders = b;
            } else if (!strcmp(s, "mouse"))
                mouse_pref = !strcasecmp(v, "on") ? 1 : !strcasecmp(v, "off") ? 2 : 0;
            else if (!strcmp(s, "default_calendar")) {
                if (!strncmp(v, "~/", 2))
                    snprintf(preferred_calendar, sizeof preferred_calendar, "%s/%s", home, v + 2);
                else
                    snprintf(preferred_calendar, sizeof preferred_calendar, "%s", v);
            } else if (!strcmp(s, "default_duration")) {
                int m = atoi(v);
                if (m >= 0 && m <= 1440)
                    default_minutes = m;
            } else if (!strcmp(s, "reminders"))
                reminders_on = strcasecmp(v, "off") && strcmp(v, "0");
            else if (!strcmp(s, "remember_view"))
                remember_view = strcasecmp(v, "off") && strcmp(v, "0");
            else if (!strcmp(s, "read_only_calendar"))
                calendar_readonly_add(v);
            else if (!strcmp(s, "calendar_colours"))
                use_colours = atoi(v) != 0;
            else if (!strncmp(s, "colour.", 7)) {
                int c = colourid(v);
                if (c >= 0)
                    colourrule(s + 7, c);
            } else if (!strcmp(s, "view")) {
                int i;
                for (i = 0; i < 7; i++)
                    if (!strcasecmp(v, views[i]))
                        view = i;
            }
        }
        fclose(f);
    }
}

static void view_state(int saving)
{
    char p[4096], tmp[4096];
    const char *home = getenv("HOME");
    FILE *f;
    int n, fd;
    if (!home || !remember_view || snprintf(p, sizeof p, "%s/.oddcal-view", home) >= (int) sizeof p)
        return;
    if (!saving) {
        f = fopen(p, "r");
        if (f) {
            if (fscanf(f, "%d", &n) == 1 && n >= 0 && n < 7)
                view = n;
            fclose(f);
        }
        return;
    }
    if (snprintf(tmp, sizeof tmp, "%s.XXXXXX", p) >= (int) sizeof tmp)
        return;
    fd = mkstemp(tmp);
    if (fd < 0)
        return;
    f = fdopen(fd, "w");
    if (!f) {
        close(fd);
        unlink(tmp);
        return;
    }
    fprintf(f, "%d\n", view);
    if (!fclose(f))
        rename(tmp, p);
    else
        unlink(tmp);
}

#include "cli.inc"

int main(int argc, char **argv)
{
    int i, k, command = 0, print = 0, days = 30;
    Date a;
    char argdate[80] = "";
    setlocale(LC_CTYPE, "");
    atexit(colourrules_free);
    config();
    if (argc == 2 && (!strcmp(argv[1], "--keybindings") || !strcmp(argv[1], "--default-config"))) {
        if (!strcmp(argv[1], "--default-config")) {
            suite_defaults(bindings, NB);
            theme = 0;
            borders = 0;
            mouse_pref = 0;
            officeclip_config("auto");
        }
        printf("clipboard = %s\n", officeclip_mode());
        if (!strcmp(argv[1], "--keybindings")) appearance_palette_print();
        printf("theme = %s\nborders = %s\nmouse = %s\n", themes[theme].id, border_names[borders], mouse_pref == 1
            ? "on" : mouse_pref == 2 ? "off" : "auto");
        if (!strcmp(argv[1], "--default-config"))
            puts("# default_calendar = Personal\n# nominatim_url = https://your-nominatim-server/search\ncontact_picker = " DEFAULT_CONTACT_PICKER);
        suite_print(bindings, NB);
        return 0;
    }
    if (MB_CUR_MAX == 1)
        ascii = 1;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "new") || !strcmp(argv[i], "edit") || !strcmp(argv[i], "delete") || !strcmp(argv[i],
            "show") || !strcmp(argv[i], "list") || !strcmp(argv[i], "calendars") || !strcmp(argv[i], "zones") || !strcmp(argv[i],
            "undo") || !strcmp(argv[i], "history") || !strcmp(argv[i], "restore") || !strcmp(argv[i], "rdate-add")
            || !strcmp(argv[i], "rdate-remove")) {
            command = i;
            break;
        }
        if (!strcmp(argv[i], "--help")) {
            puts("oddcal [--path DIR] [--timezone TZID] [--theme NAME] [--ascii] [--read-only]\n       [--borders auto|vt100|unicode|ascii] [--mouse|--no-mouse]\n       [--date DATE] [--agenda DAYS]\n       --default-config | --version\nCommands: history [NUMBER] | undo | restore UID --occurrence DATE/TIME\n          rdate-add UID --occurrence DATE/TIME | rdate-remove UID --occurrence DATE/TIME\n          calendars | zones QUERY | list [--from DATE --days N | --through DATE] [--query TEXT]\n       [--title-query TEXT --description-query TEXT --location-query TEXT]\n new [--calendar NAME] --title TEXT [--start DATE/TIME [--end DATE/TIME --tz TZID]]\n     Omit --start to open the interactive event editor\n show UID | edit UID [options] | delete UID [--calendar NAME]\n Options: --location TEXT --notes TEXT --rrule RULE --availability busy/free\n          --visibility default/public/private --end-tz TZID\n          --attendees TEXT --reminders MINUTES[,MINUTES] --move-to CALENDAR\n          --scope one|following|all --occurrence ORIGINAL-DATE/TIME\n Dates: ISO, today, tomorrow, yesterday, next monday, last friday; optional HH:MM[:SS]."
                );
            return 0;
        } else if (!strcmp(argv[i], "--version")) {
            puts("Oddcal 0.9pl9");
            return 0;
        } else if (!strcmp(argv[i], "--default-config")) {
            puts("# Oddcal preferences\npath = ~/.local/share/calendars\n# timezone = America/Toronto\ntheme = classic\nview = Agenda\nascii = 0\nborders = auto\nmouse = auto\ndefault_duration = 0\n# default_calendar = Personal\ncalendar_colours = 1\nreminders = on\nremember_view = on\n# read_only_calendar = Holidays\n# colour.Calendar Name = cyan"
                );
            return 0;
        } else if (!strcmp(argv[i], "--ascii")) {
            ascii = 1;
            borders = BORDER_ASCII;
        } else if (!strcmp(argv[i], "--no-mouse"))
            mouse_pref = 2;
        else if (!strcmp(argv[i], "--mouse"))
            mouse_pref = 1;
        else if (i + 1 < argc && !strcmp(argv[i], "--borders")) {
            int b;
            for (b = 0; b < BORDER_COUNT; b++)
                if (!strcasecmp(argv[i + 1], border_names[b]))
                    break;
            if (b == BORDER_COUNT)
                return 2;
            borders = b;
            i++;
        } else if (!strcmp(argv[i], "--read-only"))
            readonly = 1;
        else if (i + 1 < argc && !strcmp(argv[i], "--path")) {
            strncpy(root, argv[++i], sizeof root - 1);
        } else if (i + 1 < argc && !strcmp(argv[i], "--timezone")) {
            strncpy(zone, argv[++i], 127);
        } else if (i + 1 < argc && !strcmp(argv[i], "--theme")) {
            if (!settheme(argv[++i]))
                return 2;
        } else if (i + 1 < argc && !strcmp(argv[i], "--date"))
            strncpy(argdate, argv[++i], 79);
        else if (i + 1 < argc && !strcmp(argv[i], "--agenda")) {
            print = 1;
            days = atoi(argv[++i]);
            if (days < 1 || days > 3660)
                return 2;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return 2;
        }
    }
    zoneinit(zone);
    focus = today().day;
    if (*argdate) {
        a = parsedate(argdate, today());
        if (a.kind != 3) {
            fprintf(stderr, "Invalid date\n");
            return 2;
        }
        focus = a.day;
    }
    if (command && !strcmp(argv[command], "zones"))
        return cli(argc, argv, command);
    if (!command && !print)
        progress_begin();
    if (!load(root)) {
        progress_end();
        fprintf(stderr, "%s\n", error);
        return 1;
    }
    progress_end();
    if (!print && !journal_init(root)) {
        fprintf(stderr, "%s; opening read-only.\n", error);
        readonly = 1;
    }
    colours_apply();
    if (command) {
        int rc = cli(argc, argv, command);
        unload();
        return rc;
    }
    if (print) {
        char d[24], s[4096];
        expand(focus, focus + days);
        for (i = 0; i < no; i++) {
            daystr(occ[i].day, d);
            eventline(i, occ[i].day, s, sizeof s, 0);
            printf("%s  %s  [%s]\n", d, s, cals[files[events[occ[i].event].file].calendar].name);
        }
        if (warnings)
            fprintf(stderr, "%d calendar import warnings\n", warnings);
        unload();
        return 0;
    }
    view_state(0);
    if (!enterraw()) {
        fprintf(stderr, "Oddcal requires a terminal (or use --agenda DAYS).\n");
        return 1;
    }
    size();
    rebuild();
    while (!quit && !stopflag) {
        if (suite_status_capture(&status, msg) && shown_surface && sh > 0)
            for (i = 0; i < sw; i++) shown_surface[(sh-1)*sw+i].width = 0;
        draw();
        last_minute = (long) time(NULL) / 60;
        main_wait = 1;
        k = key();
        main_wait = 0;
        if (k == RESIZE) {
            size();
            rebuild_keep();
            continue;
        }
        if (k == MOUSE) {
            mainmouse();
            continue;
        }
        if (k != 27)
            k = suite_dispatch(bindings, NB, k);
        if (k == 12) {
            screen_invalidate();
            continue;
        }
        if (k == 26) {
            undo_action();
            continue;
        }
        if (k == 3) {
            eventcopy(0);
            continue;
        }
        if (k == 24) {
            eventcopy(1);
            continue;
        }
        if (k == 22) {
            eventpaste();
            continue;
        }
        if (k == 'q' || k == 'Q') {
            quit = confirm("Exit Oddcal?");
            continue;
        }
        if (k >= '1' && k <= '7') {
            view = k - '1';
            sel = 0;
            rebuild();
            continue;
        }
        if (k == F10 || k == 27 || k == ALT + ';') {
            menu(-1);
            continue;
        }
        if (k >= ALT + 'A' && k <= ALT + 'Z')
            k = ALT + tolower(k - ALT);
        if (k == ALT + 'q') {
            quit = confirm("Exit Oddcal?");
            continue;
        }
        if (k == ALT + 'f' || k == ALT + 'e' || k == ALT + 'v' || k == ALT + 'o' || k == ALT + 'h') {
            menu(k == ALT + 'f' ? 0 : k == ALT + 'e' ? 1 : k == ALT + 'v' ? 2 : k == ALT + 'o' ? 3 : 4);
            continue;
        }
        if (k == F1 || k == '?') {
            help();
            continue;
        }
        if (k == 'n' || k == 'N') {
            edit(-1);
            continue;
        }
        if (k == 'i') {
            info();
            continue;
        }
        if (k == 'b' || k == 'B') {
            duplicate_event();
            continue;
        }
        if (k == 'j' || k == 'J') {
            recurrence_inspector();
            continue;
        }
        if (k == 'h' || k == 'H') {
            history_action();
            continue;
        }
        if (k == 'm' || k == 'M') {
            template_new();
            continue;
        }
        if (k == 13 || k == 10) {
            if (nlist)
                edit(occ[list[sel]].event);
            continue;
        }
        if (k == DEL || k == 'd') {
            if (nlist)
                request_delete(occ[list[sel]].event);
            continue;
        }
        if (k == 'r' || k == 'R') {
            reload();
            strcpy(msg, "Reloaded calendars.");
            continue;
        }
        if (k == 'c') {
            filter();
            continue;
        }
        if (k == '/') {
            globalsearch();
            continue;
        }
        if (k == 'a' || k == 'A') {
            advancedsearch();
            continue;
        }
        if (k == 'g') {
            char s[80];
            daystr(focus, s);
            if (date_prompt("Go to date", "ISO date, today, next monday, etc.", s, sizeof s, today(), 0)) {
                a = parsedate(s, today());
                if (a.kind >= 0) {
                    focus = a.day;
                    sel = 0;
                    rebuild();
                }
            }
            continue;
        }
        if (k == 9 || ((view <= 1) && (k == UP || k == DOWN))) {
            if (nlist) {
                sel = (sel + (k == UP ? nlist - 1 : 1)) % nlist;
            }
            continue;
        }
        if (k == LEFT)
            focus--;
        else if (k == RIGHT)
            focus++;
        else if (k == UP)
            focus -= 7;
        else if (k == DOWN)
            focus += 7;
        else if (k == PGUP || k == PGDN) {
            int sign = k == PGUP ? -1 : 1;
            if (view == 6) {
                int y, m, d;
                ymd(focus, &y, &m, &d);
                y += sign;
                if (d > monthdays(y, m))
                    d = monthdays(y, m);
                focus = civil(y, m, d);
            } else if (view == 5) {
                int y, m, d;
                ymd(focus, &y, &m, &d);
                m += sign;
                if (m < 1) {
                    m = 12;
                    y--;
                }
                if (m > 12) {
                    m = 1;
                    y++;
                }
                if (d > monthdays(y, m))
                    d = monthdays(y, m);
                focus = civil(y, m, d);
            } else
                focus += sign * span[view];
        } else if (k == 't')
            focus = today().day;
        else
            continue;
        sel = 0;
        rebuild();
    }
    view_state(1);
    clipclear();

    free(hits);
    free(list);
    free(calmask);
    unload();
    screen_free();
    restore();
    return 0;
}
