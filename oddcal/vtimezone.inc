/* Embedded observances, scoped to the original VCALENDAR. Identical
 * components share one transition cache. Unsupported ones stay protected. */
typedef struct {
    Date start;
    int from, to, havefrom, haveto;
    char *rule, *rdate;
} Observance;
typedef struct {
    long at;
    int from, to;
} Transition;
typedef struct {
    char *raw, *id;
    Observance *o;
    int n, bad, through;
    Transition *t;
    int nt, cap;
} Embedded;
typedef struct {
    int file, ref;
} TZBinding;
static Embedded *embedded;
static int nembedded;
static TZBinding *bindings;
static int nbindings;
static size_t binding_cap, embedded_cap;

static int parseoffset(const char *s, int *out)
{
    int sign, h, m, v = 0;
    size_t n = strlen(s);
    if ((n != 5 && n != 7) || (*s != '+' && *s != '-'))
        return 0;
    sign = *s == '-' ? -1 : 1;
    h = num(s + 1, 2);
    m = num(s + 3, 2);
    if (n == 7)
        v = num(s + 5, 2);
    if (h < 0 || h > 23 || m < 0 || m > 59 || v < 0 || v > 59)
        return 0;
    *out = sign * (h * 3600 + m * 60 + v);
    return 1;
}

static void tzfree(void)
{
    int i, j;
    for (i = 0; i < nembedded; i++) {
        for (j = 0; j < embedded[i].n; j++) {
            free(embedded[i].o[j].rule);
            free(embedded[i].o[j].rdate);
        }
        free(embedded[i].o);
        free(embedded[i].raw);
        free(embedded[i].id);
        free(embedded[i].t);
    }
    free(embedded);
    free(bindings);
    embedded = NULL;
    bindings = NULL;
    nembedded = nbindings = 0;
    binding_cap = embedded_cap = 0;
}

static int zlookup(int file, const char *id)
{
    int i, r = 0, lo = 0, hi = nbindings;
    while (lo < hi) {
        i = (lo + hi) / 2;
        if (bindings[i].file < file)
            lo = i + 1;
        else
            hi = i;
    }
    for (i = lo; i < nbindings && bindings[i].file == file; i++)
        if (!strcmp(embedded[bindings[i].ref - 1].id, id)) {
            if (r && r != bindings[i].ref)
                return -1;
            r = bindings[i].ref;
        }
    return r && embedded[r - 1].bad ? -1 : r;
}

static int zparse(const char *raw, int len)
{
    Embedded z;
    Observance *o = NULL;
    char *l, *v;
    int p = 0, off, dep = 0, i;
    Rule r;
    for (i = 0; i < nembedded; i++)
        if (strlen(embedded[i].raw) == (size_t) len && !memcmp(embedded[i].raw, raw, (size_t) len))
            return i + 1;
    memset(&z, 0, sizeof z);
    z.raw = grow(NULL, (size_t) len + 1);
    memcpy(z.raw, raw, (size_t) len);
    z.raw[len] = 0;
    z.id = dupstr("");
    while ((l = line(z.raw, &p, &off)) != NULL) {
        v = colon(l);
        if (!v) {
            free(l);
            continue;
        }
        *v++ = 0;
        if (!strcasecmp(l, "BEGIN")) {
            dep++;
            if (dep == 2) {
                if (strcasecmp(v, "STANDARD") && strcasecmp(v, "DAYLIGHT"))
                    z.bad = 1;
                z.o = grow(z.o, (size_t)(z.n + 1) * sizeof *z.o);
                o = &z.o[z.n++];
                memset(o, 0, sizeof *o);
                o->start.kind = -1;
            }
        } else if (!strcasecmp(l, "END")) {
            if (dep == 2)
                o = NULL;
            dep--;
        } else if (dep == 1 && !strcasecmp(l, "TZID"))
            set(&z.id, v);
        else if (dep == 2 && o) {
            if (!strcasecmp(l, "DTSTART") || !strcasecmp(l, "DTSTART;VALUE=DATE-TIME"))
                o->start = dateparse(v, 0, "");
            else if (!strcasecmp(l, "TZOFFSETFROM"))
                o->havefrom = parseoffset(v, &o->from);
            else if (!strcasecmp(l, "TZOFFSETTO"))
                o->haveto = parseoffset(v, &o->to);
            else if (!strcasecmp(l, "RRULE")) {
                if (o->rule)
                    z.bad = 1;
                set(&o->rule, v);
            } else if (!strcasecmp(l, "RDATE") || !strcasecmp(l, "RDATE;VALUE=DATE-TIME"))
                append(&o->rdate, v);
            else if (!strncasecmp(l, "RDATE;", 6) || !strcasecmp(l, "EXDATE") || !strcasecmp(l, "EXRULE"))
                z.bad = 1;
        }
        free(l);
    }
    if (!*z.id || strlen(z.id) > 127 || strpbrk(z.id, ";:\r\n\"") || !z.n || dep)
        z.bad = 1;
    for (i = 0; i < z.n; i++) {
        o = &z.o[i];
        if (o->start.kind != 0 || !o->havefrom || !o->haveto)
            z.bad = 1;
        if (o->rule) {
            r = ruleparse(o->rule);
            if (r.bad || r.freq != 4)
                z.bad = 1;
        }
        if (o->rdate) {
            const char *s = o->rdate;
            size_t n;
            char ds[64];
            Date a;
            while (*s) {
                n = strcspn(s, ",");
                if (n >= sizeof ds) {
                    z.bad = 1;
                    break;
                }
                memcpy(ds, s, n);
                ds[n] = 0;
                a = dateparse(ds, 0, "");
                if (a.kind != 0)
                    z.bad = 1;
                s += n;
                if (*s)
                    s++;
            }
        }
    }
    embedded = reserve(embedded, &embedded_cap, (size_t)nembedded + 1, sizeof *embedded);
    embedded[nembedded++] = z;
    return nembedded;
}

static void tzscan(int f)
{
    const char *raw = files[f].raw, *q;
    int p = 0, off, start = -1, ref;
    char *l;
    for (q = raw; *q; q++)
        if ((*q == 'B' || *q == 'b') && !strncasecmp(q, "BEGIN:VTIMEZONE", 15))
            break;
    if (!*q)
        return;
    while ((l = line(raw, &p, &off)) != NULL) {
        if (!strcasecmp(l, "BEGIN:VTIMEZONE"))
            start = off;
        else if (start >= 0 && !strcasecmp(l, "END:VTIMEZONE")) {
            ref = zparse(raw + start, p - start);
            bindings = reserve(bindings, &binding_cap, (size_t)nbindings + 1, sizeof *bindings);
            bindings[nbindings].file = f;
            bindings[nbindings++].ref = ref;
            start = -1;
        }
        free(l);
    }
}

static void transition(Embedded *z, Date a, Observance *o)
{
    Transition *t;
    if (z->nt == z->cap) {
        z->cap = z->cap ? z->cap * 2 : 32;
        z->t = grow(z->t, (size_t) z->cap * sizeof *z->t);
    }
    t = &z->t[z->nt++];
    t->at = a.day * 86400L + a.sec - o->from;
    t->from = o->from;
    t->to = o->to;
}

static int tcmp(const void *a, const void *b)
{
    long x = ((const Transition *) a)->at, y = ((const Transition *) b)->at;
    return x < y ? -1 : x > y ? 1 : 0;
}

static void zbuild(Embedded *z, int year)
{
    int i, count, y, m, d;
    long day, last;
    Observance *o;
    Rule r;
    Date a, u;
    const char *p;
    size_t n;
    char ds[64];
    if (z->through >= year)
        return;
    z->through = year + 3;
    if (z->through > 9999)
        z->through = 9999;
    if (sizeof(long) == 4 && z->through > 2037)
        z->through = 2037;
    last = civil(z->through + 1, 1, 1);
    z->nt = 0;
    for (i = 0; i < z->n; i++) {
        o = &z->o[i];
        transition(z, o->start, o);
        r = ruleparse(o->rule ? o->rule : "");
        count = 1;
        if (r.freq) {
            ymd(o->start.day, &y, &m, &d);
            for (; y <= z->through; y += r.interval) {
                if (calendar_progress)
                    calendar_progress();
                day = civil(y, 1, 1);
                if (day <= o->start.day)
                    day = o->start.day + 1;
                for (; day < civil(y + 1, 1, 1) && day < last; day++) {
                    if (r.count && count >= r.count)
                        break;
                    a = o->start;
                    a.day = day;
                    u = r.until;
                    if (u.kind >= 0 && (u.kind == 1 ? a.day * 86400L + a.sec - o->from > u.day * 86400L + u.sec
                        : a.day > u.day || (a.day == u.day && u.kind != 3 && a.sec > u.sec)))
                        break;
                    if (match(&r, o->start, day)) {
                        transition(z, a, o);
                        count++;
                    }
                }
                if (r.count && count >= r.count)
                    break;
                if (r.until.kind >= 0 && civil(y + 1, 1, 1) > r.until.day + 2)
                    break;
            }
        }
        p = o->rdate;
        while (p && *p) {
            n = strcspn(p, ",");
            if (n < sizeof ds) {
                memcpy(ds, p, n);
                ds[n] = 0;
                a = dateparse(ds, 0, "");
                if (a.kind == 0)
                    transition(z, a, o);
            }
            p += n;
            if (*p)
                p++;
        }
    }
    if (z->nt > 1)
        qsort(z->t, z->nt, sizeof *z->t, tcmp);
}

static int zoffset(int ref, long instant, int wall)
{
    Embedded *z = &embedded[ref - 1];
    int i, y, m, d, offset;
    long day, at, lim;
    day = instant / 86400L;
    if (instant < 0 && instant % 86400L)
        day--;
    ymd(day, &y, &m, &d);
    zbuild(z, y + 1);
    if (!z->nt)
        return 0;
    offset = z->t[0].from;
    for (i = 0; i < z->nt; i++) {
        at = z->t[i].at;
        if (wall) {
            /* first occurrence in fold; pre-gap offset for nonexistent wall time */
            lim = z->t[i].from > z->t[i].to ? z->t[i].from : z->t[i].to;
            at += lim;
        }
        if (instant < at)
            break;
        offset = z->t[i].to;
    }
    return offset;
}

static void zone_envelope(Buf *b, Date a, Date z)
{
    if (a.tzref > 0)
        str(b, embedded[a.tzref - 1].raw);
    if (z.tzref > 0 && z.tzref != a.tzref)
        str(b, embedded[z.tzref - 1].raw);
}
