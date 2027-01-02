/* Event editor, sharing the terminal primitives from main.c. */
enum {
    EF_TITLE,
    EF_CAL,
    EF_ALL,
    EF_SD,
    EF_ST,
    EF_SZ,
    EF_ED,
    EF_ET,
    EF_EZ,
    EF_REPEAT,
    EF_LOCATION,
    EF_NOTES,
    EF_BUSY,
    EF_CLASS,
    EF_ATTENDEES,
    EF_REMINDERS,
    EF_SAVE,
    EF_CANCEL,
    EF_DELETE,
    EF_COUNT
};
typedef struct {
    char title[4096], location[4096], notes[16384], rule[1024], attendees[8192], reminders[256];
    char sd[32], st[32], sz[128], ed[32], et[32], ez[128];
    int calendar, all_day, busy, privacy, existing, rdates, scope;
    const char *rawbusy, *rawprivacy;
} EditForm;
static const char *privacy_names[] = { "Default", "Public", "Private", "Confidential" };
static const char *privacy_values[] = { "", "PUBLIC", "PRIVATE", "CONFIDENTIAL" };
static const char *fieldnames[] = {
    "Title",
    "Calendar",
    "All day",
    "Start date",
    "Start time",
    "Start zone",
    "End date",
    "End time",
    "End zone",
    "Repeat",
    "Location",
    "Description",
    "Show as",
    "Visibility",
    "Attendees",
    "Reminders",
    "Save",
    "Cancel",
    "Delete"
};

static void border(int y, int x, int w, int h)
{
    int r, role = dialog_mode ? C_DIALOG_BORDER : C_ACCENT;
    if (w < 3 || h < 3)
        return;
    art(y, x, 1, 'l', role);
    art(y, x + 1, w - 2, 'q', role);
    art(y, x + w - 1, 1, 'k', role);
    for (r = y + 1; r < y + h - 1; r++) {
        art(r, x, 1, 'x', role);
        art(r, x + w - 1, 1, 'x', role);
    }
    art(y + h - 1, x, 1, 'm', role);
    art(y + h - 1, x + 1, w - 2, 'q', role);
    art(y + h - 1, x + w - 1, 1, 'j', role);
}

static int compose_only;

static void box(int *y, int *x, int *w, int *h, const char *title, int maxw, int maxh)
{
    int r, nested = parent_w > 0;
    size();
    physcols = cols;
    xoff = 0;
    screen_hide();
    *w = cols - 1;
    *h = rows;
    *x = 1;
    *y = 1;
    if (nested && parent_x + parent_w <= cols && parent_y + parent_h - 1 <= rows) {
        /* Child replaces the contents of the editor region, not the calendar. */
        *x = parent_x;
        *y = parent_y;
        *w = parent_w;
        *h = parent_h;
    } else if (!nested) {
        if (!compose_only) draw();
        if (cols >= maxw + 8 && rows >= maxh + 4) {
            *w = maxw;
            *h = maxh;
            *x = (cols - *w) / 2 + 1;
            *y = (rows - *h) / 2 + 1;
        }
    }
    dialog_mode = 1;
    for (r = *y; r < *y + *h; r++)
        put(r, *x, *w, C_NORMAL, "");
    if (*y > 1) {
        /* Title is a separate inner row. The extra top row preserves an
         * uninterrupted outer border and does not change field coordinates. */
        border(*y - 1, *x, *w, *h + 1);
        put(*y, *x + 1, *w - 2, C_DIALOG_HEAD, "");
        put(*y, *x + 2, *w - 4, C_DIALOG_HEAD, title);
    } else
        put(*y, *x, *w, C_DIALOG_HEAD, title);
}

static int insertkey(char *s, int cap, int *pos, int k)
{
    int n = (int) strlen(s), p = *pos, a;
    if (k == 21) {
        s[0] = 0;
        *pos = 0;
        return 1;
    }
    if (k == LEFT && p > 0) {
        p--;
        while (p > 0 && ((unsigned char) s[p] & 192) == 128)
            p--;
        *pos = p;
        return 1;
    }
    if (k == RIGHT && p < n) {
        p++;
        while (p < n && ((unsigned char) s[p] & 192) == 128)
            p++;
        *pos = p;
        return 1;
    }
    if ((k == 127 || k == 8) && p > 0) {
        a = p - 1;
        while (a > 0 && ((unsigned char) s[a] & 192) == 128)
            a--;
        memmove(s + a, s + p, n - p + 1);
        *pos = a;
        return 1;
    }
    if (k == DEL && p < n) {
        a = p + 1;
        while (a < n && ((unsigned char) s[a] & 192) == 128)
            a++;
        memmove(s + p, s + a, n - a + 1);
        return 1;
    }
    if (((k >= 32 && k < 256) || k == '\n') && n < cap - 1) {
        memmove(s + p + 1, s + p, n - p + 1);
        s[p++] = (char) k;
        *pos = p;
        return 1;
    }
    return 0;
}



static int textkey(char *s, int cap, int *pos, int *anchor, int k, int multiline)
{
    int a, b, n = (int) strlen(s), p = *pos;
    size_t size, i;
    char *copy;
    OfficeClip clip;
    Buf text = {0}, rich = {0};
    char id[64];
    if (k == SHIFTLEFT || k == SHIFTRIGHT) {
        if (*anchor < 0)
            *anchor = p;
        return insertkey(s, cap, pos, k == SHIFTLEFT ? LEFT : RIGHT);
    }
    if (k == 1) {
        *anchor = 0;
        *pos = n;
        return 1;
    }
    a = *anchor < 0 ? p : *anchor;
    b = p;
    if (a > b) {
        int t = a;
        a = b;
        b = t;
    }
    if (k == 3 || k == 24) {
        if (a == b) {
            a = 0;
            b = n;
        }
        add(&text, s + a, b - a);
        if (!officeclip_put(OFFCLIP_TEXT, &text, &rich, id)) {
            free(text.s);
            snprintf(msg, sizeof msg, "%.255s", error_msg);
            return 1;
        }
        free(text.s);
        if (k == 24) {
            memmove(s + a, s + b, n - b + 1);
            *pos = a;
            *anchor = -1;
        }
        return 1;
    }
    if (k == 22) {
        if (!officeclip_get(&clip)) return 1;
        size = clip.text.n;
        copy = grow(NULL, size + 1);
        for (i = 0; i < size; i++)
            copy[i] = ((unsigned char)clip.text.s[i] < 32 && (!multiline || (clip.text.s[i] != '\n' && clip.text.s[i] != '\t'))) || clip.text.s[i] == 127 ? ' ' : clip.text.s[i];
        copy[size] = 0;
        if (n - (b - a) + (int) size < cap) {
            memmove(s + a + size, s + b, n - b + 1);
            memcpy(s + a, copy, size);
            *pos = a + (int) size;
            *anchor = -1;
        }
        free(copy);
        officeclip_free(&clip);
        return 1;
    }
    if (a != b && (k == 8 || k == 127 || k == DEL || k == 21 || (k >= 32 && k < 256) || k == '\n')) {
        memmove(s + a, s + b, n - b + 1);
        *pos = a;
        *anchor = -1;
        if (k == 8 || k == 127 || k == DEL)
            return 1;
    }
    if (k == LEFT || k == RIGHT || k == 21 || k == 8 || k == 127 || k == DEL || (k >= 32 && k < 256) || k == '\n')
        *anchor = -1;
    return insertkey(s, cap, pos, k);
}

static int zonepicker(char *value, Date day)
{
    char query[128] = "", line[1024], resolved[128], **labels;
    int *match = NULL, n = 0, k, i, r, selected = 0, top = 0, rank, y, x, w, h, pc = 0, rowsavail, dirty = 1;
    zones_init();
    labels = grow(NULL, (size_t)(nzones ? nzones : 1) * sizeof *labels);
    memset(labels, 0, (size_t)(nzones ? nzones : 1) * sizeof *labels);
    for (;;) {
        if (stopflag)
            break;
        box(&y, &x, &w, &h, "Choose timezone", 76, 23);
        put(y + 1, x + 2, w - 4, C_ACCENT, "Type a city, country, region or TZID");
        put(y + 2, x + 2, w - 4, C_SELECT, query);
        if (dirty) {
            n = 0;
            for (rank = 8; rank >= 0; rank--)
                for (i = 0; i < nzones; i++)
                    if (zones[i].recent == rank && zones_match(i, query)) {
                        match = grow(match, (n + 1) * sizeof *match);
                        match[n++] = i;
                    }
            dirty = 0;
        }
        if (selected >= n)
            selected = n - 1;
        if (selected < 0)
            selected = 0;
        rowsavail = h - 5;
        if (rowsavail < 1)
            rowsavail = 1;
        if (selected < top)
            top = selected;
        if (selected >= top + rowsavail)
            top = selected - rowsavail + 1;
        for (r = 0; r < rowsavail && r + top < n; r++) {
            i = match[r + top];
            if (!labels[i]) {
                zones_label(i, day, line, sizeof line);
                labels[i] = dupstr(line);
            }
            put(y + 3 + r, x + 2, w - 4, r + top == selected ? C_SELECT : C_NORMAL, labels[i]);
        }
        if (!n)
            put(y + 3, x + 2, w - 4, C_DIM, "No matches (Enter accepts an exact installed TZID)");
        snprintf(line, sizeof line, "%d matches | arrows select | Enter | Esc", n);
        put(y + h - 2, x + 2, w - 4, C_BAR, line);
        screen_cursor(y + 2, x + 2 + (pc < w - 4 ? pc : w - 5));
        k = key();
        screen_hide();
        if (k == 27 || k == 3)
            break;
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && mx >= x && mx < x + w && my >= y + 3 && my < y + 3 + rowsavail && my - y - 3 + top < n) {
                selected = my - y - 3 + top;
                k = 13;
            }
        }
        if (k == UP && selected > 0)
            selected--;
        else if (k == DOWN && selected + 1 < n)
            selected++;
        else if (k == PGUP) {
            selected -= rowsavail;
            if (selected < 0)
                selected = 0;
        } else if (k == PGDN) {
            selected += rowsavail;
            if (selected >= n)
                selected = n - 1;
        } else if (k == 13 || k == 10) {
            if (n) {
                strcpy(value, zones[match[selected]].id);
                for (i = 0; i < nzones; i++)
                    free(labels[i]);
                free(labels);
                free(match);
                return 1;
            }
            if (zones_resolve(query, resolved)) {
                strcpy(value, resolved);
                for (i = 0; i < nzones; i++)
                    free(labels[i]);
                free(labels);
                free(match);
                return 1;
            }
        } else if (insertkey(query, sizeof query, &pc, k)) {
            selected = top = 0;
            dirty = 1;
        }
    }
    for (i = 0; i < nzones; i++)
        free(labels[i]);
    free(labels);
    free(match);
    return 0;
}

static void datefield(Date a, char *d, char *t, char *z)
{
    daystr(a.day, d);
    if (a.kind == 3)
        t[0] = 0;
    else if (a.sec % 60)
        sprintf(t, "%02d:%02d:%02d", a.sec / 3600, a.sec / 60 % 60, a.sec % 60);
    else
        clockstr(a.sec, t);
    strcpy(z, a.kind == 1 ? "UTC" : a.kind == 2 ? a.zone : "floating");
}

static Date formdate(const char *d, const char *t, const char *z, int all)
{
    char s[80];
    Date base;
    memset(&base, 0, sizeof base);
    base.kind = 0;
    if (!strcmp(z, "UTC"))
        base.kind = 1;
    else if (strcmp(z, "floating")) {
        base.kind = 2;
        strcpy(base.zone, z);
    }
    if (all)
        snprintf(s, sizeof s, "%s", d);
    else
        snprintf(s, sizeof s, "%s %s", d, t);
    return parsedate(s, base);
}

/* Fill untouched end fields from the current start and configured duration.
 * Invalid intermediate input is harmless while a date/time is being typed. */
static void default_end(EditForm *f, int date, int time)
{
    Date a, z;
    char d[32], t[32], zone[128];
    if (!date && !time)
        return;
    a = formdate(f->sd, f->st, f->sz, f->all_day);
    if (a.kind < 0)
        return;
    z = f->all_day ? a : addminutes(a, default_minutes);
    datefield(z, d, t, zone);
    if (date)
        strcpy(f->ed, d);
    if (time)
        strcpy(f->et, t);
}

static char *editable(EditForm *f, int field, int *cap)
{
    switch (field) {
    case EF_TITLE:
        *cap = sizeof f->title;
        return f->title;
    case EF_SD:
        *cap = sizeof f->sd;
        return f->sd;
    case EF_ST:
        *cap = sizeof f->st;
        return f->st;
    case EF_ED:
        *cap = sizeof f->ed;
        return f->ed;
    case EF_ET:
        *cap = sizeof f->et;
        return f->et;
    case EF_LOCATION:
        *cap = sizeof f->location;
        return f->location;
    case EF_NOTES:
        *cap = sizeof f->notes;
        return f->notes;
    case EF_ATTENDEES:
        *cap = sizeof f->attendees;
        return f->attendees;
    case EF_REMINDERS:
        *cap = sizeof f->reminders;
        return f->reminders;
    default:
        *cap = 0;
        return NULL;
    }
}

/* Shared civil-date selector. The input itself remains editable in
 * callers. A click selects a day; OK commits, Esc leaves it unchanged. */
static int datepicker(char *value, Date base, int allowblank)
{
    Date a = parsedate(value, base);
    long day, first, cell, min = civil(sizeof(long) == 4 ? 1902 : 1600, 1, 1),
        max = civil(sizeof(long) == 4 ? 2037 : 9999, 12, 31);
    int y, x, w, h, yy, mm, dd, i, j, k, delta, gx, gy, okx, cancelx;
    char line[80], num[8];
    day = a.kind >= 0 ? a.day : base.day;
    if (day < min || day > max) day = today().day;
    while (!stopflag) {
        box(&y, &x, &w, &h, "Choose date", 38, 15);
        if (w < 25 || h < 12) return 0;
        ymd(day, &yy, &mm, &dd);
        gx = x + (w-21)/2;
        gy = y + 3;
        first = civil(yy, mm, 1);
        first -= weekday(first);
        snprintf(line, sizeof line, "%s %d", monthnames[mm-1], yy);
        put(y+1, x+2, 3, C_BUTTON, "[<]");
        put(y+1, x+6, w-12, C_ACCENT, line);
        put(y+1, x+w-5, 3, C_BUTTON, "[>]");
        put(y+2, gx, 21, C_ACCENT, "Mo Tu We Th Fr Sa Su");
        for (i = 0; i < 6; i++)
            for (j = 0; j < 7; j++) {
                cell = first+i*7+j;
                if (cell < civil(yy, mm, 1) || cell >= civil(yy, mm, monthdays(yy,mm))+1)
                    strcpy(num, "  ");
                else {
                    int cy, cm, cd;
                    ymd(cell, &cy, &cm, &cd);
                    snprintf(num, sizeof num, "%2d", cd);
                }
                put(gy+i, gx+3*j, 3, cell == day ? C_SELECT : j >= 5 ? C_WEEKEND_HEAD : C_NORMAL, num);
            }
        daystr(day, line);
        put(y+9, x+2, w-4, C_ACCENT, line);
        if (h >= 14) put(y+h-3, x+2, w-4, C_DIM, "Arrows / PgUp / PgDn / T today");
        okx = x+2; cancelx = x+9;
        put(y+h-2, okx, 6, C_BUTTON, "[ OK ]");
        put(y+h-2, cancelx, 10, C_BUTTON, "[ Cancel ]");
        if (allowblank && w >= 32) put(y+h-2, x+20, 9, C_BUTTON, "[ Clear ]");
        k = key();
        if (k == 27 || k == 3 || k == 'c' || k == 'C') return 0;
        if (allowblank && (k == 21 || k == 'n' || k == 'N')) { value[0] = 0; return 1; }
        if (k == MOUSE) {
            if (wheel()) k = wheel() < 0 ? PGUP : PGDN;
            else if (leftclick()) {
                if (my == y+1 && mx >= x+2 && mx < x+5) k = PGUP;
                else if (my == y+1 && mx >= x+w-5 && mx < x+w-2) k = PGDN;
                else if (my >= gy && my < gy+6 && mx >= gx && mx < gx+21) {
                    cell = first+(my-gy)*7+(mx-gx)/3;
                    if (cell >= civil(yy,mm,1) && cell < civil(yy,mm,monthdays(yy,mm))+1) day = cell;
                    continue;
                } else if (my == y+h-2 && mx >= okx && mx < okx+6) k = 13;
                else if (my == y+h-2 && mx >= cancelx && mx < cancelx+10) return 0;
                else if (allowblank && w >= 32 && my == y+h-2 && mx >= x+20 && mx < x+29) { value[0]=0; return 1; }
                else continue;
            }
        }
        if (k == 13 || k == 10 || k == 'o' || k == 'O') { daystr(day, value); return 1; }
        if (k == LEFT) day--;
        else if (k == RIGHT) day++;
        else if (k == UP) day -= 7;
        else if (k == DOWN) day += 7;
        else if (k == 't' || k == 'T' || k == HOME) day = today().day;
        else if (k == PGUP || k == PGDN || k == 'y' || k == 'Y') {
            delta = k == PGUP ? -1 : k == PGDN ? 1 : k == 'y' ? 12 : -12;
            mm += delta;
            while (mm < 1) { mm += 12; yy--; }
            while (mm > 12) { mm -= 12; yy++; }
            if (dd > monthdays(yy, mm)) dd = monthdays(yy, mm);
            day = civil(yy, mm, dd);
        }
        if (day < min) day = min;
        if (day > max) day = max;
    }
    return 0;
}

static int datefield_edit(int f) { return f == EF_SD || f == EF_ED; }

#include "repeat.inc"

static const char *showfield(EditForm *f, int field, char *s, size_t n)
{
    char *p;
    int cap;
    if ((p = editable(f, field, &cap)) != NULL) {
        if (f->all_day && (field == EF_ST || field == EF_ET))
            return "(all day)";
        return p;
    }
    switch (field) {
    case EF_CAL:
        return f->calendar >= 0 && f->calendar < nc ? cals[f->calendar].name : "(no calendar)";
    case EF_ALL:
        return f->all_day ? "[x] All-day event" : "[ ] Timed event";
    case EF_SZ:
        return f->all_day ? "(all day)" : f->sz;
    case EF_EZ:
        return f->all_day ? "(all day)" : f->ez;
    case EF_REPEAT:
        if (f->scope == SCOPE_ONE) return "Individual occurrence (Enter for recurrence options)";
        if (*f->rule) {
            Date start = parsedate(f->sd, today());
            if (start.kind < 0) start = today();
            repeat_summary(f->rule, start, s, n);
            return s;
        }
        return f->rdates ? "Additional repeat dates" : "Does not repeat";
    case EF_BUSY:
        return f->busy == 1 ? "Free" : f->busy == 2 ? f->rawbusy : "Busy";
    case EF_CLASS:
        return f->privacy == 4 ? f->rawprivacy : privacy_names[f->privacy];
    case EF_SAVE:
        return "[ Save event ]";
    case EF_CANCEL:
        return "[ Cancel ]";
    case EF_DELETE:
        return "[ Delete ]";
    }
    return "";
}

/* Soft-wrap titles by terminal cells, preserving the actual iCalendar string.
 * Byte offsets remain the editing coordinates; display columns are computed
 * separately, including wide characters and UTF-8 continuation bytes. */
static int titlechar(const char *s, int *cells)
{
    wchar_t wc;
    int n, k;
    unsigned char c = (unsigned char) *s;
    *cells = 1;
    if (c < 128)
        return 1;
    if (ascii) {
        n = 1;
        while (((unsigned char) s[n] & 192) == 128)
            n++;
        return n;
    }
    n = mbtowc(&wc, s, MB_CUR_MAX);
    if (n < 1) {
        mbtowc(NULL, NULL, 0);
        return 1;
    }
    k = wcwidth(wc);
    if (k >= 0)
        *cells = k;
    return n;
}

static int titleend(const char *s, int start, int width)
{
    int p = start, c = 0, k, n, word = start;
    while (s[p] && s[p] != '\n') {
        n = titlechar(s + p, &k);
        if (c + k > width && p > start)
            return word > start ? word : p;
        c += k;
        if (s[p] == ' ' || s[p] == '\t')
            word = p + n;
        p += n;
    }
    return p;
}

static int titlecells(const char *s, int a, int b)
{
    int c = 0, k;
    while (a < b) {
        a += titlechar(s + a, &k);
        c += k;
    }
    return c;
}

static int titlenext(const char *s, int end)
{
    return end + (s[end] == '\n');
}

static int titleline(const char *s, int width, int row)
{
    int p = 0, e;
    while (row-- > 0) {
        e = titleend(s, p, width);
        if (!s[e])
            return e;
        p = titlenext(s, e);
    }
    return p;
}

static int titlecursor(const char *s, int width, int pos, int *col)
{
    int p = 0, e, r = 0;
    while (1) {
        e = titleend(s, p, width);
        if (pos < e || (pos == e && (!s[e] || s[e] == '\n'))) {
            *col = titlecells(s, p, pos);
            if (*col >= width) {
                *col = width - 1;
            }
            return r;
        }
        p = titlenext(s, e);
        r++;
    }
}

static int titleclick(const char *s, int width, int row, int col)
{
    int p = titleline(s, width, row), e = titleend(s, p, width), c = 0, k, n;
    while (p < e) {
        n = titlechar(s + p, &k);
        if (c + k > col)
            break;
        c += k;
        p += n;
    }
    return p;
}

static void titlepaint(const char *s, int y, int x, int w, int h, int first, int role, int pos, int anchor)
{
    int p = titleline(s, w, first), e, r, l, u, lc, uc;
    char b[16384];
    for (r = 0; r < h; r++) {
        int n;
        e = titleend(s, p, w);
        n = e - p;
        if (n >= (int) sizeof b)
            n = sizeof b - 1;
        memcpy(b, s + p, (size_t) n);
        b[n] = 0;
        put(y + r, x, w, role, b);
        if (anchor >= 0 && anchor != pos) {
            l = anchor < pos ? anchor : pos;
            u = anchor > pos ? anchor : pos;
            if (l < p)
                l = p;
            if (u > e)
                u = e;
            while (l < u && ((unsigned char) s[l] & 192) == 128)
                l++;
            while (u > l && ((unsigned char) s[u] & 192) == 128)
                u--;
            if (u > l && u - l < (int) sizeof b) {
                lc = titlecells(s, p, l);
                uc = titlecells(s, p, u);
                memcpy(b, s + l, (size_t)(u - l));
                b[u - l] = 0;
                put(y + r, x + lc, uc - lc, C_DIALOG_HIGHLIGHT, b);
            }
        }
        if (!s[e]) {
            p = e;
            continue;
        }
        p = titlenext(s, e);
    }
}

#include "location.inc"
#include "contactpicker.inc"

static int multilinefield(int f)
{
    return f == EF_TITLE || f == EF_LOCATION || f == EF_NOTES || f == EF_ATTENDEES;
}

static int historyfield(int f)
{
    return f == EF_TITLE || f == EF_LOCATION || f == EF_SZ || f == EF_EZ;
}

typedef struct {
    const char *value;
    long day;
    int sec, zi;
} History;

static int historydatecmp(const void *a, const void *b)
{
    const History *x = a, *y = b;
    if (x->day != y->day)
        return x->day > y->day ? -1 : 1;
    if (x->sec != y->sec)
        return x->sec > y->sec ? -1 : 1;
    return strcmp(x->value, y->value);
}

static int historyvaluecmp(const void *a, const void *b)
{
    const History *x = a, *y = b;
    int n = strcmp(x->value, y->value);
    return n ? n : historydatecmp(a, b);
}

static const char *historyzone(const Date *a)
{
    return a->kind == 1 ? "UTC" : a->kind == 2 ? a->zone : a->kind == 0 ? "floating" : "";
}

static void historyadd(History *items, int *n, const char *value, long day, int sec, int cap)
{
    History *a;
    if (!*value || strlen(value) >= (size_t) cap)
        return;
    a = &items[(*n)++];
    a->value = value;
    a->day = day;
    a->sec = sec;
    a->zi = -1;
}

static int historypicker(char *value, int cap, int field, long cutoff, int omit)
{
    History *items = grow(NULL, (size_t)(ne ? 2 * ne : 1) * sizeof *items);
    long *days = grow(NULL, (size_t)(ne ? ne : 1) * sizeof *days);
    int *secs = grow(NULL, (size_t)(ne ? ne : 1) * sizeof *secs), *matches;
    int i, j, n = 0, count = 0, dirty = 1, selected = 0, top = 0, k, pc = 0, y, x, w, h, room, r, off, preview,
        zonesearch = field == EF_SZ || field == EF_EZ;
    char query[256] = "", line[4096], ds[32], when[32], zlabel[512];
    Date date;
    put(parent_y + parent_h - 3, parent_x + 2, parent_w - 4, C_BAR, "Searching calendar history...");
    screen_present();
    history_latest(cutoff, omit, days, secs);
    daystr(cutoff, when);
    for (i = 0; i < ne; i++)
        if (days[i] != -2147483647L) {
            Event *e = &events[i];
            if (zonesearch) {
                historyadd(items, &n, historyzone(&e->start), days[i], secs[i], cap);
                historyadd(items, &n, historyzone(&e->finish), days[i], secs[i], cap);
            } else
                historyadd(items, &n, field == EF_TITLE ? e->title : e->location, days[i], secs[i], cap);
        }
    free(days);
    free(secs);
    if (n > 1)
        qsort(items, n, sizeof *items, historyvaluecmp);
    for (i = 0, j = 0; i < n; i++)
        if (!i || strcmp(items[i].value, items[i - 1].value)) {
            items[j] = items[i];
            j++;
        }
    n = j;
    if (n > 1)
        qsort(items, n, sizeof *items, historydatecmp);
    if (zonesearch) {
        zones_init();
        for (i = 0; i < n; i++)
            for (j = 0; j < nzones; j++)
                if (!strcmp(items[i].value, zones[j].id)) {
                    items[i].zi = j;
                    break;
                }
    }
    matches = grow(NULL, (size_t)(n ? n : 1) * sizeof *matches);
    memset(&date, 0, sizeof date);
    date.day = cutoff;
    date.kind = 3;
    while (!stopflag) {
        if (dirty) {
            count = 0;
            for (i = 0; i < n; i++)
                if ((zonesearch && items[i].zi >= 0 ? zones_match(items[i].zi, query) : query_all(query, items[i].value,
                    NULL, NULL)))
                    matches[count++] = i;
            dirty = 0;
        }
        box(&y, &x, &w, &h, zonesearch ? "Timezone history" : field == EF_TITLE ? "Title history" : "Location history",
            84, 26);
        if (h < 7 || w < 20)
            break;
        snprintf(line, sizeof line, "Previously used on/before %s", when);
        put(y + 1, x + 2, w - 4, C_ACCENT, line);
        off = pc >= w - 4 ? pc - (w - 5) : 0;
        while (off < pc && ((unsigned char) query[off] & 192) == 128)
            off++;
        put(y + 2, x + 2, w - 4, C_SELECT, query + off);
        preview = !zonesearch && h >= 13 ? 3 : 0;
        room = h - 5 - preview;
        if (selected >= count)
            selected = count - 1;
        if (selected < 0)
            selected = 0;
        if (selected < top)
            top = selected;
        if (selected >= top + room)
            top = selected - room + 1;
        for (r = 0; r < room && r + top < count; r++) {
            i = matches[r + top];
            daystr(items[i].day, ds);
            if (zonesearch && items[i].zi >= 0) {
                zones_label(items[i].zi, date, zlabel, sizeof zlabel);
                snprintf(line, sizeof line, "%s  %s", ds, zlabel);
            } else
                snprintf(line, sizeof line, "%s  %s", ds, items[i].value);
            put(y + 3 + r, x + 2, w - 4, r + top == selected ? C_SELECT : C_NORMAL, line);
        }
        if (!count)
            put(y + 3, x + 2, w - 4, C_DIM, "No matching previously used values.");
        if (preview && count) {
            horizontal(y + h - 5, x + 2, w - 4);
            titlepaint(items[matches[selected]].value, y + h - 4, x + 2, w - 4, 2, 0, C_NORMAL, 0, -1);
        }
        snprintf(line, sizeof line, "%d matches | Enter reuse | Esc cancel", count);
        put(y + h - 2, x + 2, w - 4, C_BAR, line);
        screen_cursor(y + 2, x + 2 + (pc - off < w - 4 ? pc - off : w - 5));
        k = key();
        screen_hide();
        if (k == 27 || k == 3)
            break;
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && mx >= x + 2 && mx < x + w - 2 && my >= y + 3 && my < y + 3 + room && my - y - 3 + top < count) {
                selected = my - y - 3 + top;
                k = 13;
            } else
                continue;
        }
        if (k == UP && selected > 0)
            selected--;
        else if (k == DOWN && selected + 1 < count)
            selected++;
        else if (k == PGUP) {
            selected -= room;
            if (selected < 0)
                selected = 0;
        } else if (k == PGDN) {
            selected += room;
            if (selected >= count)
                selected = count - 1;
        } else if ((k == 13 || k == 10) && count) {
            strcpy(value, items[matches[selected]].value);
            free(items);
            free(matches);
            return 1;
        } else if (insertkey(query, sizeof query, &pc, k)) {
            dirty = 1;
            selected = top = 0;
        }
    }
    free(items);
    free(matches);
    return 0;
}

static int timefield(int f)
{
    return f == EF_ST || f == EF_ET;
}

/* Two independently scrollable columns, five-minute choices with exact typed entry.
 * Existing seconds remain intact if the user keeps the same hour/minute. */
static int timepicker(char *value, const char *fallback, int allowblank)
{
    int hour = 9, minute = 0, second = 0, oh, om, n, k, y, x, w, h, room, hh, mm, i, a, b, part = 0, split, okx,
        cancelx, blankx, digits = 0;
    char line[80], ch[16];
    const char *s = *value ? value : fallback;
    n = sscanf(s, "%d:%d:%d", &hour, &minute, &second);
    if (n < 2 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
        hour = 9;
        minute = second = 0;
    }
    oh = hour;
    om = minute;
    while (!stopflag) {
        box(&y, &x, &w, &h, "Choose time", 52, 24);
        if (h < 8 || w < 20)
            return 0;
        split = x + w / 2;
        room = h - 6;
        hh = hour - room / 2;
        mm = minute / 5 - room / 2;
        if (hh > 24 - room)
            hh = 24 - room;
        if (mm > 12 - room)
            mm = 12 - room;
        if (hh < 0)
            hh = 0;
        if (mm < 0)
            mm = 0;
        snprintf(line, sizeof line, "Time: %02d:%02d", hour, minute);
        put(y + 1, x + 2, w - 4, C_ACCENT, line);
        put(y + 2, x + 2, split - x - 3, part == 0 ? C_BAR : C_NORMAL, "Hour");
        put(y + 2, split, w - (split - x) - 2, part == 1 ? C_BAR : C_NORMAL, "Minute");
        for (i = 0; i < room; i++) {
            a = hh + i;
            b = (mm + i) * 5;
            if (a < 24) {
                snprintf(ch, sizeof ch, " %02d", a);
                put(y + 3 + i, x + 2, split - x - 3, a == hour ? C_SELECT : C_NORMAL, ch);
            }
            if (b < 60) {
                snprintf(ch, sizeof ch, " %02d", b);
                put(y + 3 + i, split, w - (split - x) - 2, b == minute ? C_SELECT : C_NORMAL, ch);
            }
        }
        put(y + h - 3, x + 2, w - 4, C_DIM, allowblank ? "Arrows/0-9 | Tab column | Ctrl-U no end" : "Arrows/0-9 | Tab column | Enter OK");
        okx = x + 2;
        cancelx = x + 9;
        blankx = x + 20;
        put(y + h - 2, okx, 6, C_BUTTON, "[ OK ]");
        put(y + h - 2, cancelx, 10, C_BUTTON, "[ Cancel ]");
        if (allowblank && w >= 31)
            put(y + h - 2, blankx, 10, C_BUTTON, "[ No end ]");
        k = key();
        if (k >= '0' && k <= '9') {
            int *v = part ? &minute : &hour;
            int typed = k - '0';
            if (digits && *v * 10 + typed <= (part ? 59 : 23)) {
                *v = *v * 10 + typed;
                digits = 0;
            } else {
                *v = typed;
                digits = 1;
            }
            continue;
        }
        digits = 0;
        if (k == 27 || k == 3 || k == 'c' || k == 'C')
            return 0;
        if (allowblank && (k == 21 || k == 'n' || k == 'N')) {
            value[0] = 0;
            return 1;
        }
        if (k == MOUSE && leftclick()) {
            if (my == y + h - 2) {
                if (mx >= okx && mx < okx + 6)
                    k = 13;
                else if (mx >= cancelx && mx < cancelx + 10)
                    return 0;
                else if (allowblank && w >= 31 && mx >= blankx && mx < blankx + 10) {
                    value[0] = 0;
                    return 1;
                }
            } else if (my >= y + 3 && my < y + 3 + room && mx >= x + 2 && mx < x + w - 2) {
                i = my - y - 3;
                if (mx < split && hh + i < 24) {
                    hour = hh + i;
                    part = 0;
                } else if (mx >= split && mm + i < 12) {
                    minute = (mm + i) * 5;
                    part = 1;
                }
            }
        } else if (k == MOUSE && wheel())
            k = wheel() < 0 ? UP : DOWN;
        if (k == LEFT)
            part = 0;
        else if (k == RIGHT)
            part = 1;
        else if (k == 9 || k == BTAB)
            part = !part;
        else if (k == UP || k == DOWN || k == PGUP || k == PGDN) {
            int delta = (k == UP || k == PGUP) ? -1 : 1;
            if (k == PGUP || k == PGDN)
                delta *= 5;
            if (part) {
                /* Off-grid values step to the next/previous grid entry. */
                int slot = minute / 5;
                if (delta < 0 && minute % 5) slot++;
                minute = ((slot + 12 + delta) % 12) * 5;
            } else
                hour = (hour + 24 + delta) % 24;
        } else if (k == 13 || k == 10 || k == 'o' || k == 'O') {
            if (hour == oh && minute == om && second)
                snprintf(value, 32, "%02d:%02d:%02d", hour, minute, second);
            else
                snprintf(value, 32, "%02d:%02d", hour, minute);
            return 1;
        }
    }
    return 0;
}

static void editor_buttons(int y, int x, int w, int existing, int field, int *bx, int *bw)
{
    const char *wide[] = { "[ Save ]", "[ Cancel ]", "[ Delete ]" };
    const char *small[] = { "[Save]", "[Cancel]", "[Delete]" };
    const char *tiny[] = { "[S]", "[C]", "[D]" };
    const char **labels = w >= 34 ? wide : w >= 29 ? small : tiny;
    int i, total = 0, n = existing ? 3 : 2, p;
    for (i = 0; i < n; i++)
        total += (int) strlen(labels[i]) + 1;
    p = x + (w - total + 1) / 2;
    for (i = 0; i < n; i++) {
        bx[i] = p;
        bw[i] = (int) strlen(labels[i]);
        put(y, p, bw[i], field == EF_SAVE + i ? C_BUTTON_SEL : C_BUTTON, labels[i]);
        p += bw[i] + 1;
    }
    for (; i < 3; i++)
        bx[i] = bw[i] = 0;
}

static int draft_calendar = -1;

/* A rule belongs to the series, never to a detached occurrence. Offer
 * the scope explicitly rather than leaving the Repeat field inspector-only. */
static int repeat_scope(int allow_inspect)
{
    const char *opts[] = { "Edit recurrence for entire series",
        "Edit recurrence from this occurrence onward",
        "Inspect recurrence relation", "Cancel" };
    const char *editopts[] = { "Entire series", "This and following occurrences", "Cancel" };
    int k = choose("Recurrence options", allow_inspect ? opts : editopts,
        allow_inspect ? 4 : 3, 0);
    return k == 0 ? SCOPE_ALL : k == 1 ? SCOPE_FOLLOWING : k == 2 && allow_inspect ? SCOPE_ONE : -1;
}

static int edit_mode_ex(int ei, Event *draft, int duplicate, int forced_scope, int open_repeat, int compose)
{
    EditForm f, initial;
    Event *e = draft ? draft : ei >= 0 ? &events[ei] : NULL;
    Date a, z, ad, rid;
    EventChange change;
    int scope = SCOPE_ALL, original = ei, follow_date = 0, follow_time = 0;
    int i, y, x, w, h, room, first = 0, field = 0, k, cap, pos = 0, anchor = -1, r, vx, vw, off, ok, fieldrow[EF_COUNT],
        height[EF_COUNT], rowoff[EF_COUNT], scroll[EF_COUNT] = {
        0
    }, shown[EF_COUNT], tc, trr, cy, cx, tw, lines, historyclick, delta, target, btn_x[3], btn_w[3], actioncount = ei >= 0
        ? EF_COUNT : EF_DELETE, button;
    long cutoff, occday = -2147483647L;
    char scratch[2048], localmsg[256] = "", *p, *q;
    const char *v, *tr, *cl;
    if (readonly) {
        strcpy(msg, "Read-only mode");
        return 0;
    }
    if (ei >= 0 && (e->unsafe || !cals[files[e->file].calendar].writable)) {
        strcpy(msg, "Protected or unsupported event: view only.");
        return 0;
    }
    if (ei >= 0) {
        rid = selected_rid(ei);
        if (nlist && occ[list[sel]].event == ei)
            occday = occ[list[sel]].day;
        if (recurring_event(ei)) {
            scope = forced_scope >= 0 ? forced_scope : recurrence_scope("Edit recurring event");
            if (scope < 0)
                return 0;
            if (scope != SCOPE_ONE) {
                ei = event_master(ei);
                if (ei < 0) {
                    strcpy(msg, "Series master not found.");
                    return 0;
                }
                e = &events[ei];
            }
        }
    } else
        memset(&rid, 0, sizeof rid);
    if (!nc) {
        strcpy(msg, "No calendar directory configured");
        return 0;
    }
    memset(&f, 0, sizeof f);
    f.existing = ei >= 0;
    f.scope = scope;
    f.rawbusy = f.rawprivacy = "";
    if (e) {
        if (strlen(e->title) >= sizeof f.title || strlen(e->location) >= sizeof f.location || strlen(e->notes) >= sizeof f.notes
            || strlen(e->rule) >= sizeof f.rule || strlen(e->attendees) >= sizeof f.attendees || strlen(e->reminders) >= sizeof f.reminders) {
            strcpy(msg, "Event text too long to safely edit.");
            return 0;
        }
        strcpy(f.title, e->title);
        strcpy(f.location, e->location);
        strcpy(f.notes, e->notes);
        strcpy(f.rule, e->rule);
        if (!attendee_display(f.attendees, sizeof f.attendees, e->attendees))
            strcpy(f.attendees, e->attendees);
        strcpy(f.reminders, e->reminders);
        a = e->start;
        z = e->finish;
        if (draft) {
            long delta = duplicate ? 0 : focus - a.day;
            a.day += delta;
            z.day += delta;
            if (duplicate)
                f.rule[0] = 0;
        }
        if (scope == SCOPE_ONE) {
            f.rule[0] = 0;
            if (e->rid.kind < 0) {
                a = rid;
                z = occurrence_end(e, rid);
            }
        }
        if (scope == SCOPE_FOLLOWING) {
            a = rid;
            z = occurrence_end(e, rid);
            if (!split_tail_rule(ei, rid, f.rule, sizeof f.rule)) {
                strcpy(msg, error);
                return 0;
            }
        }
        f.calendar = draft ? (draft_calendar >= 0 && draft_calendar < nc && cals[draft_calendar].writable ? draft_calendar
            : default_calendar()) : files[e->file].calendar;
        f.all_day = a.kind == 3;
        f.rawbusy = e->transp;
        f.rawprivacy = e->visibility;
        f.rdates = e->rd && *e->rd;
        f.busy = !strcmp(e->transp, "TRANSPARENT") ? 1 : *e->transp && strcmp(e->transp, "OPAQUE") ? 2 : 0;
        for (i = 0; i < 4; i++)
            if (!strcmp(e->visibility, privacy_values[i]))
                break;
        f.privacy = i;
    } else {
        memset(&a, 0, sizeof a);
        a.day = focus;
        a.sec = new_minutes >= 0 ? new_minutes * 60 : 9 * 3600;
        strcpy(a.zone, localzone);
        a.kind = *localzone ? 2 : 0;
        z = addminutes(a, default_minutes);
        f.calendar = default_calendar();
    }
    if (f.calendar < 0 && *preferred_calendar)
        strcpy(localmsg, "Default calendar unavailable; choose Calendar.");
    datefield(a, f.sd, f.st, f.sz);
    datefield(z, f.ed, f.et, f.ez);
    if (f.all_day) {
        daystr(z.day - 1, f.ed);
        strcpy(f.st, "09:00");
        strcpy(f.et, "");
    } else if (!e || (!e->hasend && !e->hasduration)) {
        follow_date = follow_time = 1;
        default_end(&f, follow_date, follow_time);
    }
    if (f.all_day) {
        strcpy(f.sz, *localzone ? localzone : "floating");
        strcpy(f.ez, f.sz);
    }
    if (ei >= 0 && nlist && occ[list[sel]].event == ei)
        occday = occ[list[sel]].day;
    initial = f;
    pos = (int) strlen(f.title);
    if (open_repeat) {
        field = EF_REPEAT;
        pos = 0;
        ad = formdate(f.sd, f.st, f.sz, f.all_day);
        if (e && ad.kind == 2 && !strcmp(ad.zone, e->start.zone))
            ad.tzref = e->start.tzref;
        if (ad.kind >= 0)
            repeatpicker(f.rule, ad, draft ? NULL : e, rid);
    }
    while (!stopflag) {
        parent_w = 0;
        box(&y, &x, &w, &h, compose ? "New event" : draft ? (duplicate ? "Duplicate event" : "New from template") : e ? (scope == SCOPE_ONE
            ? "Edit event - this occurrence" : scope == SCOPE_FOLLOWING ? "Edit event - this and following" : "Edit event")
            : "New event", 84, rows >= 38 ? 34 : 26);
        parent_x = x;
        parent_y = y;
        parent_w = w;
        parent_h = h;
        room = h - 5;
        if (room < 1 || w < 20)
            break;
        for (i = 0; i < EF_COUNT; i++) {
            height[i] = 1;
            if (multilinefield(i) && room >= 2)
                height[i] = 1 + (room >= 8 ? (i == EF_NOTES ? 5 : 3) : room >= 4 ? 2 : 1);
            if (height[i] > room)
                height[i] = room;
            rowoff[i] = i ? rowoff[i - 1] + height[i - 1] : 0;
            fieldrow[i] = shown[i] = 0;
        }
        target = field < EF_SAVE ? field : EF_REMINDERS;
        if (target < first)
            first = target;
        while (first < target && rowoff[target] - rowoff[first] + height[target] > room)
            first++;
        vx = x + (w >= 42 ? 18 : 13);
        vw = x + w - vx - 2;
        tw = w - 4;
        cy = cx = 0;
        for (i = first, r = y + 1; i < EF_SAVE && r < y + 1 + room; i++, r++) {
            const char *label = fieldnames[i];
            int disabled = f.all_day && (i == EF_ST || i == EF_ET || i == EF_SZ || i == EF_EZ);
            fieldrow[i] = r;
            if (multilinefield(i) && height[i] > 1) {
                v = editable(&f, i, &cap);
                lines = height[i] - 1;
                if (lines > y + room - r)
                    lines = y + room - r;
                shown[i] = lines;
                trr = titlecursor(v, tw, field == i ? pos : 0, &tc);
                if (field == i && lines) {
                    if (trr < scroll[i])
                        scroll[i] = trr;
                    if (trr >= scroll[i] + lines)
                        scroll[i] = trr - lines + 1;
                } else
                    scroll[i] = 0;
                snprintf(scratch, sizeof scratch, "%s%s", label, scroll[i] ? " (scrolled)" : "");
                put(r, x + 2, tw, field == i ? C_ACCENT : C_NORMAL, scratch);
                if (historyfield(i) && tw >= 24)
                    put(r, x + w - 15, 13, C_BUTTON, "[History ^F]");
                if (i == EF_LOCATION && tw >= 39)
                    put(r, x + w - 29, 13, C_BUTTON, "[Lookup F2]");
                if (i == EF_ATTENDEES && tw >= 32)
                    put(r, x + w - 20, 18, C_BUTTON, "[Address Book F2]");
                if (lines)
                    titlepaint(v, r + 1, x + 2, tw, lines, scroll[i], i == field ? C_SELECT : C_NORMAL, pos, i == field
                        ? anchor : -1);
                if (field == i && lines) {
                    cy = r + 1 + trr - scroll[i];
                    cx = x + 2 + tc;
                }
                r += lines;
                continue;
            }
            if (i == EF_ED && f.all_day)
                label = "End (incl.)";
            put(r, x + 2, vx - x - 3, disabled ? C_DIM : i == field ? C_ACCENT : C_NORMAL, label);
            v = showfield(&f, i, scratch, sizeof scratch);
            off = 0;
            if (i == field && editable(&f, i, &cap) && !disabled && pos >= vw) {
                off = pos - vw + 1;
                while (v[off] && ((unsigned char) v[off] & 192) == 128)
                    off++;
            }
            put(r, vx, historyfield(i) && !disabled && w >= 55 ? vw - 13 : (timefield(i) || datefield_edit(i)) && !disabled && w >= 35
                ? vw - 11 : vw, i == field ? C_SELECT : disabled ? C_DIM : C_NORMAL, v + off);
            if (historyfield(i) && !disabled && w >= 55)
                put(r, x + w - 15, 13, C_BUTTON, "[History ^F]");
            if ((timefield(i) || datefield_edit(i)) && !disabled && w >= 35)
                put(r, x + w - 13, 11, C_BUTTON, datefield_edit(i) ? "[Pick date]" : "[Pick time]");
            if (i == field && editable(&f, i, &cap) && !disabled) {
                cy = r;
                cx = vx + titlecells(v, off, pos);
                if (cx >= vx + vw)
                    cx = vx + vw - 1;
            }
            if (i == field && anchor >= 0 && anchor != pos && editable(&f, i, &cap) && !disabled) {
                int l = anchor < pos ? anchor : pos, u = anchor > pos ? anchor : pos;
                if (l < off)
                    l = off;
                if (u > off + vw)
                    u = off + vw;
                if (u > l && u - l < (int) sizeof scratch) {
                    memcpy(scratch, v + l, u - l);
                    scratch[u - l] = 0;
                    put(r, vx + l - off, u - l, C_DIALOG_HIGHLIGHT, scratch);
                }
            }
        }
        snprintf(scratch, sizeof scratch, "%s", *localmsg ? localmsg : field == EF_ATTENDEES ? "F2 Address Book | Name <email> or email per line"
            : field == EF_REMINDERS ? (e && e->other_alarms ? "Minutes before start; other alarm types preserved" : "Minutes before start, comma separated (0 = at start)"
            ) : field == EF_LOCATION ? "F2 lookup | Ctrl-F history | Enter newline | Ctrl-S save" : historyfield(field) ? "Ctrl-F history | Tab fields | Ctrl-S save | Esc"
            : datefield_edit(field) ? "Type date | Enter picker | Tab | Ctrl-S save" : timefield(field) ? "Type time | Enter picker | Tab | Ctrl-S save" : multilinefield(field) ? "Enter newline | Tab fields | Ctrl-S save | Esc"
            : field == EF_REPEAT && scope == SCOPE_ONE ? "Enter: edit series recurrence or inspect | Ctrl-S save"
            : "Tab fields | Enter choose | Ctrl-S save | Esc");
        put(y + h - 3, x + 2, w - 4, C_DIM, scratch);
        put(y + h - 4, x + 2, w - 4, C_DIM, f.all_day ? "All-day end date inclusive." : "Blank end = default duration; zones are wall-clock.");
        editor_buttons(y + h - 2, x, w, ei >= 0, field, btn_x, btn_w);
        p = editable(&f, field, &cap);
        if (cy)
            screen_cursor(cy, cx);
        else
            screen_hide();
        k = key();
        screen_hide();
        localmsg[0] = 0;
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && my == y + h - 2) {
                for (button = 0; button < 3; button++)
                    if (btn_w[button] && mx >= btn_x[button] && mx < btn_x[button] + btn_w[button])
                        break;
                if (button == 3)
                    continue;
                field = EF_SAVE + button;
                p = NULL;
                k = 13;
            } else if (leftclick() && mx >= x + 1 && mx < x + w - 1 && my >= y + 1 && my < y + 1 + room) {
                for (i = 0; i < EF_COUNT; i++)
                    if (fieldrow[i] && my >= fieldrow[i] && my <= fieldrow[i] + shown[i])
                        break;
                if (i == EF_COUNT)
                    continue;
                field = i;
                p = editable(&f, field, &cap);
                anchor = -1;
                pos = p ? (int) strlen(p) : 0;
                historyclick = historyfield(i) && my == fieldrow[i] && mx >= x + w - 15 && mx < x + w - 2 && ((multilinefield(i)
                    && tw >= 24) || (!multilinefield(i) && w >= 55));
                if (i == EF_ATTENDEES && height[i] > 1 && my == fieldrow[i] &&
                    tw >= 32 && mx >= x + w - 20 && mx < x + w - 2)
                    k = F2;
                else if (i == EF_LOCATION && height[i] > 1 && my == fieldrow[i] && tw >= 39 &&
                    mx >= x + w - 29 && mx < x + w - 16)
                    k = F2;
                else if (historyclick)
                    k = 6;
                else if ((datefield_edit(i) || (timefield(i) && !f.all_day)) && w >= 35 && mx >= x + w - 13 && mx < x + w - 2)
                    k = F2;
                else if (shown[i] && my > fieldrow[i]) {
                    pos = titleclick(p, tw, scroll[i] + my - fieldrow[i] - 1, mx > x + 2 ? mx - x - 2 : 0);
                    continue;
                } else if (!p)
                    k = 13;
                else {
                    if (!shown[i] && mx >= vx) {
                        pos = mx - vx;
                        if (pos > (int) strlen(p))
                            pos = (int) strlen(p);
                        while (pos > 0 && ((unsigned char) p[pos] & 192) == 128)
                            pos--;
                    }
                    continue;
                }
            } else
                continue;
        }
        if (k == F2 && field == EF_ATTENDEES) {
            if (contact_pick(f.attendees, sizeof f.attendees, localmsg)) {
                pos = (int)strlen(f.attendees);
                anchor = -1;
            }
            continue;
        }
        if (k == F2 && field == EF_LOCATION) {
            if (location_lookup(f.location, sizeof f.location, localmsg)) {
                pos = (int)strlen(f.location);
                anchor = -1;
            }
            continue;
        }
        if (k == 6 && historyfield(field)) {
            if (f.all_day && (field == EF_SZ || field == EF_EZ))
                continue;
            ad = parsedate(f.sd, today());
            if (ad.kind < 0) {
                strcpy(localmsg, "Enter a valid start date before searching history.");
                continue;
            }
            cutoff = ad.day;
            if (e && ad.day == e->start.day && occday != -2147483647L)
                cutoff = occday;
            if (field == EF_SZ || field == EF_EZ) {
                p = field == EF_SZ ? f.sz : f.ez;
                cap = sizeof f.sz;
            }
            if (field == EF_SZ)
                strcpy(scratch, f.sz);
            if (historypicker(p, cap, field, cutoff, ei)) {
                if (field == EF_SZ && !strcmp(f.ez, scratch))
                    strcpy(f.ez, f.sz);
                pos = (int) strlen(p);
                anchor = -1;
            }
            continue;
        }
        if (datefield_edit(field) && (k == 13 || k == 10 || k == F2)) {
            ad = parsedate(f.sd, today());
            if (ad.kind < 0) { ad = today(); ad.day = focus; }
            if (datepicker(field == EF_SD ? f.sd : f.ed, ad, field == EF_ED)) {
                if (field == EF_ED) follow_date = 0;
                else default_end(&f, follow_date, follow_time);
                p = editable(&f, field, &cap);
                pos = (int)strlen(p); anchor = -1;
            }
            continue;
        }
        if (timefield(field) && !f.all_day && (k == 13 || k == 10 || k == F2)) {
            if (timepicker(field == EF_ST ? f.st : f.et, f.st, field == EF_ET)) {
                if (field == EF_ET)
                    follow_time = 0;
                else
                    default_end(&f, follow_date, follow_time);
                p = editable(&f, field, &cap);
                pos = (int) strlen(p);
                anchor = -1;
            }
            continue;
        }
        if (k == 27 || (field == EF_CANCEL && (k == 13 || k == 10 || k == ' ')))
            break;
        if (field == EF_DELETE && (k == 13 || k == 10 || k == ' ')) {
            if (request_delete_scope(original, scope, rid))
                return 0;
            strcpy(localmsg, msg);
            msg[0] = 0;
            continue;
        }
        if (k == 19 || (field == EF_SAVE && (k == 13 || k == 10 || k == ' '))) {
            if (f.calendar < 0) {
                strcpy(localmsg, "Choose a writable calendar before saving.");
                continue;
            }
            a = formdate(f.sd, f.st, f.sz, f.all_day);
            if (e && a.kind == 2 && !strcmp(a.zone, e->start.zone))
                a.tzref = e->start.tzref;
            if (f.all_day) {
                z = formdate(*f.ed ? f.ed : f.sd, "", "floating", 1);
                if (z.kind >= 0)
                    z.day++;
            } else if (!*f.et) {
                z = addminutes(a, default_minutes);
            } else {
                z = formdate(*f.ed ? f.ed : f.sd, f.et, f.ez, 0);
                if (e && z.kind == 2 && !strcmp(z.zone, e->finish.zone))
                    z.tzref = e->finish.tzref;
            }
            if (a.kind < 0 || z.kind < 0) {
                strcpy(localmsg, "Invalid date/time; use YYYY-MM-DD and HH:MM[:SS]");
                continue;
            }
            tr = f.busy == 2 ? NULL : f.busy == 1 ? "TRANSPARENT" : "OPAQUE";
            cl = f.privacy == 4 ? NULL : privacy_values[f.privacy];
            /* Avoid creating new default CLASS/TRANSP properties on edits if unchanged. */
            if (ei >= 0 && ((f.busy == 0 && !*e->transp) || (tr && !strcmp(tr, e->transp))))
                tr = NULL;
            if (ei >= 0 && cl && !strcmp(cl, e->visibility))
                cl = NULL;
            memset(&change, 0, sizeof change);
            change.start = a;
            change.end = z;
            change.title = f.title;
            change.location = f.location;
            change.notes = f.notes;
            change.rule = f.rule;
            change.transp = tr;
            change.visibility = cl;
            change.attendees = ei >= 0 && !strcmp(initial.attendees, f.attendees) ? NULL : f.attendees;
            change.reminders = ei >= 0 && !strcmp(e->reminders, f.reminders) ? NULL : f.reminders;
            progress_begin();
            ok = mutate_reconciled(ei, f.calendar, scope, rid, &change);
            /* Parsing a refreshed resource may relocate the event array. */
            if (ei >= 0) e = &events[ei];
            progress_end();
            if (ok) {
                a = change.start;
                if (a.kind != 3) {
                    zones_remember(f.sz);
                    if (strcmp(f.sz, f.ez))
                        zones_remember(f.ez);
                }
                writecal = f.calendar;
                parent_w = 0;
                if (compose)
                    return 1;
                if (scope == SCOPE_ALL)
                    reload_saved(f.calendar, a);
                else
                    reload_saved_occurrence(f.calendar, a, rid, scope);
                strcpy(msg, "Event saved. Sync using vdirsyncer.");
                return 1;
            }
            if (!strncmp(error, "Both you and", 12)) {
                if (confirm_detail("Discard your edits and reload this appointment?", error)) {
                    int refreshed = refresh_appointment(ei);
                    if (refreshed >= 0) {
                        parent_w = 0;
                        rebuild_keep();
                        return edit_mode_ex(ei, NULL, 0, -1, 0, 0);
                    }
                }
            }
            strcpy(localmsg, error);
            continue;
        }
        if (k == RESIZE)
            continue;
        if (multilinefield(field) && p && (k == UP || k == DOWN)) {
            trr = titlecursor(p, tw, pos, &tc);
            delta = k == UP ? -1 : 1;
            if (trr + delta >= 0 && (delta < 0 || p[titleend(p, titleline(p, tw, trr), tw)])) {
                pos = titleclick(p, tw, trr + delta, tc);
                anchor = -1;
                continue;
            }
        }
        if (field >= EF_SAVE && (k == LEFT || k == RIGHT)) {
            field = EF_SAVE + (field - EF_SAVE + (k == LEFT ? actioncount - EF_SAVE - 1 : 1)) % (actioncount - EF_SAVE);
            continue;
        }
        if (k == UP || k == DOWN || k == 9 || k == BTAB || ((k == 13 || k == 10) && p && field != EF_NOTES &&
            field != EF_LOCATION && field != EF_ATTENDEES)) {
            field = (field + ((k == UP || k == BTAB) ? actioncount - 1 : 1)) % actioncount;
            p = editable(&f, field, &cap);
            pos = p ? (int) strlen(p) : 0;
            anchor = -1;
            continue;
        }
        if (p && !(f.all_day && (field == EF_ST || field == EF_ET))) {
            if ((k == 13 || k == 10) && multilinefield(field))
                k = '\n';
            if (field == EF_SD || field == EF_ST || field == EF_ED || field == EF_ET)
                strcpy(scratch, p);
            textkey(p, cap, &pos, &anchor, k, multilinefield(field));
            if ((field == EF_SD || field == EF_ST || field == EF_ED || field == EF_ET) && strcmp(scratch, p)) {
                if (field == EF_ED)
                    follow_date = 0;
                else if (field == EF_ET)
                    follow_time = 0;
                else
                    default_end(&f, follow_date, follow_time);
            }
            continue;
        }
        if (k != 13 && k != 10 && k != ' ')
            continue;
        switch (field) {
        case EF_CAL:
            if (scope == SCOPE_ONE) {
                strcpy(localmsg, "One occurrence must stay in its series calendar.");
                break;
            }
            i = choose_calendar("Calendar", f.calendar);
            if (i >= 0) {
                if (!cals[i].writable)
                    strcpy(localmsg, "Calendar is read-only.");
                else
                    f.calendar = i;
            }
            break;
        case EF_ALL:
            f.all_day = !f.all_day;
            if (!f.all_day && !*f.st)
                strcpy(f.st, "09:00");
            default_end(&f, follow_date, follow_time);
            break;
        case EF_SZ:
        case EF_EZ:
            if (f.all_day)
                break;
            ad = parsedate(field == EF_SZ ? f.sd : (*f.ed ? f.ed : f.sd), today());
            if (ad.kind < 0)
                ad = today();
            if (field == EF_SZ) {
                strcpy(scratch, f.sz);
                if (zonepicker(f.sz, ad) && !strcmp(f.ez, scratch))
                    strcpy(f.ez, f.sz);
            } else
                zonepicker(f.ez, ad);
            break;
        case EF_REPEAT:
            if (scope == SCOPE_ONE) {
                int target_scope = repeat_scope(1);
                if (target_scope == SCOPE_ONE)
                    recurrence_details(e, f.rule, rid);
                else if (target_scope >= 0) {
                    if (memcmp(&f, &initial, sizeof f) &&
                        !confirm("Switch recurrence scope? Unsaved occurrence edits will be discarded."))
                        break;
                    parent_w = 0;
                    return edit_mode_ex(original, NULL, 0, target_scope, 1, 0);
                }
                break;
            }
            ad = formdate(f.sd, f.st, f.sz, f.all_day);
            if (e && ad.kind == 2 && !strcmp(ad.zone, e->start.zone))
                ad.tzref = e->start.tzref;
            if (ad.kind >= 0) {
                q = dupstr(f.rule);
                if (!repeatpicker(f.rule, ad, draft ? NULL : e, rid))
                    strcpy(f.rule, q);
                free(q);
            } else
                strcpy(localmsg, "Enter valid start before choosing recurrence.");
            break;
        case EF_BUSY:
            {
                const char *opts[] = { "Busy", "Free" };
                i = choose("Show as", opts, 2, f.busy == 1 ? 1 : 0);
                if (i >= 0)
                    f.busy = i;
            }
            break;
        case EF_CLASS:
            i = choose("Visibility", privacy_names, 4, f.privacy < 4 ? f.privacy : 0);
            if (i >= 0)
                f.privacy = i;
            break;
        }
    }
    parent_w = 0;
    strcpy(msg, "Event editing cancelled.");
    return 0;
}

static void edit_mode(int ei, Event *draft, int duplicate)
{
    edit_mode_ex(ei, draft, duplicate, -1, 0, 0);
}

static void edit_recurrence(int ei)
{
    int scope = SCOPE_ALL, r = refresh_appointment(ei);
    if (r < 0) { strcpy(msg, error); return; }
    if (r > 0) rebuild_keep();
    if (readonly || events[ei].unsafe || !cals[files[events[ei].file].calendar].writable) {
        strcpy(msg, "Protected or read-only event.");
        return;
    }
    if (recurring_event(ei)) scope = repeat_scope(0);
    if (scope >= 0) edit_mode_ex(ei, NULL, 0, scope, 1, 0);
}

static void edit(int ei)
{
    int r = refresh_appointment(ei);
    if (r < 0) { strcpy(msg, error); return; }
    if (r > 0) rebuild_keep();
    edit_mode(ei, NULL, 0);
}

static void duplicate_event(void)
{
    Event copy;
    Occ *o;
    if (!nlist)
        return;
    o = &occ[list[sel]];
    copy = events[o->event];
    copy.start = o->original;
    copy.finish = occurrence_end(&events[o->event], copy.start);
    copy.rule = "";
    copy.attendees = "";
    copy.hasend = 1;
    draft_calendar = files[copy.file].calendar;
    focus = copy.start.kind == 3 ? copy.start.day : localdate(epoch(copy.start)).day;
    edit_mode(-1, &copy, 1);
    draft_calendar = -1;
}
