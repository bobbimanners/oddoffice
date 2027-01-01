#include "cal.h"
#include <fcntl.h>
#include <limits.h>
#include <sys/time.h>
File *files;
int nf;
Event *events;
int ne;
Calendar *cals;
int nc;
Occ *occ;
int no;
int warnings, default_minutes;
void (*calendar_progress)(void);
char saved_uid[512];
static int *overrides, nov;
static size_t event_cap, file_cap, override_cap;
char error[256], localzone[128];
char conflict_local[512], conflict_disk[512];
static char origzone[256];
static int origset;

/* Allocation and dynamic string helpers. */
void *grow(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fprintf(stderr, "oddcal: out of memory\n");
        exit(1);
    }
    return q;
}

/* Grow large append-only tables geometrically, with bounded slack.
 * Capacity is separate from logical length (including staged refreshes). */
static void *reserve(void *p, size_t *cap, size_t need, size_t width)
{
    size_t limit = (size_t)-1 / width, n = *cap;
    if (need <= n)
        return p;
    if (need > limit) {
        fprintf(stderr, "oddcal: array too large\n");
        exit(1);
    }
    if (!n)
        n = limit < 32 ? limit : 32;
    while (n < need) {
        size_t step = n / 2 + 1;
        n = step > limit - n ? limit : n + step;
    }
    p = grow(p, n * width);
    *cap = n;
    return p;
}

char *dupstr(const char *s)
{
    char *p = grow(NULL, strlen(s) + 1);
    strcpy(p, s);
    return p;
}

void add(Buf *b, const char *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2 + 64;
        b->s = grow(b->s, b->cap);
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}

void str(Buf *b, const char *s)
{
    add(b, s, strlen(s));
}

/* Civil dates use days relative to 1970-01-01; time-of-day is separate. */
static int leap(int y)
{
    return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
}

int monthdays(int y, int m)
{
    static int d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 ? 28 + leap(y) : d[m - 1];
}

static long before(int y)
{
    long a = y - 1;
    return 365 * a + a / 4 - a / 100 + a / 400;
}

long civil(int y, int m, int d)
{
    long n = before(y) - before(1970) + d - 1;
    int i;
    for (i = 1; i < m; i++)
        n += monthdays(y, i);
    return n;
}

void ymd(long n, int *y, int *m, int *d)
{
    int a = 1970 + (int)(n / 365);
    while (civil(a, 1, 1) > n)
        a--;
    while (civil(a + 1, 1, 1) <= n)
        a++;
    n -= civil(a, 1, 1);
    *y = a;
    *m = 1;
    while (n >= monthdays(a, *m)) {
        n -= monthdays(a, *m);
        (*m)++;
    }
    *d = (int) n + 1;
}

int weekday(long d)
{
    int w = (int)((d + 3) % 7);
    return w < 0 ? w + 7 : w;
}

void daystr(long d, char *s)
{
    int y, m, a;
    ymd(d, &y, &m, &a);
    sprintf(s, "%04d-%02d-%02d", y, m, a);
}

static int num(const char *s, int n)
{
    int a = 0;
    while (n--) {
        if (!isdigit((unsigned char) *s))
            return -1;
        a = a * 10 + *s++ - '0';
    }
    return a;
}

Date dateparse(const char *s, int kind, const char *zone)
{
    Date a;
    int y, m, d, h, mi, se;
    memset(&a, 0, sizeof a);
    a.kind = -1;
    if (strlen(s) < 8)
        return a;
    y = num(s, 4);
    m = num(s + 4, 2);
    d = num(s + 6, 2);
    if (y < 1600 || y > 9999 || (sizeof(long) == 4 && (y < 1902 || y > 2037)) || m < 1 || m > 12 || d < 1 || d > monthdays(y,
        m))
        return a;
    a.day = civil(y, m, d);
    if (strlen(s) == 8) {
        a.kind = 3;
        return a;
    }
    if (strlen(s) != 15 && strlen(s) != 16)
        return a;
    if (s[8] != 'T' || (strlen(s) == 16 && s[15] != 'Z'))
        return a;
    h = num(s + 9, 2);
    mi = num(s + 11, 2);
    se = num(s + 13, 2);
    if (h < 0 || h > 23 || mi < 0 || mi > 59 || se < 0 || se > 60)
        return a;
    a.sec = h * 3600 + mi * 60 + se;
    a.kind = s[15] == 'Z' ? 1 : kind;
    if (a.kind == 2) {
        strncpy(a.zone, zone, 127);
        a.zone[127] = 0;
    }
    return a;
}

void datestr(Date a, char *s)
{
    int y, m, d;
    ymd(a.day, &y, &m, &d);
    if (a.kind == 3)
        sprintf(s, "%04d%02d%02d", y, m, d);
    else
        sprintf(s, "%04d%02d%02dT%02d%02d%02d%s", y, m, d, a.sec / 3600, a.sec / 60 % 60, a.sec % 60, a.kind == 1
            ? "Z" : "");
}

/* System timezone conversion. Embedded VTIMEZONE definitions are handled below. */
void zoneinit(const char *z)
{
    const char *e = getenv("TZ"), *p;
    FILE *f;
    size_t n;
    char link[512];
    ssize_t k;
    if (e) {
        origset = 1;
        strncpy(origzone, e, sizeof origzone - 1);
    }
    if (z && *z) {
        strncpy(localzone, z, 127);
        setenv("TZ", z, 1);
        tzset();
        origset = 1;
        strncpy(origzone, z, sizeof origzone - 1);
        return;
    }
    if (e && *e) {
        if (zonevalid(e))
            strncpy(localzone, e, 127);
        return;
    }
    f = fopen("/etc/timezone", "r");
    if (f) {
        if (fgets(localzone, sizeof localzone, f)) {
            n = strcspn(localzone, "\r\n");
            localzone[n] = 0;
        }
        fclose(f);
        if (!zonevalid(localzone))
            localzone[0] = 0;
    }
    if (!*localzone) {
        k = readlink("/etc/localtime", link, sizeof link - 1);
        if (k > 0) {
            link[k] = 0;
            p = strstr(link, "zoneinfo/");
            if (p && zonevalid(p + 9))
                snprintf(localzone, sizeof localzone, "%s", p + 9);
        }
    }
}

static int zoffset(int, long, int);
static int zlookup(int, const char *);
static void tzscan(int);
static void tzfree(void);
static int parsing_file = -1;

static void restorezone(void)
{
    if (origset)
        setenv("TZ", origzone, 1);
    else
        unsetenv("TZ");
    tzset();
}

long epoch(Date a)
{
    struct tm t;
    int y, m, d, changed = 0;
    time_t v;
    if (a.kind == 1)
        return a.day * 86400L + a.sec;
    if (a.kind == 2 && a.tzref > 0) {
        long wall = a.day * 86400L + a.sec;
        return wall - zoffset(a.tzref, wall, 1);
    }
    ymd(a.day, &y, &m, &d);
    memset(&t, 0, sizeof t);
    t.tm_year = y - 1900;
    t.tm_mon = m - 1;
    t.tm_mday = d;
    t.tm_hour = a.sec / 3600;
    t.tm_min = a.sec / 60 % 60;
    t.tm_sec = a.sec % 60;
    t.tm_isdst = -1;
    if (a.kind == 2 && strcmp(a.zone, localzone)) {
        setenv("TZ", a.zone, 1);
        tzset();
        changed = 1;
    }
    v = mktime(&t);
    if (changed)
        restorezone();
    return (long) v;
}

Date localdate(long e)
{
    Date a;
    time_t t = (time_t) e;
    struct tm *p = localtime(&t);
    memset(&a, 0, sizeof a);
    if (!p) {
        a.kind = -1;
        return a;
    }
    a.day = civil(p->tm_year + 1900, p->tm_mon + 1, p->tm_mday);
    a.sec = p->tm_hour * 3600 + p->tm_min * 60 + p->tm_sec;
    return a;
}

Date today(void)
{
    return localdate((long) time(NULL));
}

/* File loading and iCalendar content-line parsing. */
static char *readfile(const char *p)
{
    FILE *f = fopen(p, "rb");
    char block[4096];
    size_t n;
    Buf b = { 0, 0, 0 };
    if (!f)
        return NULL;
    while ((n = fread(block, 1, sizeof block, f)) != 0) {
        add(&b, block, n);
        if (b.n > 16 * 1024 * 1024) {
            free(b.s);
            fclose(f);
            return NULL;
        }
    }
    if (ferror(f)) {
        free(b.s);
        b.s = NULL;
    }
    fclose(f);
    /* Retained source snapshots need their bytes, not the builder slack. */
    if (b.s && b.cap > b.n + 1)
        b.s = grow(b.s, b.n + 1);
    return b.s;
}

/* One unfolded line, retaining byte offsets for lossless component edits. */
static char *line(const char *s, int *pos, int *first)
{
    Buf b = { 0, 0, 0 };
    int i = *pos, j;
    if (!s[i])
        return NULL;
    *first = i;
    do {
        j = i;
        while (s[i] && s[i] != '\r' && s[i] != '\n')
            i++;
        add(&b, s + j, (size_t)(i - j));
        if (s[i] == '\r')
            i++;
        if (s[i] == '\n')
            i++;
        if (s[i] != ' ' && s[i] != '\t')
            break;
        i++;
    }
    while (s[i]);
    *pos = i;
    return b.s ? b.s : dupstr("");
}

static char *unescape(const char *s)
{
    Buf b = { 0, 0, 0 };
    while (*s) {
        if (*s == '\\' && s[1]) {
            s++;
            if (*s == 'n' || *s == 'N') {
                str(&b, "\n");
                s++;
                continue;
            }
        }
        add(&b, s++, 1);
    }
    return b.s ? b.s : dupstr("");
}

static void set(char **p, const char *s)
{
    free(*p);
    *p = dupstr(s);
}

static void append(char **p, const char *s)
{
    Buf b = { 0, 0, 0 };
    if (*p && **p) {
        str(&b, *p);
        str(&b, ",");
    }
    str(&b, s);
    free(*p);
    *p = b.s;
}

static char *colon(char *s)
{
    int q = 0;
    for (; *s; s++) {
        if (*s == '"')
            q = !q;
        if (*s == ':' && !q)
            return s;
    }
    return NULL;
}

static Date propdate(const char *key, const char *s)
{
    char zone[128];
    const char *p = key;
    int i = 0;
    while (*p && (*p != ';' || strncasecmp(p + 1, "TZID=", 5)))
        p++;
    if (!*p)
        return dateparse(s, 0, "");
    p += 6;
    if (*p == '"')
        p++;
    while (*p && *p != ';' && *p != '"' && i < 127)
        zone[i++] = *p++;
    zone[i] = 0;
    {
        Date a = dateparse(s, 2, zone);
        if (a.kind == 2)
            a.tzref = zlookup(parsing_file, zone);
        return a;
    }
}

int zonevalid(const char *z)
{
    static struct {
        char name[128];
        int ok;
    } cache[128];
    static int used;
    char p[512], magic[4];
    FILE *f;
    int i, ok;
    if (!*z || *z == '/' || strstr(z, "..") || strlen(z) > 127 || strpbrk(z, ";:\r\n"))
        return 0;
    for (i = 0; i < used; i++)
        if (!strcmp(cache[i].name, z))
            return cache[i].ok;
    snprintf(p, sizeof p, "/usr/share/zoneinfo/%s", z);
    f = fopen(p, "rb");
    ok = 0;
    if (f) {
        ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "TZif", 4);
        fclose(f);
    }
    if (used < 128) {
        strcpy(cache[used].name, z);
        cache[used++].ok = ok;
    }
    return ok;
}

static int knownzone(Date a)
{
    return a.kind != 2 || a.tzref > 0 || (a.tzref == 0 && zonevalid(a.zone));
}

Date zonedate(long e, const char *z)
{
    Date a;
    int changed = 0;
    if (z && *z && strcmp(z, "floating") && strcmp(z, localzone)) {
        setenv("TZ", z, 1);
        tzset();
        changed = 1;
    }
    a = localdate(e);
    if (changed)
        restorezone();
    if (z && *z && strcmp(z, "floating")) {
        a.kind = !strcmp(z, "UTC") ? 1 : 2;
        strncpy(a.zone, z, 127);
        a.zone[127] = 0;
    }
    return a;
}

Date date_in_zone(long e, Date base)
{
    if (base.kind == 2 && base.tzref > 0) {
        long t = e + zoffset(base.tzref, e, 0);
        base.day = t / 86400L;
        base.sec = (int)(t % 86400L);
        if (base.sec < 0) {
            base.day--;
            base.sec += 86400;
        }
        return base;
    }
    return zonedate(e, base.kind == 1 ? "UTC" : base.kind == 2 ? base.zone : "floating");
}

Date addminutes(Date a, int minutes)
{
    long n;
    if (a.kind < 0)
        return a;
    if (a.kind != 3 && minutes && knownzone(a))
        return date_in_zone(epoch(a) + (long) minutes * 60L, a);
    n = (long) a.sec + (long) minutes * 60L;
    a.day += n / 86400L;
    a.sec = (int)(n % 86400L);
    if (a.sec < 0) {
        a.day--;
        a.sec += 86400;
    }
    return a;
}

int samewall(Date a, Date b)
{
    return a.kind == b.kind && a.day == b.day && a.sec == b.sec && (a.kind != 2 || !strcmp(a.zone, b.zone));
}

/* ISO date or local wall clock, allowing optional seconds and Z. */
/* User-facing date parsing, including relative date expressions. */
static Date parsedate_iso(const char *s, Date base)
{
    char b[64];
    int y, m, d, h, mi, se = 0, n;
    Date a;
    size_t len = strlen(s);
    memset(&a, 0, sizeof a);
    a.kind = -1;
    if (len == 10 && s[4] == '-' && s[7] == '-') {
        y = num(s, 4);
        m = num(s + 5, 2);
        d = num(s + 8, 2);
        if (y < 0 || m < 0 || d < 0)
            return a;
        sprintf(b, "%04d%02d%02d", y, m, d);
        return dateparse(b, 3, "");
    }
    if (len != 16 && len != 17 && len != 19 && len != 20)
        return a;
    if (s[4] != '-' || s[7] != '-' || (s[10] != ' ' && s[10] != 'T') || s[13] != ':')
        return a;
    y = num(s, 4);
    m = num(s + 5, 2);
    d = num(s + 8, 2);
    h = num(s + 11, 2);
    mi = num(s + 14, 2);
    n = 16;
    if (len >= 19) {
        if (s[16] != ':')
            return a;
        se = num(s + 17, 2);
        n = 19;
    }
    if (len > (size_t) n && s[n] != 'Z')
        return a;
    if (y < 0 || m < 0 || d < 0 || h < 0 || mi < 0 || se < 0)
        return a;
    if (base.kind == 3 || base.kind < 0) {
        base.kind = *localzone ? 2 : 0;
        strcpy(base.zone, localzone);
    }
    sprintf(b, "%04d%02d%02dT%02d%02d%02d%s", y, m, d, h, mi, se, base.kind == 1 || s[n] == 'Z' ? "Z" : "");
    a = dateparse(b, base.kind == 2 ? 2 : 0, base.zone);
    if (a.kind == 2)
        a.tzref = base.tzref;
    return a;
}

/* Relative dates refer to the calendar's current local day (or the explicit
 * timezone supplied for the wall-clock date). Time-only uses base.day. */
Date parsedate(const char *s, Date base)
{
    static const char *names[] = {
        "monday",
        "tuesday",
        "wednesday",
        "thursday",
        "friday",
        "saturday",
        "sunday"
    };
    static const char *shortnames[] = { "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
    Date a, now;
    char buf[128], first[32], word[32], ds[32];
    const char *p, *end;
    long day;
    size_t n;
    int dir = 0, i, d;
    while (isspace((unsigned char) *s))
        s++;
    n = strlen(s);
    while (n && isspace((unsigned char) s[n - 1]))
        n--;
    memset(&a, 0, sizeof a);
    a.kind = -1;
    if (!n || n >= sizeof buf)
        return a;
    memcpy(buf, s, n);
    buf[n] = 0;
    a = parsedate_iso(buf, base);
    if (a.kind >= 0)
        return a;
    now = today();
    if (base.kind == 1)
        now = zonedate((long) time(NULL), "UTC");
    else if (base.kind == 2 && knownzone(base))
        now = date_in_zone((long) time(NULL), base);
    day = now.day;
    p = buf;
    end = p;
    while (*end && !isspace((unsigned char) *end))
        end++;
    n = (size_t)(end - p);
    if (n >= sizeof first)
        return a;
    memcpy(first, p, n);
    first[n] = 0;
    p = end;
    while (isspace((unsigned char) *p))
        p++;
    if (!strcasecmp(first, "today")) {
    } else if (!strcasecmp(first, "tomorrow"))
        day++;
    else if (!strcasecmp(first, "yesterday"))
        day--;
    else if (strchr(first, ':') && !*p) {
        daystr(base.day, ds);
        snprintf(buf, sizeof buf, "%s %s", ds, first);
        return parsedate_iso(buf, base);
    } else {
        if (!strcasecmp(first, "next") || !strcasecmp(first, "last") || !strcasecmp(first, "previous") || !strcasecmp(first,
            "this")) {
            dir = !strcasecmp(first, "next") ? 1 : !strcasecmp(first, "this") ? 2 : -1;
            end = p;
            while (*end && !isspace((unsigned char) *end))
                end++;
            n = (size_t)(end - p);
            if (!n || n >= sizeof word)
                return a;
            memcpy(word, p, n);
            word[n] = 0;
            p = end;
            while (isspace((unsigned char) *p))
                p++;
        } else
            strcpy(word, first);
        if (!strcasecmp(word, "week") && dir) {
            day += dir == 2 ? 0 : dir * 7;
        } else {
            for (i = 0; i < 7; i++)
                if (!strcasecmp(word, names[i]) || !strcasecmp(word, shortnames[i]))
                    break;
            if (i == 7)
                return a;
            if (dir < 0) {
                d = (weekday(day) - i + 7) % 7;
                day -= d ? d : 7;
            } else if (dir == 2)
                day += i - weekday(day);
            else {
                d = (i - weekday(day) + 7) % 7;
                day += d ? d : dir == 1 ? 7 : 0;
            }
        }
    }
    daystr(day, ds);
    if (*p) {
        char stamp[128];
        if (snprintf(stamp, sizeof stamp, "%s %s", ds, p) >= (int) sizeof stamp)
            return a;
        return parsedate_iso(stamp, base);
    }
    return parsedate_iso(ds, base);
}

/* iCalendar durations and VALARM parsing. */
static long dur(const char *s)
{
    long sum = 0, n = 0;
    if (*s++ != 'P')
        return 0;
    while (*s) {
        if (isdigit((unsigned char) *s))
            n = n * 10 + *s - '0';
        else {
            switch (*s) {
            case 'W':
                sum += n * 604800L;
                break;
            case 'D':
                sum += n * 86400L;
                break;
            case 'H':
                sum += n * 3600L;
                break;
            case 'M':
                sum += n * 60;
                break;
            case 'S':
                sum += n;
                break;
            }
            n = 0;
        }
        s++;
    }
    return sum;
}

/* Only simple, start-relative DISPLAY alarms are editable/fired.
 * Unsupported alarms are counted and preserved verbatim. */
static int reminder_offset(const char *s, int *minutes)
{
    long n = 0, sum = 0;
    int intime = 0, saw = 0, have = 0;
    char ch;
    if (*s == '-')
        s++;
    else if (strcmp(s, "PT0S") && strcmp(s, "PT0M"))
        return 0;
    if (*s++ != 'P')
        return 0;
    while (*s) {
        ch = *s++;
        if (ch == 'T' && !intime && !have) {
            intime = 1;
            continue;
        }
        if (isdigit((unsigned char) ch)) {
            if (n > 40320)
                return 0;
            n = n * 10 + ch - '0';
            have = 1;
            continue;
        }
        if (!have || n > 40320)
            return 0;
        if (ch == 'W' && !intime)
            sum += n * 10080L;
        else if (ch == 'D' && !intime)
            sum += n * 1440L;
        else if (ch == 'H' && intime)
            sum += n * 60L;
        else if (ch == 'M' && intime)
            sum += n;
        else if (ch == 'S' && intime && n % 60 == 0)
            sum += n / 60;
        else
            return 0;
        if (sum > 40320)
            return 0;
        n = 0;
        have = 0;
        saw = 1;
    }
    if (!saw || have)
        return 0;
    *minutes = (int) sum;
    return 1;
}

static int alarm_info(const char *raw, int begin, int end, int *minutes)
{
    int p = begin, off, ok = 0, action = 0, trigger = 0, invalid = 0;
    char *l, *v;
    while (p < end && (l = line(raw, &p, &off)) != NULL) {
        v = colon(l);
        if (v) {
            *v++ = 0;
            if (!strcasecmp(l, "ACTION")) {
                action++;
                ok = !strcasecmp(v, "DISPLAY");
            } else if (!strcasecmp(l, "TRIGGER") || !strcasecmp(l, "TRIGGER;RELATED=START") || !strcasecmp(l,
                "TRIGGER;VALUE=DURATION")) {
                trigger++;
                if (!reminder_offset(v, minutes))
                    invalid = 1;
            } else if ((!strncasecmp(l, "TRIGGER;", 8)) || !strcasecmp(l, "REPEAT") || !strcasecmp(l, "DURATION") || !strcasecmp(l,
                "ATTACH") || !strcasecmp(l, "ATTENDEE"))
                invalid = 1;
        }
        free(l);
    }
    return ok && action == 1 && trigger == 1 && !invalid;
}

static void read_extras(Event *e, const char *raw)
{
    int p = e->begin, off, dep = 0, alarm = -1, m;
    char *l, b[32];
    Buf attendees = { 0, 0, 0 };
    e->reminders = dupstr("");
    e->other_alarms = 0;
    while (p < e->end && (l = line(raw, &p, &off)) != NULL) {
        if (!strncasecmp(l, "BEGIN:", 6)) {
            if (dep == 1 && !strcasecmp(l + 6, "VALARM"))
                alarm = off;
            dep++;
        } else if (!strncasecmp(l, "END:", 4)) {
            dep--;
            if (dep == 1 && alarm >= 0) {
                if (alarm_info(raw, alarm, p, &m)) {
                    sprintf(b, "%d", m);
                    append(&e->reminders, b);
                } else
                    e->other_alarms++;
                alarm = -1;
            }
        } else if (dep == 1 && (!strncasecmp(l, "ATTENDEE:", 9) || !strncasecmp(l, "ATTENDEE;", 9))) {
            if (attendees.n)
                str(&attendees, "\n");
            str(&attendees, l);
        }
        free(l);
    }
    e->attendees = attendees.s ? attendees.s : dupstr("");
}

/* Extract VEVENT data while retaining the original file for lossless edits. */
static void parsefile_mode(int f, int scan_zones)
{
    const char *s = files[f].raw;
    char *l, *v, *semi;
    int p = 0, start, depth = 0;
    Event e;
    memset(&e, 0, sizeof e);
    parsing_file = f;
    if (scan_zones)
        tzscan(f);
    while ((l = line(s, &p, &start)) != NULL) {
        v = colon(l);
        if (!v) {
            free(l);
            continue;
        }
        *v++ = 0;
        if (!strcasecmp(l, "BEGIN") && !strcasecmp(v, "VEVENT") && !depth) {
            memset(&e, 0, sizeof e);
            e.file = f;
            e.begin = start;
            e.start.kind = e.finish.kind = e.rid.kind = -1;
            e.uid = dupstr("");
            e.title = dupstr("(untitled)");
            e.location = dupstr("");
            e.notes = dupstr("");
            e.rule = dupstr("");
            e.transp = dupstr("");
            e.visibility = dupstr("");
            depth = 1;
        } else if (depth && !strcasecmp(l, "BEGIN"))
            depth++;
        else if (depth && !strcasecmp(l, "END")) {
            depth--;
            if (!depth) {
                e.end = p;
                if (e.start.kind < 0) {
                    e.unsafe = 1;
                    warnings++;
                }
                if (!knownzone(e.start) || !knownzone(e.finish) || !knownzone(e.rid)) {
                    e.unsafe = 1;
                    warnings++;
                }
                if (e.finish.kind < 0 && e.start.kind >= 0) {
                    e.finish = e.start;
                    if (!e.hasduration)
                        e.duration = e.start.kind == 3 ? 86400 : (long) default_minutes * 60;
                    if (e.start.kind == 3)
                        e.finish.day += e.duration / 86400;
                    else if (knownzone(e.start))
                        e.finish = date_in_zone(epoch(e.start) + e.duration, e.start);
                }
                if (e.start.kind == 3)
                    e.duration = (e.finish.day - e.start.day) * 86400L;
                else if (e.start.kind >= 0)
                    e.duration = epoch(e.finish) - epoch(e.start);
                if (e.duration < 0)
                    e.duration = 0;
                if (!*e.uid)
                    e.unsafe = 1;
                if (!validrule(e.rule)) {
                    e.unsafe = 1;
                    warnings++;
                }
                read_extras(&e, s);
                events = reserve(events, &event_cap, (size_t)ne + 1, sizeof *events);
                events[ne++] = e;
            }
        } else if (depth == 1) {
            Date a;
            char name[80];
            size_t len;
            semi = strchr(l, ';');
            len = semi ? (size_t)(semi - l) : strlen(l);
            if (len >= sizeof name)
                len = sizeof name - 1;
            memcpy(name, l, len);
            name[len] = 0;
            if (!strcasecmp(name, "UID"))
                set(&e.uid, v);
            else if (!strcasecmp(name, "SUMMARY")) {
                free(e.title);
                e.title = unescape(v);
            } else if (!strcasecmp(name, "LOCATION")) {
                free(e.location);
                e.location = unescape(v);
            } else if (!strcasecmp(name, "DESCRIPTION")) {
                free(e.notes);
                e.notes = unescape(v);
            } else if (!strcasecmp(name, "DTSTART"))
                e.start = propdate(l, v);
            else if (!strcasecmp(name, "DTEND")) {
                e.finish = propdate(l, v);
                e.hasend = 1;
            } else if (!strcasecmp(name, "RECURRENCE-ID")) {
                e.rid = propdate(l, v);
                if (strstr(l, "RANGE="))
                    e.unsafe = 1;
            } else if (!strcasecmp(name, "RRULE")) {
                if (*e.rule)
                    e.unsafe = 1;
                set(&e.rule, v);
            } else if (!strcasecmp(name, "EXRULE"))
                e.unsafe = 1;
            else if (!strcasecmp(name, "EXDATE") || !strcasecmp(name, "RDATE")) {
                char *t = v, *end;
                char ds[64];
                do {
                    end = strchr(t, ',');
                    if (end)
                        *end = 0;
                    a = propdate(l, t);
                    if (a.kind >= 0 && knownzone(a)) {
                        if (a.kind == 2 || a.kind == 1) {
                            long x = epoch(a);
                            a.day = x / 86400L;
                            a.sec = (int)(x % 86400);
                            if (a.sec < 0) {
                                a.day--;
                                a.sec += 86400;
                            }
                            a.kind = 1;
                        }
                        datestr(a, ds);
                        append(!strcasecmp(name, "EXDATE") ? &e.ex : &e.rd, ds);
                    } else {
                        e.unsafe = 1;
                        warnings++;
                    }
                    if (end)
                        t = end + 1;
                }
                while (end);
            } else if (!strcasecmp(name, "DURATION")) {
                e.duration = dur(v);
                e.hasduration = 1;
            } else if (!strcasecmp(name, "TRANSP"))
                set(&e.transp, v);
            else if (!strcasecmp(name, "CLASS"))
                set(&e.visibility, v);
            else if (!strcasecmp(name, "STATUS"))
                e.cancelled = !strcasecmp(v, "CANCELLED");
            else if (!strcasecmp(name, "SEQUENCE"))
                e.sequence = atoi(v);
        }
        free(l);
    }
    if (depth) {
        free(e.uid);
        free(e.title);
        free(e.location);
        free(e.notes);
        free(e.rule);
        free(e.transp);
        free(e.visibility);
        free(e.ex);
        free(e.rd);
        warnings++;
    }
}

static char **protected_calendars;
static int nprotected;

void calendar_readonly_add(const char *name)
{
    protected_calendars = grow(protected_calendars, (size_t)(nprotected + 1) * sizeof *protected_calendars);
    protected_calendars[nprotected++] = dupstr(name);
}

static int calendar_writable(const char *path, const char *name)
{
    int i;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    for (i = 0; i < nprotected; i++)
        if (!strcmp(name, protected_calendars[i]) || !strcmp(path, protected_calendars[i]) || !strcmp(base,
            protected_calendars[i]))
            return 0;
    return access(path, W_OK) == 0;
}

/* Calendar discovery and in-memory store lifecycle. */
static int addcal(const char *path)
{
    char p[4096], *s;
    int i;
    for (i = 0; i < nc; i++)
        if (!strcmp(cals[i].path, path))
            return i;
    cals = grow(cals, (nc + 1) * sizeof *cals);
    cals[nc].path = dupstr(path);
    snprintf(p, sizeof p, "%s/displayname", path);
    s = readfile(p);
    if (s) {
        s[strcspn(s, "\r\n")] = 0;
        if (!*s) {
            free(s);
            s = NULL;
        }
    }
    if (!s) {
        const char *b = strrchr(path, '/');
        s = dupstr(b && b[1] ? b + 1 : path);
    }
    cals[nc].name = s;
    cals[nc].writable = calendar_writable(path, s);
    cals[nc].colour = nc % 6 + 1;
    return nc++;
}

static void scan(const char *path, int depth)
{
    DIR *d;
    struct dirent *de;
    struct stat st;
    char p[4096];
    int c = -1, dirs = 0;
    size_t n;
    if (depth > 12)
        return;
    if (!(d = opendir(path))) {
        warnings++;
        return;
    }
    while ((de = readdir(d)) != NULL) {
        if (calendar_progress)
            calendar_progress();
        if (de->d_name[0] == '.')
            continue;
        if (snprintf(p, sizeof p, "%s/%s", path, de->d_name) >= (int) sizeof p)
            continue;
        if (lstat(p, &st) < 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            dirs++;
            scan(p, depth + 1);
            continue;
        }
        n = strlen(p);
        if (!S_ISREG(st.st_mode) || n < 4 || strcasecmp(p + n - 4, ".ics"))
            continue;
        if (c < 0)
            c = addcal(path);
        files = reserve(files, &file_cap, (size_t)nf + 1, sizeof *files);
        files[nf].raw = readfile(p);
        if (!files[nf].raw) {
            warnings++;
            continue;
        }
        files[nf].path = dupstr(p);
        files[nf].name = NULL;
        files[nf].calendar = c;
        parsefile_mode(nf++, 1);
    }
    closedir(d);
    if (c < 0 && !dirs)
        addcal(path);
}

void unload(void)
{
    int i;
    tzfree();
    for (i = 0; i < ne; i++) {
        free(events[i].uid);
        free(events[i].title);
        free(events[i].location);
        free(events[i].notes);
        free(events[i].rule);
        free(events[i].transp);
        free(events[i].visibility);
        free(events[i].ex);
        free(events[i].rd);
        free(events[i].attendees);
        free(events[i].reminders);
    }
    for (i = 0; i < nf; i++) {
        free(files[i].path);
        free(files[i].raw);
    }
    for (i = 0; i < nc; i++) {
        free(cals[i].name);
        free(cals[i].path);
    }
    free(events);
    free(files);
    free(cals);
    free(occ);
    free(overrides);
    overrides = NULL;
    override_cap = 0;
    nov = 0;
    events = NULL;
    files = NULL;
    event_cap = file_cap = 0;
    cals = NULL;
    occ = NULL;
    ne = nf = nc = no = 0;
    warnings = 0;
}

int load(const char *p)
{
    struct stat st;
    if (stat(p, &st) || !S_ISDIR(st.st_mode) || access(p, R_OK | X_OK)) {
        snprintf(error, sizeof error, "Cannot open calendar directory: %.180s", p);
        return 0;
    }
    unload();
    scan(p, 0);
    return 1;
}

typedef struct {
    int freq, interval, count, wkst, md[64], nmd, mo[12], nmo, wd[64], ord[64], nwd, pos[64], npos, bad;
    Date until;
} Rule;

/* RRULE parsing and matching in the event's own civil time. */
static int wdval(const char *s)
{
    static const char *a[] = { "MO", "TU", "WE", "TH", "FR", "SA", "SU" };
    int i;
    for (i = 0; i < 7; i++)
        if (!strcmp(s, a[i]))
            return i;
    return -1;
}

static int listint(char *s, int *a, int max, int lo, int hi)
{
    int n = 0;
    char *end, *p = s;
    long x;
    while (*p) {
        x = strtol(p, &end, 10);
        if (end == p || x < lo || x > hi || !x || n >= max)
            return -1;
        a[n++] = (int) x;
        if (!*end)
            break;
        if (*end != ',')
            return -1;
        p = end + 1;
    }
    return n;
}

static Rule ruleparse(const char *s)
{
    Rule r;
    char *buf = dupstr(s), *p = buf, *next, *v, *q, *x;
    int n;
    memset(&r, 0, sizeof r);
    r.interval = 1;
    r.until.kind = -1;
    while (*p) {
        next = strchr(p, ';');
        if (next)
            *next = 0;
        v = strchr(p, '=');
        if (!v) {
            r.bad = 1;
            break;
        }
        *v++ = 0;
        if (!strcmp(p, "FREQ")) {
            if (!strcmp(v, "DAILY"))
                r.freq = 1;
            else if (!strcmp(v, "WEEKLY"))
                r.freq = 2;
            else if (!strcmp(v, "MONTHLY"))
                r.freq = 3;
            else if (!strcmp(v, "YEARLY"))
                r.freq = 4;
            else
                r.bad = 1;
        } else if (!strcmp(p, "INTERVAL")) {
            r.interval = atoi(v);
            if (r.interval < 1 || strspn(v, "0123456789") != strlen(v))
                r.bad = 1;
        } else if (!strcmp(p, "COUNT")) {
            r.count = atoi(v);
            if (r.count < 1 || strspn(v, "0123456789") != strlen(v))
                r.bad = 1;
        } else if (!strcmp(p, "UNTIL")) {
            r.until = dateparse(v, 0, "");
            if (r.until.kind < 0)
                r.bad = 1;
        } else if (!strcmp(p, "WKST")) {
            r.wkst = wdval(v);
            if (r.wkst < 0)
                r.bad = 1;
        } else if (!strcmp(p, "BYMONTHDAY")) {
            r.nmd = listint(v, r.md, 64, -31, 31);
            if (r.nmd <= 0)
                r.bad = 1;
        } else if (!strcmp(p, "BYMONTH")) {
            r.nmo = listint(v, r.mo, 12, 1, 12);
            if (r.nmo <= 0)
                r.bad = 1;
        } else if (!strcmp(p, "BYSETPOS")) {
            r.npos = listint(v, r.pos, 64, -366, 366);
            if (r.npos <= 0)
                r.bad = 1;
        } else if (!strcmp(p, "BYDAY")) {
            q = v;
            while (*q) {
                x = strchr(q, ',');
                if (x)
                    *x = 0;
                n = (int) strlen(q);
                if (n < 2 || r.nwd >= 64) {
                    r.bad = 1;
                    break;
                }
                r.wd[r.nwd] = wdval(q + n - 2);
                q[n - 2] = 0;
                r.ord[r.nwd] = atoi(q);
                if (r.wd[r.nwd] < 0 || r.ord[r.nwd] > 53 || r.ord[r.nwd] < -53)
                    r.bad = 1;
                r.nwd++;
                if (!x)
                    break;
                q = x + 1;
            }
        } else
            r.bad = 1;
        if (!next)
            break;
        p = next + 1;
    }
    if (*s && !r.freq)
        r.bad = 1;
    if (r.count && r.until.kind >= 0)
        r.bad = 1;
    free(buf);
    return r;
}

int validrule(const char *s)
{
    return !ruleparse(s).bad;
}

static int inlist(int *a, int n, int x)
{
    int i;
    for (i = 0; i < n; i++)
        if (a[i] == x)
            return 1;
    return 0;
}

static long weekstart(long d, int wk)
{
    return d - (weekday(d) - wk + 7) % 7;
}

static int candidate(Rule *r, Date a, long d)
{
    int y, m, dd, sy, sm, sd, i, ok, k, w, ordinal, negative;
    long delta = d - a.day;
    ymd(d, &y, &m, &dd);
    ymd(a.day, &sy, &sm, &sd);
    switch (r->freq) {
    case 1:
        if (delta % r->interval)
            return 0;
        break;
    case 2:
        if (((weekstart(d, r->wkst) - weekstart(a.day, r->wkst)) / 7) % r->interval)
            return 0;
        break;
    case 3:
        if (((y - sy) * 12 + m - sm) % r->interval)
            return 0;
        break;
    case 4:
        if ((y - sy) % r->interval)
            return 0;
        break;
    default:
        return 0;
    }
    if (r->nmo && !inlist(r->mo, r->nmo, m))
        return 0;
    if (r->freq == 4 && !r->nmo && !r->nmd && !r->nwd && m != sm)
        return 0;
    if (r->nmd && !inlist(r->md, r->nmd, dd) && !inlist(r->md, r->nmd, dd - monthdays(y, m) - 1))
        return 0;
    if (r->nwd) {
        ok = 0;
        w = weekday(d);
        for (i = 0; i < r->nwd; i++) {
            if (r->wd[i] != w)
                continue;
            k = r->ord[i];
            if (!k || r->freq < 3) {
                ok = 1;
                break;
            }
            if (r->freq == 4 && !r->nmo) {
                ordinal = (int)((d - civil(y, 1, 1)) / 7) + 1;
                negative = -(int)((civil(y + 1, 1, 1) - 1 - d) / 7) - 1;
            } else {
                ordinal = (dd - 1) / 7 + 1;
                negative = -(monthdays(y, m) - dd) / 7 - 1;
            }
            if (k == ordinal || k == negative) {
                ok = 1;
                break;
            }
        }
        if (!ok)
            return 0;
    } else if (r->freq == 2 && weekday(a.day) != weekday(d))
        return 0;
    else if (r->freq >= 3 && !r->nmd && dd != sd)
        return 0;
    return 1;
}

static int match(Rule *r, Date a, long d)
{
    long lo, hi, j;
    int y, m, dd, n = 0, at = 0;
    if (!candidate(r, a, d))
        return 0;
    if (!r->npos)
        return 1;
    ymd(d, &y, &m, &dd);
    if (r->freq == 1) {
        lo = d;
        hi = d + 1;
    } else if (r->freq == 2) {
        lo = weekstart(d, r->wkst);
        hi = lo + 7;
    } else if (r->freq == 3) {
        lo = civil(y, m, 1);
        hi = lo + monthdays(y, m);
    } else {
        lo = civil(y, 1, 1);
        hi = civil(y + 1, 1, 1);
    }
    /* Evaluate entire first period, including candidates preceding DTSTART. */
    for (j = lo; j < hi; j++) {
        if (candidate(r, a, j)) {
            n++;
            if (j == d)
                at = n;
        }
    }
    return at && (inlist(r->pos, r->npos, at) || inlist(r->pos, r->npos, at - n - 1));
}

/* Count scheduled RRULE slots (including DTSTART), not exceptions.
 * Keep a bounded scan for sparse rules and never touch the active view. */
int recurrence_preview(Date start, const char *rule, int *count, Date *last)
{
    Rule r = ruleparse(rule);
    Date a = start;
    long d, limit, maxday;
    int n = 1;
    *count = 0;
    *last = start;
    if (start.kind < 0 || r.bad || !r.freq || (!r.count && r.until.kind < 0))
        return 0;
    maxday = civil(sizeof(long) == 4 ? 2037 : 9999, 12, 31);
    if (r.count && r.freq == 1 && !r.nwd && !r.nmd && !r.nmo && !r.npos) {
        /* Arithmetic shortcut for simple daily rules, with overflow guard. */
        if ((long)(r.count-1) > (maxday-start.day)/r.interval) return -1;
        last->day += (long)(r.count-1)*r.interval;
        *count = r.count;
        return 1;
    }
    limit = start.day + 36600L;
    if (limit > maxday) limit = maxday;
    if (r.until.kind >= 0 && limit > r.until.day + 2) limit = r.until.day + 2;
    if (r.count == 1) { *count = 1; return 1; }
    for (d = start.day+1; d <= limit; d++) {
        a.day = d;
        if (r.until.kind >= 0 && (r.until.kind == 3 ? d > r.until.day :
            (d >= r.until.day-2 && epoch(a) > epoch(r.until)))) {
            *count = n;
            return 1;
        }
        if (!match(&r, start, d)) continue;
        n++;
        *last = a;
        if (r.count && n >= r.count) { *count = n; return 1; }
    }
    if (r.until.kind >= 0 && limit >= r.until.day+(r.until.kind == 3 ? 0 : 2)) { *count = n; return 1; }
    return -1;
}

#include "vtimezone.inc"

static int equaldate(Date a, Date b)
{
    if (a.kind < 0 || b.kind < 0)
        return 0;
    if (a.kind == 3 || b.kind == 3)
        return a.kind == b.kind && a.day == b.day;
    return epoch(a) == epoch(b);
}

/* Recurrence exceptions and expansion into display occurrences. */
static int excluded(const char *s, Date d)
{
    char tmp[64];
    size_t n;
    Date a;
    if (!s)
        return 0;
    while (*s) {
        n = strcspn(s, ",");
        if (n < sizeof tmp) {
            memcpy(tmp, s, n);
            tmp[n] = 0;
            a = dateparse(tmp, 0, "");
            if (equaldate(a, d))
                return 1;
        }
        s += n;
        if (*s)
            s++;
    }
    return 0;
}

static int replacement(Event *e, Date d)
{
    int j, i;
    for (j = 0; j < nov; j++) {
        i = overrides[j];
        if (events[i].rid.kind >= 0 && files[events[i].file].calendar == files[e->file].calendar && !strcmp(events[i].uid,
            e->uid) && equaldate(events[i].rid, d))
            return 1;
    }
    return 0;
}

static void emit(int i, Date a, long lo, long hi)
{
    Event *e = &events[i];
    Date start, end;
    Occ o;
    int j;
    if (a.kind < 0)
        return;
    if (a.kind == 3) {
        o.day = a.day;
        o.last = a.day + e->duration / 86400 - 1;
        if (o.last < o.day)
            o.last = o.day;
        o.sec = -1;
        o.endsec = -1;
        o.when = a.day * 86400L;
    } else {
        o.when = epoch(a);
        start = localdate(o.when);
        end = localdate(o.when + e->duration);
        if (start.kind < 0 || end.kind < 0)
            return;
        o.day = start.day;
        o.sec = start.sec;
        o.last = end.day;
        o.endsec = end.sec;
        if (end.sec == 0 && e->duration > 0) {
            o.last--;
            o.endsec = 86400;
        }
        if (o.last < o.day)
            o.last = o.day;
    }
    if (o.last < lo || o.day >= hi)
        return;
    for (j = no - 1; j >= 0 && occ[j].event == i; j--)
        if (equaldate(occ[j].original, a))
            return;
    o.event = i;
    o.original = a;
    occ = grow(occ, (no + 1) * sizeof *occ);
    occ[no++] = o;
}

static int cmp(const void *p, const void *q)
{
    const Occ *a = p, *b = q;
    if (a->day != b->day)
        return a->day < b->day ? -1 : 1;
    if (a->sec != b->sec)
        return a->sec < b->sec ? -1 : 1;
    return strcmp(events[a->event].title, events[b->event].title);
}

int hit(const Occ *o, long day)
{
    return o->day <= day && o->last >= day;
}

void expand(long lo, long hi)
{
    int i, count;
    long d, first;
    Date a, u;
    Rule r;
    Event *e;
    const char *p;
    char s[64];
    size_t n;
    free(occ);
    occ = NULL;
    no = 0;
    free(overrides);
    overrides = NULL;
    override_cap = 0;
    nov = 0;
    for (i = 0; i < ne; i++)
        if (events[i].rid.kind >= 0) {
            overrides = reserve(overrides, &override_cap, (size_t)nov + 1, sizeof *overrides);
            overrides[nov++] = i;
        }
    for (i = 0; i < ne; i++) {
        if (calendar_progress && !(i % 32))
            calendar_progress();
        e = &events[i];
        if (e->cancelled || e->start.kind < 0 || !knownzone(e->start) || !knownzone(e->finish))
            continue;
        a = e->start;
        if (e->rid.kind >= 0) {
            emit(i, a, lo, hi);
            continue;
        }
        r = ruleparse(e->rule);
        if (!excluded(e->ex, a) && !replacement(e, a))
            emit(i, a, lo, hi);
        if (r.freq && !r.bad) {
            first = lo - e->duration / 86400 - 2;
            if (first < a.day + 1 || r.count)
                first = a.day + 1;
            count = 1;
            for (d = first; d < hi + 2; d++) {
                a = e->start;
                a.day = d;
                if (r.until.kind >= 0) {
                    u = r.until;
                    if (u.kind == 3 ? d > u.day : epoch(a) > epoch(u))
                        break;
                }
                if (!match(&r, e->start, d))
                    continue;
                if (r.count && ++count > r.count)
                    break;
                if (!excluded(e->ex, a) && !replacement(e, a))
                    emit(i, a, lo, hi);
            }
        }
        p = e->rd;
        if (p)
            while (*p) {
                n = strcspn(p, ",");
                if (n < sizeof s) {
                    memcpy(s, p, n);
                    s[n] = 0;
                    a = dateparse(s, 0, "");
                    if (a.kind == 1 && e->start.kind == 2) {
                        Date z = date_in_zone(epoch(a), e->start);
                        if (epoch(z) == epoch(a))
                            a = z;
                    }
                    if (!excluded(e->ex, a) && !replacement(e, a))
                        emit(i, a, lo, hi);
                }
                p += n;
                if (*p)
                    p++;
            }
    }
    if (no > 1)
        qsort(occ, no, sizeof *occ, cmp);
}

/* Find the latest actual occurrence of each resource on or before a local
 * date. Unlike expand(), keep just one day/time per event; do not disturb the
 * active view's occurrence array or materialise years of recurring events. */
/* Find historical and upcoming occurrences for field reuse. */
static int history_offer(Event *e, Date a, long cutoff, long *day, int *sec)
{
    Date local;
    if (a.kind < 0 || !knownzone(a))
        return 0;
    if (e->rid.kind < 0 && (excluded(e->ex, a) || replacement(e, a)))
        return 0;
    local = a.kind == 3 ? a : localdate(epoch(a));
    if (local.kind < 0 || local.day > cutoff)
        return 0;
    if (local.kind == 3)
        local.sec = -1;
    if (local.day > *day || (local.day == *day && local.sec > *sec)) {
        *day = local.day;
        *sec = local.sec;
    }
    return 1;
}

void history_latest(long cutoff, int omit, long *days, int *secs)
{
    int i, count;
    long d, last;
    Event *e;
    Date a, u;
    Rule r;
    const char *p;
    char s[64];
    size_t n;
    /* overrides are also populated by expand; refresh for standalone use. */
    free(overrides);
    overrides = NULL;
    override_cap = 0;
    nov = 0;
    for (i = 0; i < ne; i++)
        if (events[i].rid.kind >= 0) {
            overrides = reserve(overrides, &override_cap, (size_t)nov + 1, sizeof *overrides);
            overrides[nov++] = i;
        }
    for (i = 0; i < ne; i++) {
        days[i] = -2147483647L;
        secs[i] = -1;
        e = &events[i];
        if (i == omit || e->cancelled || e->start.kind < 0 || !knownzone(e->start))
            continue;
        a = e->start;
        history_offer(e, a, cutoff, &days[i], &secs[i]);
        if (e->rid.kind >= 0)
            continue;
        r = ruleparse(e->rule);
        last = cutoff + 2;
        if (r.until.kind >= 0 && last > r.until.day + 2)
            last = r.until.day + 2;
        if (r.freq && !r.bad) {
            if (r.count) {
                count = 1;
                for (d = e->start.day + 1; d <= last; d++) {
                    a = e->start;
                    a.day = d;
                    u = r.until;
                    if (u.kind >= 0 && (u.kind == 3 ? d > u.day : epoch(a) > epoch(u)))
                        break;
                    if (!match(&r, e->start, d))
                        continue;
                    if (++count > r.count)
                        break;
                    history_offer(e, a, cutoff, &days[i], &secs[i]);
                }
            } else
                for (d = last; d > e->start.day; d--) {
                    a = e->start;
                    a.day = d;
                    u = r.until;
                    if (u.kind >= 0 && (u.kind == 3 ? d > u.day : epoch(a) > epoch(u)))
                        continue;
                    if (match(&r, e->start, d) && history_offer(e, a, cutoff, &days[i], &secs[i]))
                        break;
                }
        }
        p = e->rd;
        if (p)
            while (*p) {
                n = strcspn(p, ",");
                if (n < sizeof s) {
                    memcpy(s, p, n);
                    s[n] = 0;
                    a = dateparse(s, 0, "");
                    history_offer(e, a, cutoff, &days[i], &secs[i]);
                }
                p += n;
                if (*p)
                    p++;
            }
    }
}

/* First actual occurrence on/after a local date, without building a
 * potentially unbounded list of repeating appointments. */
static int next_offer(Event *e, Date a, long cutoff, long *day, int *sec)
{
    Date local;
    if (a.kind < 0 || !knownzone(a))
        return 0;
    if (e->rid.kind < 0 && (excluded(e->ex, a) || replacement(e, a)))
        return 0;
    local = a.kind == 3 ? a : localdate(epoch(a));
    if (local.kind < 0 || local.day < cutoff)
        return 0;
    if (local.kind == 3)
        local.sec = -1;
    if (local.day < *day || (local.day == *day && local.sec < *sec)) {
        *day = local.day;
        *sec = local.sec;
    }
    return 1;
}

static long alignperiod(Rule *r, Date start, long d)
{
    long n, rem;
    int y, m, dd, sy, sm, sd;
    if (r->interval > 4000000)
        return 2147483647L;
    if (r->freq == 1) {
        rem = (d - start.day) % r->interval;
        return rem ? d + r->interval - rem : d;
    }
    if (r->freq == 2) {
        n = (weekstart(d, r->wkst) - weekstart(start.day, r->wkst)) / 7;
        rem = n % r->interval;
        return rem ? weekstart(d, r->wkst) + (r->interval - rem) * 7L : d;
    }
    ymd(d, &y, &m, &dd);
    ymd(start.day, &sy, &sm, &sd);
    if (r->freq == 3) {
        n = (y - sy) * 12L + m - sm;
        rem = n % r->interval;
        if (!rem)
            return d;
        n = (long) y * 12 + m - 1 + r->interval - rem;
        if (n / 12 > 9999)
            return 2147483647L;
        return civil((int)(n / 12), (int)(n % 12) + 1, 1);
    }
    n = y - sy;
    rem = n % r->interval;
    if (!rem)
        return d;
    n = y + (long) r->interval - rem;
    if (n > 9999)
        return 2147483647L;
    return civil((int) n, 1, 1);
}

void history_next(long cutoff, long *days, int *secs)
{
    int i, count;
    long d, last, maxday = civil(sizeof(long) == 4 ? 2037 : 9999, 12, 31);
    Date a, u;
    Event *e;
    Rule r;
    const char *p;
    char s[64];
    size_t n;
    free(overrides);
    overrides = NULL;
    override_cap = 0;
    nov = 0;
    for (i = 0; i < ne; i++)
        if (events[i].rid.kind >= 0) {
            overrides = reserve(overrides, &override_cap, (size_t)nov + 1, sizeof *overrides);
            overrides[nov++] = i;
        }
    for (i = 0; i < ne; i++) {
        if (calendar_progress && !(i % 32))
            calendar_progress();
        days[i] = 2147483647L;
        secs[i] = 0;
        e = &events[i];
        if (e->cancelled || e->start.kind < 0 || !knownzone(e->start))
            continue;
        a = e->start;
        next_offer(e, a, cutoff, &days[i], &secs[i]);
        if (e->rid.kind >= 0)
            continue;
        r = ruleparse(e->rule);
        last = maxday;
        if (r.until.kind >= 0 && last > r.until.day + 2)
            last = r.until.day + 2;
        if (days[i] != 2147483647L && last > days[i] + 2)
            last = days[i] + 2;
        if (r.freq && !r.bad && !(days[i] == cutoff)) {
            d = e->start.day + 1;
            if (!r.count && d < cutoff - 2)
                d = cutoff - 2;
            count = 1;
            /* Valid calendar patterns repeat; skip ineligible recurrence periods. */
            while (d <= last) {
                d = alignperiod(&r, e->start, d);
                if (d > last)
                    break;
                a = e->start;
                a.day = d;
                u = r.until;
                if (u.kind >= 0 && (u.kind == 3 ? d > u.day : epoch(a) > epoch(u)))
                    break;
                if (match(&r, e->start, d)) {
                    if (r.count && ++count > r.count)
                        break;
                    if (next_offer(e, a, cutoff, &days[i], &secs[i]))
                        break;
                }
                d++;
            }
        }
        p = e->rd;
        if (p)
            while (*p) {
                n = strcspn(p, ",");
                if (n < sizeof s) {
                    memcpy(s, p, n);
                    s[n] = 0;
                    a = dateparse(s, 0, "");
                    next_offer(e, a, cutoff, &days[i], &secs[i]);
                }
                p += n;
                if (*p)
                    p++;
            }
    }
}

/* iCalendar serialization and atomic file replacement. */
static void folded(Buf *b, const char *s)
{
    size_t n = strlen(s), k;
    while (n > 75) {
        k = 75;
        while (k && ((unsigned char) s[k] & 192) == 128)
            k--;
        if (!k)
            k = 75;
        add(b, s, k);
        str(b, "\r\n ");
        s += k;
        n -= k;
        /* continuation has one leading byte */
        if (n > 74) {
            /* next chunk handled below */
            while (n > 74) {
                k = 74;
                while (k && ((unsigned char) s[k] & 192) == 128)
                    k--;
                add(b, s, k);
                str(b, "\r\n ");
                s += k;
                n -= k;
            }
        }
    }
    add(b, s, n);
    str(b, "\r\n");
}

static void textprop(Buf *b, const char *key, const char *val)
{
    Buf q = { 0, 0, 0 };
    str(&q, key);
    str(&q, ":");
    while (*val) {
        if (*val == '\n')
            str(&q, "\\n");
        else if (*val != '\r') {
            if (*val == '\\' || *val == ',' || *val == ';')
                str(&q, "\\");
            add(&q, val, 1);
        }
        val++;
    }
    folded(b, q.s);
    free(q.s);
}

static void dtprop(Buf *b, const char *key, Date a)
{
    char ds[64], s[256];
    datestr(a, ds);
    if (a.kind == 3)
        sprintf(s, "%s;VALUE=DATE:%s", key, ds);
    else if (a.kind == 2)
        sprintf(s, "%s;TZID=%s:%s", key, a.zone, ds);
    else
        sprintf(s, "%s:%s", key, ds);
    folded(b, s);
}

static int unchanged(File *f)
{
    char *s = readfile(f->path);
    int ok = s && !strcmp(s, f->raw);
    free(s);
    if (!ok)
        strcpy(error, "File changed on disk; reload before editing.");
    return ok;
}

static int atomicwrite_raw(const char *path, Buf *b, File *old)
{
    char tmp[4096];
    int fd, ok;
    FILE *f;
    struct stat st;
    if (snprintf(tmp, sizeof tmp, "%s.oddcal-XXXXXX", path) >= (int) sizeof tmp) {
        strcpy(error, "Path too long");
        return 0;
    }
    fd = mkstemp(tmp);
    if (fd < 0) {
        snprintf(error, sizeof error, "Cannot create temporary file: %s", strerror(errno));
        return 0;
    }
    if (old && stat(path, &st) == 0)
        fchmod(fd, st.st_mode & 0777);
    f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(tmp);
        return 0;
    }
    ok = fwrite(b->s, 1, b->n, f) == b->n && fflush(f) == 0 && fsync(fd) == 0;
    if (fclose(f))
        ok = 0;
    if (old && !unchanged(old))
        ok = 0;
    if (ok) {
        if (old)
            ok = rename(tmp, path) == 0;
        else {
            ok = link(tmp, path) == 0;
            unlink(tmp);
        }
    }
    if (!ok) {
        unlink(tmp);
        if (!*error)
            snprintf(error, sizeof error, "Save failed: %s", strerror(errno));
    }
    return ok;
}

static int keyis(const char *s, const char *key)
{
    size_t n = strlen(key);
    return !strncasecmp(s, key, n) && (s[n] == ':' || s[n] == ';');
}

#include "journal.inc"
#include "mutate.inc"

/* Refresh a single ordinary appointment without invalidating event indices.
 * Keep the old resource alive until a merge and journal commit succeed. */
typedef struct {
    Event event;
    char *raw;
    int warnings;
} AppointmentSnapshot;

static void free_event_fields(Event *e)
{
    free(e->uid); free(e->title); free(e->location); free(e->notes);
    free(e->rule); free(e->transp); free(e->visibility); free(e->ex);
    free(e->rd); free(e->attendees); free(e->reminders);
}

static int ordinary_appointment(const Event *e)
{
    return !e->unsafe && !e->cancelled && e->rid.kind < 0 &&
        !*e->rule && !e->ex && !e->rd;
}

/* Embedded timezone bindings can be reused only when their definitions
 * are unchanged. Compare complete unfolded VTIMEZONE components. */
static char *zone_components(const char *raw)
{
    Buf b = {0, 0, 0};
    int p = 0, off, inside = 0;
    char *l;
    while ((l = line(raw, &p, &off)) != NULL) {
        if (!strcasecmp(l, "BEGIN:VTIMEZONE")) inside = 1;
        if (inside) { str(&b, l); str(&b, "\n"); }
        if (!strcasecmp(l, "END:VTIMEZONE")) inside = 0;
        free(l);
    }
    if (!b.s) return dupstr("");
    return b.s;
}

/* Return 1 for a staged refresh, 0 for unchanged, -1 for unsafe change. */
static int stage_refresh(int ei, AppointmentSnapshot *old)
{
    int fi, i, n, nw, ok;
    char *raw, *za, *zb;
    File *f;
    if (ei < 0 || ei >= ne) return 0;
    fi = events[ei].file;
    f = &files[fi];
    raw = readfile(f->path);
    if (!raw) { strcpy(error, "Appointment file missing or unreadable; reload calendars."); return -1; }
    if (!strcmp(raw, f->raw)) { free(raw); return 0; }
    if (!ordinary_appointment(&events[ei])) goto protected;
    for (i = 0; i < ne; i++) {
        if (i != ei && (events[i].file == fi ||
            (files[events[i].file].calendar == f->calendar &&
             !strcmp(events[i].uid, events[ei].uid)))) goto protected;
    }
    za = zone_components(f->raw);
    zb = zone_components(raw);
    ok = !strcmp(za, zb);
    free(za); free(zb);
    if (!ok) goto protected;
    old->event = events[ei];
    old->raw = f->raw;
    old->warnings = warnings;
    f->raw = raw;
    n = ne;
    parsefile_mode(fi, 0);
    nw = ne;
    ok = nw == n + 1 && warnings == old->warnings &&
        ordinary_appointment(&events[n]) && !strcmp(events[n].uid, old->event.uid);
    if (ok) events[ei] = events[n];
    else for (i = n; i < nw; i++) free_event_fields(&events[i]);
    ne = n;
    if (ok) return 1;
    f->raw = old->raw;
    warnings = old->warnings;
protected:
    free(raw);
    strcpy(error, "Appointment structure changed on disk; reload calendars safely.");
    return -1;
}

static void finish_refresh(int ei, AppointmentSnapshot *old, int commit)
{
    File *f = &files[old->event.file];
    if (commit) {
        free_event_fields(&old->event);
        free(old->raw);
    } else {
        free_event_fields(&events[ei]);
        free(f->raw);
        events[ei] = old->event;
        f->raw = old->raw;
        warnings = old->warnings;
    }
}

int refresh_appointment(int ei)
{
    AppointmentSnapshot old;
    int r = stage_refresh(ei, &old);
    if (r > 0) finish_refresh(ei, &old, 1);
    return r;
}

/* NULL means the editor did not request a change to an optional field. */
static int merge_text(const char **draft, const char *base, const char *disk,
    const char *field, int optional)
{
    if (!*draft || !strcmp(*draft, base)) {
        *draft = optional ? NULL : disk;
        return 1;
    }
    if (!strcmp(base, disk) || !strcmp(*draft, disk)) return 1;
    snprintf(conflict_local, sizeof conflict_local, "%.500s%s", *draft, strlen(*draft) > 500 ? "..." : "");
    snprintf(conflict_disk, sizeof conflict_disk, "%.500s%s", disk, strlen(disk) > 500 ? "..." : "");
    snprintf(error, sizeof error, "Both you and the calendar sync changed %s.", field);
    return 0;
}

int mutate_reconciled(int ei, int ci, int scope, Date rid, EventChange *draft)
{
    AppointmentSnapshot old;
    EventChange c = *draft;
    Event *disk;
    int r, ok, local_dates, disk_dates;
    conflict_local[0] = conflict_disk[0] = 0;
    if (ei < 0 || scope != SCOPE_ALL) return mutate_event(ei, ci, scope, rid, draft);
    r = stage_refresh(ei, &old);
    if (r < 0) return 0;
    if (!r) return mutate_event(ei, ci, scope, rid, draft);
    disk = &events[ei];
    local_dates = !samewall(c.start, old.event.start) || !samewall(c.end, old.event.finish);
    disk_dates = !samewall(disk->start, old.event.start) || !samewall(disk->finish, old.event.finish) ||
        disk->hasend != old.event.hasend || disk->hasduration != old.event.hasduration;
    ok = !local_dates || !disk_dates || (samewall(c.start, disk->start) && samewall(c.end, disk->finish));
    if (!ok) {
        char a[40], b[40];
        datestr(c.start, a); datestr(c.end, b);
        snprintf(conflict_local, sizeof conflict_local, "%s %.127s to %s %.127s", a, c.start.zone, b, c.end.zone);
        datestr(disk->start, a); datestr(disk->finish, b);
        snprintf(conflict_disk, sizeof conflict_disk, "%s %.127s to %s %.127s", a, disk->start.zone, b, disk->finish.zone);
        strcpy(error, "Both you and the calendar sync changed appointment timing.");
    }
    if (!local_dates) { c.start = disk->start; c.end = disk->finish; }
    if (ok) ok = merge_text(&c.title, old.event.title, disk->title, "title", 0) &&
        merge_text(&c.location, old.event.location, disk->location, "location", 0) &&
        merge_text(&c.notes, old.event.notes, disk->notes, "description", 0) &&
        merge_text(&c.rule, old.event.rule, disk->rule, "recurrence", 0) &&
        merge_text(&c.transp, old.event.transp, disk->transp, "availability", 1) &&
        merge_text(&c.visibility, old.event.visibility, disk->visibility, "visibility", 1) &&
        merge_text(&c.attendees, old.event.attendees, disk->attendees, "attendees", 1) &&
        merge_text(&c.reminders, old.event.reminders, disk->reminders, "reminders", 1);
    if (ok) ok = mutate_event(ei, ci, scope, rid, &c);
    if (ok) { draft->start = c.start; draft->end = c.end; }
    finish_refresh(ei, &old, ok);
    return ok;
}
