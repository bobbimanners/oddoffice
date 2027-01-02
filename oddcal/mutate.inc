/* Local resource mutations. Same-UID exceptions remain in the same VCALENDAR.
 * Never replace an independently synced file without checking its snapshot. */
static int fail(const char *s)
{
    if (s != error)
        snprintf(error, sizeof error, "%s", s);
    return 0;
}

static int date_order(Date a, Date b)
{
    long x, y;
    if (a.kind == 3 && b.kind == 3) {
        x = a.day;
        y = b.day;
    } else {
        x = epoch(a);
        y = epoch(b);
    }
    return x < y ? -1 : x > y ? 1 : 0;
}

int event_master(int ei)
{
    int i;
    if (ei < 0 || ei >= ne)
        return -1;
    if (events[ei].rid.kind < 0)
        return ei;
    for (i = 0; i < ne; i++)
        if (events[i].rid.kind < 0 && !strcmp(events[i].uid, events[ei].uid) && files[events[i].file].calendar == files[events[ei].file].calendar)
            return i;
    return -1;
}

Date occurrence_end(const Event *e, Date d)
{
    Date z = e->finish;
    if (samewall(d, e->start))
        return z;
    if (d.kind == 3) {
        z = d;
        z.day += e->duration / 86400L;
    } else
        z = date_in_zone(epoch(d) + e->duration, z);
    return z;
}

static int resource_ok(int ei)
{
    int i;
    Event *e = &events[ei];
    File *f = &files[e->file];
    if (!cals[f->calendar].writable)
        return fail("Calendar is read-only.");
    for (i = 0; i < ne; i++)
        if (events[i].file == e->file) {
            if (strcmp(events[i].uid, e->uid))
                return fail("Resource contains unrelated UIDs; not modified.");
            if (i != ei && events[i].rid.kind < 0)
                return fail("Multiple series masters: resource protected.");
        }
    for (i = 0; i < ne; i++)
        if (events[i].file != e->file && files[events[i].file].calendar == f->calendar && !strcmp(events[i].uid,
            e->uid))
            return fail("Series spans multiple files; consolidate before editing.");
    return 1;
}

static int has_exceptions(int ei)
{
    int i;
    Event *e = &events[ei];
    if (e->ex || e->rd)
        return 1;
    for (i = 0; i < ne; i++)
        if (events[i].rid.kind >= 0 && events[i].file == e->file && !strcmp(events[i].uid, e->uid))
            return 1;
    return 0;
}

static int check_dest(int ci, int ei, const char *uid)
{
    int i;
    if (ci < 0 || ci >= nc || !cals[ci].writable)
        return fail("Select a writable calendar.");
    for (i = 0; i < ne; i++)
        if (files[events[i].file].calendar == ci && !strcmp(events[i].uid, uid) && (ei < 0 || events[i].file != events[ei].file))
            return fail("Destination already contains this UID.");
    return 1;
}

static void makeuid(char uid[128])
{
    static unsigned serial;
    snprintf(uid, 128, "oddcal-%ld-%ld-%u@localhost", (long) time(NULL), (long) getpid(), ++serial);
}

static int destpath(char *p, int ci, const char *base)
{
    if (snprintf(p, 4096, "%s/%s", cals[ci].path, base) >= 4096)
        return fail("Path too long");
    return 1;
}

static void envelope(Buf *b)
{
    str(b, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Oddoffice//Oddcal 0.9//EN\r\n");
}

static void stamp(Buf *b, int sequence)
{
    Date now;
    long t = (long) time(NULL);
    char s[64];
    memset(&now, 0, sizeof now);
    now.kind = 1;
    now.day = t / 86400L;
    now.sec = (int)(t % 86400L);
    dtprop(b, "DTSTAMP", now);
    dtprop(b, "LAST-MODIFIED", now);
    sprintf(s, "SEQUENCE:%d", sequence);
    folded(b, s);
}

int valid_reminders(const char *s)
{
    char *end;
    long n;
    int count = 0;
    if (!s)
        return 1;
    while (*s) {
        if (!isdigit((unsigned char) *s))
            return 0;
        n = strtol(s, &end, 10);
        if (n < 0 || n > 40320 || ++count > 32)
            return 0;
        if (!*end)
            return 1;
        if (*end != ',' || !end[1])
            return 0;
        s = end + 1;
    }
    return 1;
}

/* The friendly form deliberately accepts conventional mailbox addresses.
 * Unusual URIs or extra iCalendar parameters can still be entered verbatim. */
int attendee_email_valid(const char *email)
{
    const unsigned char *p;
    const char *at = strchr(email, '@');
    if (!at || at == email || !at[1] || strchr(at + 1, '@') ||
        strpbrk(email, "<>;:,?#%") || strchr(email, 34) || strchr(email, 92))
        return 0;
    for (p = (const unsigned char *)email; *p; p++)
        if (*p <= 32 || *p == 127) return 0;
    return 1;
}

/* Decode only simple CN-only attendee lines into Name <email>. Keep all
 * other properties verbatim, including participation and organizer data. */
int attendee_display(char *dest, size_t cap, const char *raw)
{
    Buf b = {0, 0, 0}, name;
    char *line, *p, *sep;
    const char *end;
    size_t n;
    int simple;
    while (*raw) {
        end = strchr(raw, '\n');
        n = end ? (size_t)(end - raw) : strlen(raw);
        line = grow(NULL, n + 1);
        memcpy(line, raw, n);
        line[n] = 0;
        sep = colon(line);
        simple = 0;
        memset(&name, 0, sizeof name);
        if (sep && !strncasecmp(sep + 1, "mailto:", 7) &&
            attendee_email_valid(sep + 8)) {
            if (sep == line + 8 && !strncasecmp(line, "ATTENDEE:", 9)) {
                str(&b, sep + 8);
                simple = 1;
            } else if (!strncasecmp(line, "ATTENDEE;CN=\"", 13) &&
                       sep > line + 14 && sep[-1] == '"') {
                simple = 1;
                for (p = line + 13; p < sep - 1; p++) {
                    char ch = *p;
                    if (ch == '^' && p + 1 < sep - 1) {
                        ch = *++p;
                        if (ch == 39) ch = '"';
                        else if (ch != '^') { simple = 0; break; }
                    } else if (ch == '"' || ch == '^') { simple = 0; break; }
                    if ((unsigned char)ch < 32 || ch == 127) { simple = 0; break; }
                    add(&name, &ch, 1);
                }
                if (simple && name.n) {
                    str(&b, name.s);
                    str(&b, " <");
                    str(&b, sep + 8);
                    str(&b, ">");
                } else simple = 0;
            }
        }
        if (!simple) str(&b, line);
        free(name.s);
        free(line);
        if (!end) break;
        str(&b, "\n");
        raw = end + 1;
    }
    if (b.n >= cap) { free(b.s); return 0; }
    if (b.s) memcpy(dest, b.s, b.n + 1);
    else dest[0] = 0;
    free(b.s);
    return 1;
}

/* Input accepts either complete ATTENDEE properties (parameters retained) or
 * a bare email address or Name <email> per line. Never accept another property or CR. */
static int attendee_lines(Buf *out, const char *s)
{
    const char *end;
    char *v, *p;
    size_t n;
    if (!s)
        return 1;
    while (*s) {
        end = strchr(s, '\n');
        n = end ? (size_t)(end - s) : strlen(s);
        if (n) {
            v = grow(NULL, n + 1);
            memcpy(v, s, n);
            v[n] = 0;
            if (strchr(v, '\r')) {
                free(v);
                return 0;
            }
            if ((p = strrchr(v, '<')) != NULL && p > v && p[-1] == ' ' && n > 2 && v[n - 1] == '>') {
                char *name_end = p, *email = p + 1, *q;
                Buf l = {0, 0, 0};
                v[n - 1] = 0;
                /* Remove only the separator; keep spaces in the name. */
                name_end--;
                if (name_end == v || !attendee_email_valid(email)) {
                    free(v);
                    return 0;
                }
                str(&l, "ATTENDEE;CN=\"");
                for (q = v; q < name_end; q++) {
                    if ((unsigned char)*q < 32 || *q == 127) {
                        free(l.s);
                        free(v);
                        return 0;
                    }
                    /* RFC 6868 parameter encoding: caret and double quote. */
                    if (*q == '^') str(&l, "^^");
                    else if (*q == '"') str(&l, "^'");
                    else add(&l, q, 1);
                }
                str(&l, "\":mailto:");
                str(&l, email);
                if (out) folded(out, l.s);
                free(l.s);
            } else if (!strncasecmp(v, "ATTENDEE:", 9) || !strncasecmp(v, "ATTENDEE;", 9)) {
                p = colon(v);
                if (!p || !p[1]) {
                    free(v);
                    return 0;
                }
                if (out)
                    folded(out, v);
            } else {
                if (strpbrk(v, " \t;:,") || !strchr(v, '@')) {
                    free(v);
                    return 0;
                }
                if (out) {
                    Buf l = { 0, 0, 0 };
                    str(&l, "ATTENDEE:mailto:");
                    str(&l, v);
                    folded(out, l.s);
                    free(l.s);
                }
            }
            free(v);
        }
        if (!end)
            break;
        s = end + 1;
    }
    return 1;
}

int valid_attendees(const char *s)
{
    return attendee_lines(NULL, s);
}

static void alarm_write(Buf *b, const char *s, const char *title)
{
    char *end, tmp[64];
    long n;
    while (s && *s) {
        n = strtol(s, &end, 10);
        str(b, "BEGIN:VALARM\r\nACTION:DISPLAY\r\n");
        sprintf(tmp, n ? "TRIGGER:-PT%ldM" : "TRIGGER:PT%ldM", n);
        folded(b, tmp);
        textprop(b, "DESCRIPTION", title);
        str(b, "END:VALARM\r\n");
        if (!*end)
            break;
        s = end + 1;
    }
}

static void ruleprop(Buf *b, const char *rule)
{
    if (rule && *rule) {
        Buf q = { 0, 0, 0 };
        str(&q, "RRULE:");
        str(&q, rule);
        folded(b, q.s);
        free(q.s);
    }
}

static void date_list(Buf *b, const char *name, const char *s, Date pivot, int part, Date master)
{
    char tmp[64];
    size_t n;
    Date d;
    while (s && *s) {
        n = strcspn(s, ",");
        if (n < sizeof tmp) {
            memcpy(tmp, s, n);
            tmp[n] = 0;
            d = dateparse(tmp, 0, "");
            if (d.kind >= 0 && (part == 0 || (part < 0 && date_order(d, pivot) < 0) || (part > 0 && date_order(d,
                pivot) >= 0))) {
                if (d.kind == 1 && master.kind == 2) {
                    Date z = date_in_zone(epoch(d), master);
                    if (epoch(z) == epoch(d))
                        d = z;
                }
                dtprop(b, name, d);
            }
        }
        s += n;
        if (*s)
            s++;
    }
}

static int has_future_date(const char *s, Date pivot)
{
    char tmp[64];
    size_t n;
    Date d;
    while (s && *s) {
        n = strcspn(s, ",");
        if (n < sizeof tmp) {
            memcpy(tmp, s, n);
            tmp[n] = 0;
            d = dateparse(tmp, 0, "");
            if (d.kind >= 0 && date_order(d, pivot) >= 0)
                return 1;
        }
        s += n;
        if (*s)
            s++;
    }
    return 0;
}

/* Render one component while retaining every unmodified line/nested
 * component. mode: 0 normal edit; 1 detached copy; 2 split master.
 * part: -1 dates before pivot, +1 dates from pivot, 0 no date rewrite. */
static void component(Buf *b, Event *e, const EventChange *c, const char *uid, Date rid, int mode, int part,
    Date pivot, int cancel)
{
    File *f = e ? &files[e->file] : NULL;
    char *l;
    int p = 0, off, dep = 0, keepdates = 0, explicit_end = 0, keeprule = 0, alarmstart = -1, aloff = 0, m;
    const char *tr = c->transp, *cl = c->visibility;
    if (e && mode == 0) {
        keepdates = samewall(c->start, e->start) && samewall(c->end, e->finish);
        keeprule = !strcmp(c->rule, e->rule);
    }
    /* Google Calendar assigns a one-hour duration when DTEND is omitted.
     * Emit an explicit end for timed events without one, including zero
     * duration. Preserve unchanged DTSTART parameters and real durations. */
    if (keepdates && e->start.kind != 3 && !e->hasend && (!e->hasduration || equaldate(c->start, c->end)))
        explicit_end = 1;
    str(b, "BEGIN:VEVENT\r\n");
    if (e) {
        p = e->begin;
        l = line(f->raw, &p, &off);
        free(l);
        while (p < e->end && (l = line(f->raw, &p, &off)) != NULL) {
            if (keyis(l, "END") && !dep) {
                free(l);
                break;
            }
            if (!dep && !strcasecmp(l, "BEGIN:VALARM") && c->reminders) {
                alarmstart = off;
                aloff = 1;
                free(l);
                while (p < e->end && (l = line(f->raw, &p, &off)) != NULL) {
                    if (keyis(l, "BEGIN"))
                        aloff++;
                    if (keyis(l, "END"))
                        aloff--;
                    free(l);
                    if (!aloff)
                        break;
                }
                if (!alarm_info(f->raw, alarmstart, p, &m))
                    add(b, f->raw + alarmstart, p - alarmstart);
                continue;
            }
            if (keyis(l, "BEGIN"))
                dep++;
            if (!dep && (keyis(l, "UID") || keyis(l, "RECURRENCE-ID") || keyis(l, "SUMMARY") || keyis(l,
                "LOCATION") || keyis(l, "DESCRIPTION") || (tr && keyis(l, "TRANSP")) || (cl && keyis(l, "CLASS")) ||
                (c->attendees && keyis(l, "ATTENDEE")) || (!keepdates && (keyis(l, "DTSTART") || keyis(l, "DTEND")
                || keyis(l, "DURATION"))) || (explicit_end && keyis(l, "DURATION")) || (!keeprule && keyis(l,
                "RRULE")) || ((mode || part) && (keyis(l, "RDATE") || keyis(l, "EXDATE"))) || keyis(l, "DTSTAMP") ||
                keyis(l, "LAST-MODIFIED") || keyis(l, "SEQUENCE") || (cancel && keyis(l, "STATUS")))) {
                free(l);
                continue;
            }
            add(b, f->raw + off, p - off);
            if (keyis(l, "END"))
                dep--;
            free(l);
        }
    }
    textprop(b, "UID", uid);
    if (rid.kind >= 0)
        dtprop(b, "RECURRENCE-ID", rid);
    stamp(b, e ? e->sequence + 1 : 0);
    if (!keepdates)
        dtprop(b, "DTSTART", c->start);
    if (!keepdates || explicit_end)
        dtprop(b, "DTEND", c->end);
    textprop(b, "SUMMARY", c->title);
    if (*c->location)
        textprop(b, "LOCATION", c->location);
    if (*c->notes)
        textprop(b, "DESCRIPTION", c->notes);
    if (tr && *tr)
        textprop(b, "TRANSP", tr);
    if (cl && *cl)
        textprop(b, "CLASS", cl);
    if (!keeprule && mode != 1)
        ruleprop(b, c->rule);
    if (e && part) {
        date_list(b, "EXDATE", e->ex, pivot, part, e->start);
        date_list(b, "RDATE", e->rd, pivot, part, e->start);
    }
    if (c->attendees)
        attendee_lines(b, c->attendees);
    if (c->reminders)
        alarm_write(b, c->reminders, c->title);
    if (cancel)
        folded(b, "STATUS:CANCELLED");
    str(b, "END:VEVENT\r\n");
}

static EventChange existing_change(Event *e)
{
    EventChange c;
    memset(&c, 0, sizeof c);
    c.start = e->start;
    c.end = e->finish;
    c.title = e->title;
    c.location = e->location;
    c.notes = e->notes;
    c.rule = e->rule;
    return c;
}

static int validate(const EventChange *c)
{
    Date a = c->start, z = c->end;
    if (!knownzone(a) || !knownzone(z) || a.kind < 0 || z.kind < 0 || ((a.kind == 3) != (z.kind == 3)) || (a.kind == 3
        ? z.day <= a.day : epoch(z) < epoch(a)) || !*c->title || !validrule(c->rule))
        return fail("Invalid title, date range or recurrence rule.");
    if (!valid_attendees(c->attendees))
        return fail("Attendees: use email, Name <email>, or ATTENDEE property per line.");
    if (!valid_reminders(c->reminders))
        return fail("Reminders: comma-separated minutes before start (0..40320, max 32).");
    return 1;
}

static int write_moved(File *f, Buf *b, int ci, int ei, const char *uid)
{
    char path[4096];
    const char *base;
    if (ci == f->calendar)
        return atomicwrite(f->path, b, f);
    if (!check_dest(ci, ei, uid) || !unchanged(f))
        return 0;
    base = strrchr(f->path, '/');
    base = base ? base + 1 : f->path;
    if (!destpath(path, ci, base) || !atomicwrite(path, b, NULL))
        return 0;
    if (!unchanged(f) || !stage_delete(f)) {
        return fail("Move failed; original kept (reload before retry).");
    }
    return 1;
}

/* Count recurrence slots BEFORE the selected slot (including excluded
 * slots), so COUNT remains correct after splitting. RDATE-only slots
 * cannot seed a new RRULE series. */
static int split_count(Event *e, Date pivot, int *before)
{
    Rule r = ruleparse(e->rule);
    Date a = e->start, u;
    long d;
    int count = 1;
    if (!r.freq || r.bad)
        return fail("Only RRULE-generated occurrences can split a series.");
    if (equaldate(a, pivot)) {
        *before = 0;
        return 1;
    }
    if (date_order(pivot, a) < 0)
        return fail("Occurrence precedes DTSTART.");
    for (d = a.day + 1; d <= pivot.day + 2; d++) {
        d = alignperiod(&r, e->start, d);
        if (d > pivot.day + 2)
            break;
        a = e->start;
        a.day = d;
        u = r.until;
        if (u.kind >= 0 && (u.kind == 3 ? d > u.day : epoch(a) > epoch(u)))
            break;
        if (!match(&r, e->start, d))
            continue;
        if (r.count && count >= r.count)
            break;
        if (equaldate(a, pivot)) {
            *before = count;
            return 1;
        }
        count++;
        if (date_order(a, pivot) > 0)
            break;
    }
    return fail("Selected occurrence is not an RRULE slot.");
}

static char *count_rule(const char *rule, int count)
{
    Buf b = { 0, 0, 0 };
    const char *p = rule, *q;
    size_t n;
    char tmp[48];
    while (*p) {
        q = strchr(p, ';');
        n = q ? (size_t)(q - p) : strlen(p);
        if (strncmp(p, "COUNT=", 6) && strncmp(p, "UNTIL=", 6)) {
            if (b.n)
                str(&b, ";");
            add(&b, p, n);
        }
        if (!q)
            break;
        p = q + 1;
    }
    sprintf(tmp, ";COUNT=%d", count);
    str(&b, tmp);
    return b.s;
}

int split_tail_rule(int ei, Date pivot, char *out, size_t cap)
{
    int master = event_master(ei), before;
    Rule r;
    char *p;
    if (master < 0)
        return fail("Series master not found.");
    if (!split_count(&events[master], pivot, &before))
        return 0;
    r = ruleparse(events[master].rule);
    p = r.count ? count_rule(events[master].rule, r.count - before) : dupstr(events[master].rule);
    if (strlen(p) >= cap) {
        free(p);
        return fail("Recurrence too long.");
    }
    strcpy(out, p);
    free(p);
    return 1;
}

static int locate_override(int master, Date rid)
{
    int i;
    for (i = 0; i < ne; i++)
        if (events[i].file == events[master].file && events[i].rid.kind >= 0 && equaldate(events[i].rid, rid))
            return i;
    return -1;
}

int event_instance(int master, Date rid)
{
    return locate_override(master, rid);
}

static int is_slot(Event *e, Date d)
{
    int n, ok;
    char saved[256];
    if (excluded(e->ex, d))
        return 0;
    if (equaldate(e->start, d) || excluded(e->rd, d))
        return 1;
    strcpy(saved, error);
    ok = split_count(e, d, &n);
    strcpy(error, saved);
    return ok;
}

static int mutation_one(int ei, Date rid, const EventChange *c, int cancel)
{
    int master = event_master(ei), ex, ok;
    Event *e, *src;
    File *f;
    Buf b = { 0, 0, 0 };
    EventChange ch;
    if (master < 0)
        return fail("Series master not found.");
    e = &events[master];
    f = &files[e->file];
    if (!*e->rule && !has_exceptions(master))
        return fail("This event is not a recurring series.");
    if (e->unsafe || !resource_ok(master) || !unchanged(f))
        return fail(*error ? error : "Protected series.");
    /* Imported exceptions carry their original RECURRENCE-ID. */
    if (events[ei].rid.kind >= 0)
        rid = events[ei].rid;
    ex = locate_override(master, rid);
    if (ex < 0 && !is_slot(e, rid))
        return fail("No such recurring occurrence.");
    src = ex >= 0 ? &events[ex] : e;
    if (src->unsafe)
        return fail("Protected occurrence.");
    if (cancel && ex < 0) {
        Date none;
        memset(&none, 0, sizeof none);
        none.kind = -1;
        ch = existing_change(e);
        add(&b, f->raw, e->begin);
        component(&b, e, &ch, e->uid, none, 0, 0, none, 0);
        b.n -= strlen("END:VEVENT\r\n");
        b.s[b.n] = 0;
        /* Canonical exclusion for a generated slot; no duplicate VEVENT. */
        dtprop(&b, "EXDATE", rid);
        str(&b, "END:VEVENT\r\n");
        str(&b, f->raw + e->end);
        ok = atomicwrite(f->path, &b, f);
        free(b.s);
        return ok;
    }
    ch = *c;
    ch.rule = "";
    if (ex >= 0) {
        add(&b, f->raw, src->begin);
        component(&b, src, &ch, e->uid, rid, 1, 0, rid, cancel);
        str(&b, f->raw + src->end);
    } else {
        add(&b, f->raw, e->end);
        component(&b, e, &ch, e->uid, rid, 1, 0, rid, cancel);
        str(&b, f->raw + e->end);
    }
    ok = atomicwrite(f->path, &b, f);
    free(b.s);
    if (ok)
        snprintf(saved_uid, sizeof saved_uid, "%s", e->uid);
    return ok;
}

static void raw_uid(Buf *b, Event *e, const char *uid)
{
    File *f = &files[e->file];
    int p = e->begin, off, dep = 0;
    char *l;
    while (p < e->end && (l = line(f->raw, &p, &off)) != NULL) {
        if (!strcasecmp(l, "BEGIN:VEVENT"))
            dep = 1;
        else if (keyis(l, "BEGIN"))
            dep++;
        if (dep == 1 && keyis(l, "UID"))
            textprop(b, "UID", uid);
        else
            add(b, f->raw + off, p - off);
        if (keyis(l, "END"))
            dep--;
        free(l);
    }
}

/* Partition a complete, single-UID CalDAV resource into two resources.
 * Future detached instances keep their identity under the new master UID.
 * Reject timing/rule shifts if future exceptions would become ambiguous. */
static int mutation_follow(int ei, int ci, Date pivot, const EventChange *c, int deleting)
{
    int master = event_master(ei), before, i, ok = 0, changed, future = 0;
    Event *e;
    File *f;
    EventChange head, tail;
    Buf past = { 0, 0, 0 }, next = { 0, 0, 0 };
    char *hr = NULL, uid[128], path[4096], base[150], tailrule[4096];
    Date none;
    memset(&none, 0, sizeof none);
    none.kind = -1;
    if (master < 0)
        return fail("Series master not found.");
    e = &events[master];
    f = &files[e->file];
    if (events[ei].rid.kind >= 0)
        pivot = events[ei].rid;
    if (e->unsafe || !resource_ok(master) || !unchanged(f))
        return fail(*error ? error : "Protected series.");
    if (!split_count(e, pivot, &before))
        return 0;
    if (!split_tail_rule(master, pivot, tailrule, sizeof tailrule))
        return 0;
    if (before == 0) {
        if (e->rd) {
            const char *p = e->rd;
            char tmp[64];
            size_t n;
            Date d;
            while (*p) {
                n = strcspn(p, ",");
                if (n < sizeof tmp) {
                    memcpy(tmp, p, n);
                    tmp[n] = 0;
                    d = dateparse(tmp, 0, "");
                    if (d.kind >= 0 && date_order(d, pivot) < 0)
                        return fail("Earlier RDATE precedes DTSTART; split protected.");
                }
                p += n;
                if (*p)
                    p++;
            }
        }
        if (deleting)
            return remove_scoped(master, SCOPE_ALL, pivot);
        return mutate_event(master, ci, SCOPE_ALL, pivot, c);
    }
    changed = !deleting && (!samewall(c->start, pivot) || strcmp(c->rule, tailrule));
    future = has_future_date(e->rd, pivot) || has_future_date(e->ex, pivot);
    for (i = 0; i < ne; i++)
        if (events[i].file == e->file && events[i].rid.kind >= 0 && date_order(events[i].rid, pivot) >= 0)
            future = 1;
    if (changed && future)
        return fail("Future exceptions exist: split without changing time/rule first.");
    hr = count_rule(e->rule, before);
    head = existing_change(e);
    head.rule = hr;
    if (!deleting) {
        makeuid(uid);
        if (!check_dest(ci, -1, uid)) {
            free(hr);
            return 0;
        }
        sprintf(base, "%s.ics", uid);
        if (!destpath(path, ci, base)) {
            free(hr);
            return 0;
        }
        tail = *c;
    }
    /* Preserve calendar envelope and VTIMEZONE in each resource, including
     * non-event metadata. Skip future exceptions in past and vice versa. */
    {
        int pos = 0;
        for (i = 0; i < ne; i++)
            if (events[i].file == e->file) {
                Event *v = &events[i];
                int later = v->rid.kind >= 0 && date_order(v->rid, pivot) >= 0;
                add(&past, f->raw + pos, v->begin - pos);
                if (!deleting)
                    add(&next, f->raw + pos, v->begin - pos);
                if (i == master) {
                    component(&past, e, &head, e->uid, none, 2, -1, pivot, 0);
                    if (!deleting)
                        component(&next, e, &tail, uid, none, 2, 1, pivot, 0);
                } else if (later) {
                    if (!deleting)
                        raw_uid(&next, v, uid);
                } else
                    add(&past, f->raw + v->begin, v->end - v->begin);
                pos = v->end;
            }
        str(&past, f->raw + pos);
        if (!deleting)
            str(&next, f->raw + pos);
    }
    if (deleting)
        ok = atomicwrite(f->path, &past, f);
    else if (atomicwrite(path, &next, NULL)) {
        if (atomicwrite(f->path, &past, f))
            ok = 1;
        else {
            /* staged destination discarded by failed transaction */
        }
    }
    if (ok)
        snprintf(saved_uid, sizeof saved_uid, "%s", deleting ? e->uid : uid);
    free(hr);
    free(past.s);
    free(next.s);
    return ok;
}

static int mutate_impl(int ei, int ci, int scope, Date rid, const EventChange *c)
{
    Event *e = NULL;
    File *f;
    Buf b = { 0, 0, 0 };
    Date none;
    char uid[128], path[4096], base[150];
    int ok;
    error[0] = saved_uid[0] = 0;
    memset(&none, 0, sizeof none);
    none.kind = -1;
    if (!validate(c))
        return 0;
    if (ei < 0) {
        if (!check_dest(ci, ei, ""))
            return 0;
        makeuid(uid);
        sprintf(base, "%s.ics", uid);
        if (!destpath(path, ci, base))
            return 0;
        envelope(&b);
        zone_envelope(&b, c->start, c->end);
        component(&b, NULL, c, uid, none, 0, 0, none, 0);
        str(&b, "END:VCALENDAR\r\n");
        ok = atomicwrite(path, &b, NULL);
        free(b.s);
        if (ok)
            strcpy(saved_uid, uid);
        return ok;
    }
    if (ei >= ne)
        return fail("Event not found.");
    if (scope == SCOPE_ONE) {
        if (ci != files[events[ei].file].calendar)
            return fail("One occurrence must stay in its series calendar.");
        return mutation_one(ei, rid, c, 0);
    }
    if (scope == SCOPE_FOLLOWING)
        return mutation_follow(ei, ci, rid, c, 0);
    ei = event_master(ei);
    if (ei < 0)
        return fail("Series master not found.");
    e = &events[ei];
    f = &files[e->file];
    if (e->unsafe)
        return fail("Protected or unsupported event.");
    if (!resource_ok(ei) || !unchanged(f))
        return 0;
    if (has_exceptions(ei) && (strcmp(c->rule, e->rule) || !samewall(c->start, e->start) || !samewall(c->end, e->finish)))
        return fail("Series contains exceptions: timing/rule edits are protected.");
    add(&b, f->raw, e->begin);
    component(&b, e, c, e->uid, e->rid, 0, 0, none, 0);
    str(&b, f->raw + e->end);
    ok = write_moved(f, &b, ci, ei, e->uid);
    free(b.s);
    if (ok)
        snprintf(saved_uid, sizeof saved_uid, "%s", e->uid);
    return ok;
}

static int remove_impl(int ei, int scope, Date rid)
{
    Event *e;
    File *f;
    EventChange c;
    int master;
    error[0] = 0;
    if (ei < 0 || ei >= ne)
        return fail("Event not found.");
    e = &events[ei];
    if (e->unsafe)
        return fail("Protected event.");
    if (scope == SCOPE_ONE) {
        c = existing_change(e);
        if (e->rid.kind < 0) {
            c.start = rid;
            c.end = occurrence_end(e, rid);
        }
        return mutation_one(ei, rid, &c, 1);
    }
    if (scope == SCOPE_FOLLOWING)
        return mutation_follow(ei, files[e->file].calendar, rid, NULL, 1);
    master = event_master(ei);
    if (master < 0)
        return fail("Series master not found.");
    e = &events[master];
    f = &files[e->file];
    if (e->unsafe || !resource_ok(master) || !unchanged(f))
        return fail(*error ? error : "Protected series.");
    if (!stage_delete(f))
        return 0;
    return 1;
}

int mutate_event(int ei, int ci, int scope, Date rid, const EventChange *c)
{
    char label[512];
    int ok;
    if (ei >= ne)
        return fail("Event not found.");
    if (jactive)
        return mutate_impl(ei, ci, scope, rid, c);
    snprintf(label, sizeof label, "%s: %.200s%s%.200s", ei < 0 ? "Create" : scope == SCOPE_ONE ? "Edit occurrence"
        : scope == SCOPE_FOLLOWING ? "Split series" : "Edit", ei >= 0 ? events[ei].title : c->title, ei >= 0 ? " -> "
        : "", ei >= 0 ? c->title : "");
    if (!journal_begin(label))
        return 0;
    ok = mutate_impl(ei, ci, scope, rid, c);
    return journal_finish(ok);
}

int remove_scoped(int ei, int scope, Date rid)
{
    char label[512];
    int ok;
    if (jactive)
        return remove_impl(ei, scope, rid);
    if (ei < 0 || ei >= ne)
        return fail("Event not found.");
    snprintf(label, sizeof label, "%s: %.450s", scope == SCOPE_ONE ? "Delete occurrence" : scope == SCOPE_FOLLOWING
        ? "Delete following" : "Delete", events[ei].title);
    if (!journal_begin(label))
        return 0;
    ok = remove_impl(ei, scope, rid);
    return journal_finish(ok);
}

/* Restore a canonical instance: remove its exclusion and/or detached
 * override, without dropping unrelated EXDATE values or properties. */
int recurrence_restore(int ei, Date rid)
{
    int m = event_master(ei), ex, ok = 0, p, off, dep = 0, changed = 0;
    Event *e;
    File *f;
    char *l, *v, *t, *end;
    Buf b = { 0, 0, 0 }, q = { 0, 0, 0 };
    Date d;
    if (m < 0)
        return fail("Series master not found.");
    e = &events[m];
    f = &files[e->file];
    if (e->unsafe)
        return fail("Protected recurrence.");
    if (!resource_ok(m) || !unchanged(f))
        return 0;
    ex = locate_override(m, rid);
    if (ex < 0 && !excluded(e->ex, rid))
        return fail("No exception at this original slot.");
    if (!journal_begin("Restore recurring occurrence"))
        return 0;
    parsing_file = e->file;
    p = 0;
    while ((l = line(f->raw, &p, &off)) != NULL) {
        if (ex >= 0 && off == events[ex].begin) {
            p = events[ex].end;
            free(l);
            changed = 1;
            continue;
        }
        if (off == e->begin)
            dep = 1;
        else if (dep && keyis(l, "BEGIN"))
            dep++;
        if (dep == 1 && keyis(l, "EXDATE") && (v = colon(l)) != NULL) {
            *v++ = 0;
            str(&q, l);
            str(&q, ":");
            t = v;
            while (*t) {
                end = strchr(t, ',');
                if (end)
                    *end = 0;
                d = propdate(l, t);
                if (equaldate(d, rid))
                    changed = 1;
                else {
                    if (q.s[q.n - 1] != ':')
                        str(&q, ",");
                    str(&q, t);
                }
                if (!end)
                    break;
                t = end + 1;
            }
            if (q.s[q.n - 1] != ':')
                folded(&b, q.s);
            free(q.s);
            memset(&q, 0, sizeof q);
            free(l);
            continue;
        }
        if (dep == 1 && (keyis(l, "DTSTAMP") || keyis(l, "LAST-MODIFIED") || keyis(l, "SEQUENCE"))) {
            free(l);
            continue;
        }
        if (dep == 1 && keyis(l, "END"))
            stamp(&b, e->sequence + 1);
        add(&b, f->raw + off, (size_t)(p - off));
        if (dep && keyis(l, "END"))
            dep--;
        free(l);
    }
    if (changed)
        ok = atomicwrite(f->path, &b, f);
    else
        fail("Exception not found in resource.");
    free(b.s);
    return journal_finish(ok);
}

int recurrence_rdate(int ei, Date d, int adding)
{
    int m = event_master(ei), p, off, dep = 0, ok = 0, changed = 0;
    Event *e;
    File *f;
    EventChange c;
    Date none, a;
    Buf b = { 0, 0, 0 }, q = { 0, 0, 0 };
    char *l, *v, *t, *end;
    if (m < 0)
        return fail("Series master not found.");
    e = &events[m];
    f = &files[e->file];
    if (e->unsafe)
        return fail("Protected recurrence.");
    if (!resource_ok(m) || !unchanged(f))
        return 0;
    if (!knownzone(d) || d.kind < 0 || (d.kind == 3) != (e->start.kind == 3))
        return fail("RDATE must match DTSTART value type.");
    if (d.kind != 3) {
        Date z = date_in_zone(epoch(d), e->start);
        if (epoch(z) == epoch(d))
            d = z;
    }
    if (adding && (excluded(e->ex, d) || is_slot(e, d) || locate_override(m, d) >= 0))
        return fail("Slot already exists or is excluded; restore it instead.");
    if (!adding && (!excluded(e->rd, d) || locate_override(m, d) >= 0))
        return fail("Additional date not found or has a detached override; restore the override first.");
    if (!journal_begin(adding ? "Add RDATE occurrence" : "Remove RDATE occurrence"))
        return 0;
    if (adding) {
        memset(&none, 0, sizeof none);
        none.kind = -1;
        c = existing_change(e);
        add(&b, f->raw, e->begin);
        component(&b, e, &c, e->uid, none, 0, 0, none, 0);
        b.n -= strlen("END:VEVENT\r\n");
        b.s[b.n] = 0;
        dtprop(&b, "RDATE", d);
        str(&b, "END:VEVENT\r\n");
        str(&b, f->raw + e->end);
        ok = atomicwrite(f->path, &b, f);
    } else {
        parsing_file = e->file;
        p = 0;
        while ((l = line(f->raw, &p, &off)) != NULL) {
            if (off == e->begin)
                dep = 1;
            else if (dep && keyis(l, "BEGIN"))
                dep++;
            if (dep == 1 && keyis(l, "RDATE") && (v = colon(l)) != NULL) {
                *v++ = 0;
                str(&q, l);
                str(&q, ":");
                t = v;
                while (*t) {
                    end = strchr(t, ',');
                    if (end)
                        *end = 0;
                    a = propdate(l, t);
                    if (equaldate(a, d))
                        changed = 1;
                    else {
                        if (q.s[q.n - 1] != ':')
                            str(&q, ",");
                        str(&q, t);
                    }
                    if (!end)
                        break;
                    t = end + 1;
                }
                if (q.s[q.n - 1] != ':')
                    folded(&b, q.s);
                free(q.s);
                memset(&q, 0, sizeof q);
                free(l);
                continue;
            }
            if (dep == 1 && (keyis(l, "DTSTAMP") || keyis(l, "LAST-MODIFIED") || keyis(l, "SEQUENCE"))) {
                free(l);
                continue;
            }
            if (dep == 1 && keyis(l, "END"))
                stamp(&b, e->sequence + 1);
            add(&b, f->raw + off, (size_t)(p - off));
            if (dep && keyis(l, "END"))
                dep--;
            free(l);
        }
        if (changed)
            ok = atomicwrite(f->path, &b, f);
    }
    free(b.s);
    return journal_finish(ok);
}

int save_event_full(int ei, int ci, Date a, Date z, const char *title, const char *location, const char *notes,
    const char *rule, const char *transp, const char *visibility)
{
    EventChange c;
    memset(&c, 0, sizeof c);
    c.start = a;
    c.end = z;
    c.title = title;
    c.location = location;
    c.notes = notes;
    c.rule = rule;
    c.transp = transp;
    c.visibility = visibility;
    return mutate_event(ei, ci, SCOPE_ALL, a, &c);
}

int save_event(int ei, int ci, Date a, Date z, const char *title, const char *location, const char *notes, const char *rule)
{
    return save_event_full(ei, ci, a, z, title, location, notes, rule, NULL, NULL);
}

int delete_event(int ei)
{
    Date d;
    memset(&d, 0, sizeof d);
    return remove_scoped(ei, SCOPE_ALL, d);
}
