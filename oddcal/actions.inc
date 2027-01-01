/* Search and event clipboard. Clipboard owns text, never borrows event pointers
 * across reloads. Cut is a pending move, not an eager deletion. */
static struct {
    char *title, *location, *notes, *rule, *transp, *privacy, *attendees, *reminders, *uid, *path, *raw;
    Date start, end;
    long displayed_day;
    int cut, valid;
    char id[64];
} eclip;

static void clipclear(void)
{
    free(eclip.title);
    free(eclip.location);
    free(eclip.notes);
    free(eclip.rule);
    free(eclip.transp);
    free(eclip.privacy);
    free(eclip.attendees);
    free(eclip.reminders);
    free(eclip.uid);
    free(eclip.path);
    free(eclip.raw);
    memset(&eclip, 0, sizeof eclip);
}

/* Length-prefixed fields make the portable occurrence independent of ABI. */
static void clipfield(Buf *b, const char *v)
{
    char n[32];
    snprintf(n, sizeof n, "%lu:", (unsigned long)strlen(v));
    str(b, n);
    str(b, v);
}
static char *takefield(const char **p, const char *end)
{
    char *q, *v;
    unsigned long n;
    if (*p >= end || **p < '0' || **p > '9') return NULL;
    n = strtoul(*p, &q, 10);
    if (q >= end || *q != ':' || n > (unsigned long)(end-q-1)) return NULL;
    v = grow(NULL, n+1);
    memcpy(v, q+1, n);
    v[n] = 0;
    *p = q+1+n;
    return v;
}
static int eventpublish(void)
{
    Buf text = {0}, rich = {0};
    char a[32], b[32], d[32];
    int ok;
    datestr(eclip.start, a);
    datestr(eclip.end, b);
    daystr(eclip.start.day, d);
    str(&text, eclip.title);
    str(&text, "\n"); str(&text, d);
    if (eclip.start.kind != 3) { str(&text, " "); str(&text, a+9); }
    str(&text, " - "); daystr(eclip.end.day, d); str(&text, d);
    if (eclip.end.kind != 3) { str(&text, " "); str(&text, b+9); }
    if (*eclip.location) { str(&text, "\n"); str(&text, eclip.location); }
    if (*eclip.notes) { str(&text, "\n"); str(&text, eclip.notes); }
    clipfield(&rich, a); clipfield(&rich, eclip.start.zone);
    clipfield(&rich, b); clipfield(&rich, eclip.end.zone);
    snprintf(d, sizeof d, "%ld", eclip.displayed_day);
    clipfield(&rich, d);
    clipfield(&rich, eclip.title); clipfield(&rich, eclip.location);
    clipfield(&rich, eclip.notes); clipfield(&rich, eclip.transp);
    clipfield(&rich, eclip.privacy);
    clipfield(&rich, eclip.attendees); clipfield(&rich, eclip.reminders);
    ok = officeclip_put(OFFCLIP_EVENT, &text, &rich, eclip.id);
    free(text.s); free(rich.s);
    return ok;
}
static int eventimport(OfficeClip *c)
{
    char *v[12] = {0}, *tail;
    const char *p = c->rich.s, *end = p ? p+c->rich.n : p;
    int i, ok = 0;
    Date a, b;
    long day;
    if (c->kind != OFFCLIP_EVENT || !p) return 0;
    for (i = 0; i < 12; i++) if (!(v[i] = takefield(&p, end))) goto done;
    a = dateparse(v[0], *v[1] ? 2 : 0, v[1]);
    b = dateparse(v[2], *v[3] ? 2 : 0, v[3]);
    day = strtol(v[4], &tail, 10);
    if (p != end || *tail || a.kind < 0 || b.kind < 0 ||
        day < a.day-2 || day > a.day+2) goto done;
    clipclear();
    eclip.start = a; eclip.end = b; eclip.displayed_day = day;
    eclip.title = dupstr(v[5]); eclip.location = dupstr(v[6]);
    eclip.notes = dupstr(v[7]); eclip.transp = dupstr(v[8]);
    eclip.privacy = dupstr(v[9]);
    eclip.attendees = dupstr(v[10]); eclip.reminders = dupstr(v[11]); eclip.rule = dupstr("");
    strcpy(eclip.id, c->id); eclip.valid = 1;
    ok = 1;
done:
    for (i = 0; i < 12; i++) free(v[i]);
    return ok;
}

static void eventcopy(int cut)
{
    Event *e;
    Occ *o;
    File *f;
    long t;
    if (!nlist) {
        strcpy(msg, "No event selected.");
        return;
    }
    o = &occ[list[sel]];
    e = &events[o->event];
    f = &files[e->file];
    if (e->start.tzref || e->finish.tzref) {
        strcpy(msg, "Use Duplicate or Edit for embedded timezone events.");
        return;
    }
    if (cut && (readonly || e->unsafe || *e->rule || e->ex || e->rd || e->rid.kind >= 0)) {
        strcpy(msg, "Cut is only available for editable single events.");
        return;
    }
    clipclear();
    eclip.title = dupstr(e->title);
    eclip.location = dupstr(e->location);
    eclip.notes = dupstr(e->notes);
    eclip.transp = dupstr(e->transp);
    eclip.privacy = dupstr(e->visibility);
    eclip.attendees = dupstr(e->attendees ? e->attendees : "");
    eclip.reminders = dupstr(e->reminders ? e->reminders : "");
    eclip.rule = dupstr("");
    eclip.uid = dupstr(e->uid);
    eclip.path = dupstr(f->path);
    if (cut)
        eclip.raw = dupstr(f->raw);
    eclip.start = o->original;
    eclip.end = e->finish;
    if (eclip.start.kind == 3)
        eclip.end.day = eclip.start.day + e->duration / 86400L;
    else if (!samewall(eclip.start, e->start)) {
        t = epoch(eclip.start) + e->duration;
        eclip.end = date_in_zone(t, e->finish);
    }
    eclip.displayed_day = o->day;
    eclip.cut = cut;
    eclip.valid = 1;
    if (!eventpublish()) {
        clipclear();
        snprintf(msg, sizeof msg, "%.255s", error_msg);
        return;
    }
    strcpy(msg, cut ? "Event cut (pending move). Go to new date; Ctrl-V." : "Occurrence copied. Go to date; Ctrl-V creates a new event.");
}

static void eventpaste(void)
{
    Date a, b;
    int i, ei = -1, ci;
    long delta;
    OfficeClip c;
    if (readonly) {
        strcpy(msg, "Read-only mode");
        return;
    }
    if (!officeclip_get(&c)) {
        snprintf(msg, sizeof msg, "%.255s", error_msg);
        return;
    }
    if ((!eclip.valid || strcmp(eclip.id, c.id)) && !eventimport(&c)) {
        officeclip_free(&c);
        strcpy(msg, "Clipboard has no event. Paste text in an event field.");
        return;
    }
    officeclip_free(&c);
    a = eclip.start;
    b = eclip.end;
    delta = focus - eclip.displayed_day;
    a.day += delta;
    b.day += delta;
    ci = default_calendar();
    if (eclip.cut) {
        for (i = 0; i < ne; i++)
            if (!strcmp(events[i].uid, eclip.uid) && !strcmp(files[events[i].file].path, eclip.path) && events[i].rid.kind < 0) {
                ei = i;
                break;
            }
        if (ei < 0 || strcmp(files[events[ei].file].raw, eclip.raw)) {
            strcpy(msg, "Cut source changed or was removed; cut again.");
            return;
        }
        ci = files[events[ei].file].calendar;
        if (!confirm("Move original event to focused date?"))
            return;
    } else if (nc > 1) {
        const char **items = grow(NULL, nc * sizeof *items);
        for (i = 0; i < nc; i++)
            items[i] = cals[i].name;
        ci = choose("Paste into calendar", items, nc, ci >= 0 && ci < nc ? ci : 0);
        free(items);
        if (ci < 0)
            return;
    }
    {
    EventChange change;
    memset(&change, 0, sizeof change);
    change.start = a; change.end = b;
    change.title = eclip.title; change.location = eclip.location; change.notes = eclip.notes;
    change.rule = eclip.rule;
    if (!eclip.cut) {
        change.transp = eclip.transp; change.visibility = eclip.privacy;
        change.attendees = eclip.attendees; change.reminders = eclip.reminders;
    }
    if (mutate_event(ei, ci, SCOPE_ALL, a, &change)) {
        if (eclip.cut)
            clipclear();
        reload_saved(ci, a);
        strcpy(msg, ei >= 0 ? "Event moved." : "Event copied to focused date.");
    } else
        strcpy(msg, error);
    }
}

static long search_anchor;

static int searchcmp(const void *a, const void *b)
{
    int i = *(const int *) a, j = *(const int *) b;
    long x = events[i].start.day - search_anchor, y = events[j].start.day - search_anchor;
    if (x < 0)
        x = -x;
    if (y < 0)
        y = -y;
    if (x != y)
        return x < y ? -1 : 1;
    return strcmp(events[i].title, events[j].title);
}

static void search_open(int ei, long d)
{
    int j, found = 0, ci = files[events[ei].file].calendar;
    if (calmask && !calmask[ci]) {
        calmask[ci] = 1;
        calendar_selection_update();
    }
    search[0] = 0;
    focus = d;
    view = 1;
    sel = 0;
    rebuild();
    for (j = 0; j < nlist; j++)
        if (occ[list[j]].event == ei) {
            sel = j;
            found = 1;
            break;
        }
    if (!found)
        strcpy(msg, "Result could not be expanded; see import warnings.");
    if (found)
        open_event(ei);
    else if (!readonly && !events[ei].unsafe)
        edit(ei);
}

static void globalsearch(void)
{
    char query[256] = "", b[2048], ds[32];
    int *results = NULL, n = 0, y, x, w, h, rowsavail, selected = 0, top = 0, pc = 0, i, j, k, r, dirty = 1, ei;
    long d;
    Date a;
    search_anchor = focus;
    while (!stopflag) {
        if (dirty) {
            n = 0;
            if (*query)
                for (i = 0; i < ne; i++)
                    if (!events[i].cancelled && events[i].start.kind >= 0 && query_all(query, events[i].title,
                        events[i].location, events[i].notes)) {
                        results = grow(results, (n + 1) * sizeof *results);
                        results[n++] = i;
                    }
            if (n > 1)
                qsort(results, n, sizeof *results, searchcmp);
            dirty = 0;
        }
        box(&y, &x, &w, &h, "Search all calendars", 96, 25);
        put(y + 1, x + 2, w - 4, C_ACCENT, "Title, location or description (all dates)");
        put(y + 2, x + 2, w - 4, C_SELECT, query);
        rowsavail = h - 5;
        if (rowsavail < 1)
            rowsavail = 1;
        if (selected >= n)
            selected = n - 1;
        if (selected < 0)
            selected = 0;
        if (selected < top)
            top = selected;
        if (selected >= top + rowsavail)
            top = selected - rowsavail + 1;
        for (r = 0; r < rowsavail && r + top < n; r++) {
            i = results[r + top];
            daystr(events[i].start.day, ds);
            snprintf(b, sizeof b, "%s %s%s [%s]", ds, events[i].title, repeat_mark(&events[i]), cals[files[events[i].file].calendar].name);
            put(y + 3 + r, x + 2, w - 4, r + top == selected ? C_SELECT : C_NORMAL, b);
        }
        snprintf(b, sizeof b, "%d matches | Enter open event | Esc close", n);
        put(y + h - 2, x + 2, w - 4, C_BAR, b);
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
        } else if ((k == 13 || k == 10) && n) {
            ei = results[selected];
            a = events[ei].start;
            d = a.kind == 3 ? a.day : localdate(epoch(a)).day;
            if (*events[ei].rule || (events[ei].rd && *events[ei].rd)) {
                expand(focus, focus + 366);
                for (j = 0; j < no; j++)
                    if (occ[j].event == ei) {
                        d = occ[j].day;
                        break;
                    }
            }
            free(results);
            search_open(ei, d);
            return;
        } else if (insertkey(query, sizeof query, &pc, k)) {
            dirty = 1;
            selected = top = 0;
        }
    }
    free(results);
}

/* Advanced search: independent field queries and calendar checklist.
 * Date filters refer to actual local occurrence start dates. Results are one
 * per resource/exception, choosing the latest bounded or first future match. */
typedef struct {
    int event;
    long day;
    int sec;
} SearchResult;

static int advancedcmp(const void *a, const void *b)
{
    const SearchResult *x = a, *y = b;
    if (x->day != y->day)
        return x->day > y->day ? -1 : 1;
    if (x->sec != y->sec)
        return x->sec > y->sec ? -1 : 1;
    return strcmp(events[x->event].title, events[y->event].title);
}

static int calendar_checklist(unsigned char *mask, const char *title)
{
    unsigned char *draft = grow(NULL, (size_t)(nc ? nc : 1));
    int y, x, w, h, i, k, selected = 0, top = 0, room;
    char line[512];
    memcpy(draft, mask, (size_t) nc);
    while (!stopflag) {
        box(&y, &x, &w, &h, title, 72, 22);
        room = h - 4;
        if (room < 1)
            break;
        if (selected < top)
            top = selected;
        if (selected >= top + room)
            top = selected - room + 1;
        for (i = 0; i < room && top + i < nc; i++) {
            snprintf(line, sizeof line, "[%c] %s%s", draft[top + i] ? 'x' : ' ', cals[top + i].name, cals[top + i].writable
                ? "" : " [read-only]");
            /* Keep the checkbox highlighted independently of the event colour. */
            put(y + 1 + i, x + 2, 4, top + i == selected ? C_DIALOG_HIGHLIGHT : C_NORMAL, line);
            colour_preview(y + 1 + i, x + 6, w - 8, cals[top + i].colour, top + i == selected, line + 4);
        }
        put(y + h - 3, x + 2, w - 4, C_DIM, "A all | N none | Space toggle | Ctrl-S OK | Esc cancel");
        if (w >= 38) {
            put(y + h - 2, x + 2, 7, C_BUTTON, "[ All ]");
            put(y + h - 2, x + 10, 8, C_BUTTON, "[ None ]");
            put(y + h - 2, x + 19, 6, C_BUTTON_SEL, "[ OK ]");
            put(y + h - 2, x + 26, 10, C_BUTTON, "[ Cancel ]");
        } else
            put(y + h - 2, x + 2, w - 4, C_BAR, "A all | N none | ^S OK");
        k = key();
        if (w >= 38 && k == MOUSE && leftclick() && my == y + h - 2) {
            if (mx >= x + 2 && mx < x + 9)
                k = 'a';
            else if (mx >= x + 10 && mx < x + 18)
                k = 'n';
            else if (mx >= x + 19 && mx < x + 25)
                k = 19;
            else if (mx >= x + 26 && mx < x + 36)
                k = 27;
        }
        if (k == 27)
            break;
        if (k == 19) {
            memcpy(mask, draft, (size_t) nc);
            free(draft);
            return 1;
        }
        if (k == 'a' || k == 'A')
            memset(draft, 1, (size_t) nc);
        else if (k == 'n' || k == 'N')
            memset(draft, 0, (size_t) nc);
        else if (k == UP && selected > 0)
            selected--;
        else if (k == DOWN && selected + 1 < nc)
            selected++;
        else if ((k == 13 || k == 10 || k == ' ') && nc)
            draft[selected] = !draft[selected];
        else if (k == MOUSE) {
            if (wheel()) {
                selected += wheel();
                if (selected < 0)
                    selected = 0;
                if (selected >= nc)
                    selected = nc ? nc - 1 : 0;
            } else if (leftclick() && mx >= x + 2 && mx < x + w - 2 && my > y && my <= y + room && top + my - y - 1 < nc) {
                selected = top + my - y - 1;
                draft[selected] = !draft[selected];
            }
        }
    }
    free(draft);
    return 0;
}

/* Bulk operations are explicit, apply to selected masters/one-offs and
 * form one journal transaction. No calendar is changed on preflight error. */
static int bulk_edit(SearchResult *results, unsigned char *marked, int n)
{
    const char *opts[] = {
        "Set title",
        "Set location",
        "Set description",
        "Set reminders",
        "Move to calendar",
        "Delete selected events",
        "Cancel"
    };
    char value[4096] = "", label[128];
    int k, i, ci = -1, count = 0, ok = 1, ei;
    Event *e;
    EventChange c;
    if (readonly) {
        strcpy(msg, "Read-only mode.");
        return 0;
    }
    for (i = 0; i < n; i++)
        if (marked[i])
            count++;
    if (!count) {
        strcpy(msg, "Mark results with Space first.");
        return 0;
    }
    k = choose("Bulk edit selected results", opts, 7, 0);
    if (k < 0 || k == 6)
        return 0;
    if (k == 4) {
        ci = choose_calendar("Destination calendar", default_calendar());
        if (ci < 0 || !cals[ci].writable)
            return 0;
    } else if (k != 5 && !prompt(opts[k], k == 3 ? "Minutes before start, comma-separated" : "Replacement text (empty clears field)",
        value, sizeof value))
        return 0;
    snprintf(label, sizeof label, "%s: %d selected resources (recurring masters mean entire series)", opts[k],
        count);
    if (!confirm_detail("Apply bulk operation to marked results?", label))
        return 0;
    if (k == 5 && !confirm("Really delete ALL marked resources and their series?"))
        return 0;
    for (i = 0; i < n; i++)
        if (marked[i]) {
            e = &events[results[i].event];
            if (e->rid.kind >= 0 || e->unsafe || !cals[files[e->file].calendar].writable) {
                strcpy(msg, "Bulk edit refused: selection includes detached, protected or read-only events.");
                return 0;
            }
        }
    if (!journal_begin(label)) {
        strcpy(msg, error);
        return 0;
    }
    progress_begin();
    for (i = 0; i < n && ok; i++)
        if (marked[i]) {
            ei = results[i].event;
            e = &events[ei];
            progress_tick();
            if (k == 5)
                ok = remove_scoped(ei, SCOPE_ALL, e->start);
            else {
                memset(&c, 0, sizeof c);
                c.start = e->start;
                c.end = e->finish;
                c.title = k == 0 ? value : e->title;
                c.location = k == 1 ? value : e->location;
                c.notes = k == 2 ? value : e->notes;
                c.rule = e->rule;
                c.reminders = k == 3 ? value : NULL;
                ok = mutate_event(ei, k == 4 ? ci : files[e->file].calendar, SCOPE_ALL, e->start, &c);
            }
        }
    ok = journal_finish(ok);
    progress_end();
    if (!ok) {
        strcpy(msg, error);
        return 0;
    }
    parent_w = 0;
    reload();
    snprintf(msg, sizeof msg, "Bulk operation saved: %d resources. Ctrl-Z to undo.", count);
    return 1;
}

static int advanced_results(const unsigned char *mask, const char *from, const char *through, const char *title,
    const char *description, const char *location, int regex)
{
    regex_t re[3];
    const char *patterns[] = { title, description, location };
    int compiled[3] = { 0, 0, 0 }, j, match;
    unsigned char *marked;
    int i, n = 0, y, x, w, h, room, k, selected = 0, top = 0, r, ei;
    Date a, b;
    long d;
    long *days = grow(NULL, (size_t)(ne ? ne : 1) * sizeof *days);
    int *secs = grow(NULL, (size_t)(ne ? ne : 1) * sizeof *secs);
    SearchResult *results = grow(NULL, (size_t)(ne ? ne : 1) * sizeof *results);
    char line[2048], ds[32];
    if (regex) {
        for (j = 0; j < 3; j++)
            if (*patterns[j]) {
                int rc = regcomp(&re[j], patterns[j], REG_EXTENDED | REG_ICASE | REG_NOSUB);
                if (rc) {
                    regerror(rc, &re[j], msg, sizeof msg);
                    for (i = 0; i < j; i++)
                        if (compiled[i])
                            regfree(&re[i]);
                    free(days);
                    free(secs);
                    free(results);
                    return -1;
                }
                compiled[j] = 1;
            }
    }
    progress_begin();
    a = parsedate(from, today());
    b = parsedate(through, today());
    if (*through)
        history_latest(b.day, -1, days, secs);
    else if (*from)
        history_next(a.day, days, secs);
    else {
        for (i = 0; i < ne; i++) {
            Date z = events[i].start;
            if (z.kind >= 0 && z.kind != 3)
                z = localdate(epoch(z));
            days[i] = z.day;
            secs[i] = z.sec;
        }
    }
    for (i = 0; i < ne; i++) {
        Event *e = &events[i];
        if (e->cancelled || e->start.kind < 0 || !mask[files[e->file].calendar])
            continue;
        if (days[i] == 2147483647L || days[i] == -2147483647L || (*from && days[i] < a.day) || (*through && days[i] > b.day))
            continue;
        if (regex) {
            const char *fields[] = { e->title, e->notes, e->location };
            match = 1;
            for (j = 0; j < 3; j++)
                if (compiled[j] && regexec(&re[j], fields[j], 0, NULL, 0))
                    match = 0;
            if (!match)
                continue;
        } else if (!query_all(title, e->title, NULL, NULL) || !query_all(description, e->notes, NULL, NULL) || !query_all(location,
            e->location, NULL, NULL))
            continue;
        results[n].event = i;
        results[n].day = days[i];
        results[n].sec = secs[i];
        n++;
    }
    progress_end();
    for (j = 0; j < 3; j++)
        if (compiled[j])
            regfree(&re[j]);
    free(days);
    free(secs);
    if (n > 1)
        qsort(results, n, sizeof *results, advancedcmp);
    marked = grow(NULL, (size_t)(n ? n : 1));
    memset(marked, 0, (size_t) n);
    while (!stopflag) {
        box(&y, &x, &w, &h, "Advanced search results", 96, 25);
        room = h - 4;
        if (room < 1)
            break;
        if (selected < top)
            top = selected;
        if (selected >= top + room)
            top = selected - room + 1;
        for (r = 0; r < room && r + top < n; r++) {
            i = r + top;
            ei = results[i].event;
            daystr(results[i].day, ds);
            snprintf(line, sizeof line, "[%c] %s  %s [%s]", marked[i] ? 'x' : ' ', ds, events[ei].title, cals[files[events[ei].file].calendar].name);
            put(y + 1 + r, x + 2, w - 4, i == selected ? C_DIALOG_HIGHLIGHT : C_NORMAL, line);
        }
        if (!n)
            put(y + 1, x + 2, w - 4, C_DIM, "No matching appointments.");
        snprintf(line, sizeof line, "%d matches | Enter open | Space mark | Ctrl-A all | B bulk | Esc", n);
        put(y + h - 2, x + 2, w - 4, C_BAR, line);
        k = key();
        if (k == 27 || k == 3)
            break;
        if (k == ' ' && n) {
            marked[selected] = !marked[selected];
            continue;
        }
        if (k == 1) {
            memset(marked, 1, (size_t) n);
            continue;
        }
        if (k == 'b' || k == 'B') {
            if (bulk_edit(results, marked, n)) {
                free(marked);
                free(results);
                return 1;
            }
            if (*msg)
                textdialog("Bulk edit", msg);
            continue;
        }
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && mx >= x + 2 && mx < x + w - 2 && my > y && my <= y + room && top + my - y - 1 < n) {
                selected = top + my - y - 1;
                if (mx < x + 6) {
                    marked[selected] = !marked[selected];
                    continue;
                }
                k = 13;
            }
        }
        if (k == UP && selected > 0)
            selected--;
        else if (k == DOWN && selected + 1 < n)
            selected++;
        else if (k == PGUP) {
            selected -= room;
            if (selected < 0)
                selected = 0;
        } else if (k == PGDN) {
            selected += room;
            if (selected >= n)
                selected = n ? n - 1 : 0;
        } else if ((k == 13 || k == 10) && n) {
            ei = results[selected].event;
            d = results[selected].day;
            free(marked);
            free(results);
            parent_w = 0;
            search_open(ei, d);
            return 1;
        }
    }
    free(marked);
    free(results);
    return 0;
}

static void advancedsearch(void)
{
    unsigned char *mask = grow(NULL, (size_t)(nc ? nc : 1));
    char from[80] = "", through[80] = "", title[256] = "", description[256] = "", location[256] = "", line[256],
        notice[128] = "";
    char *values[] = { NULL, from, through, title, description, location, NULL, NULL, NULL };
    int caps[] = { 0, sizeof from, sizeof through, sizeof title, sizeof description, sizeof location, 0, 0, 0 };
    const char *labels[] = {
        "Calendars",
        "From date",
        "Through date",
        "Title",
        "Description",
        "Location",
        "Search mode",
        "Clear criteria",
        "Search"
    };
    int field = 0, pos = 0, anchor = -1, y, x, w, h, room, first = 0, i, r, k, count, vx, vw, off, regex = 0, rc;
    Date a, b;
    memset(mask, 1, (size_t) nc);
    while (!stopflag) {
        parent_w = 0;
        box(&y, &x, &w, &h, "Advanced search", 84, 16);
        parent_x = x;
        parent_y = y;
        parent_w = w;
        parent_h = h;
        room = h - 5;
        if (room < 1 || w < 20)
            break;
        if (field < first)
            first = field;
        if (field >= first + room)
            first = field - room + 1;
        vx = x + (w >= 42 ? 19 : 14);
        vw = x + w - vx - 2;
        count = 0;
        for (i = 0; i < nc; i++)
            if (mask[i])
                count++;
        for (i = first, r = y + 1; i < 9 && r < y + 1 + room; i++, r++) {
            put(r, x + 2, vx - x - 3, i == field ? C_ACCENT : C_NORMAL, labels[i]);
            if (i == 0) {
                if (count == nc)
                    strcpy(line, "All calendars [Select]");
                else
                    snprintf(line, sizeof line, "%d of %d [Select]", count, nc);
                put(r, vx, vw, i == field ? C_DIALOG_HIGHLIGHT : C_BUTTON, line);
            } else if (i == 6)
                put(r, vx, vw, i == field ? C_BUTTON_SEL : C_BUTTON, regex ? "Regular expressions" : "Keywords / phrases");
            else if (i == 7)
                put(r, vx, vw, i == field ? C_BUTTON_SEL : C_BUTTON, "[ Clear criteria ]");
            else if (i == 8)
                put(r, vx, vw, i == field ? C_BUTTON_SEL : C_BUTTON, "[ Search ]");
            else {
                off = i == field && pos >= vw ? pos - vw + 1 : 0;
                while (off > 0 && ((unsigned char) values[i][off] & 192) == 128)
                    off--;
                put(r, vx, i <= 2 && vw >= 24 ? vw-11 : vw, i == field ? C_SELECT : C_NORMAL, *values[i] ? values[i] + off : i <= 2 ? "(any date)"
                    : "(any text)");
                if (i <= 2 && vw >= 24) put(r, x+w-13, 11, C_BUTTON, "[Pick date]");
                if (i == field)
                    screen_cursor(r, vx + pos - off);
            }
        }
        put(y + h - 3, x + 2, w - 4, C_DIM, regex ? "Regex (POSIX extended, case insensitive) | F2 keywords" : "All keywords; quoted text is an exact phrase. F2 regex"
            );
        put(y + h - 2, x + 2, w - 4, C_BAR, *notice ? notice : field == 1 || field == 2 ? "Type date | Enter/F3 picker | Ctrl-S search | Esc" : "Tab fields | Ctrl-S search | Esc close");
        k = key();
        screen_hide();
        notice[0] = 0;
        if (k == 27)
            break;
        if (k == F2) {
            regex = !regex;
            continue;
        }
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && mx >= x + 2 && mx < x + w - 2 && my > y && my <= y + room && first + my - y - 1 < 9) {
                field = first + my - y - 1;
                pos = values[field] ? (int) strlen(values[field]) : 0;
                anchor = -1;
                if (!values[field] || (field <= 2 && vw >= 24 && mx >= x+w-13))
                    k = 13;
                else
                    continue;
            } else
                continue;
        }
        if (k == 19 || (field == 8 && (k == 13 || k == 10 || k == ' '))) {
            a = parsedate(from, today());
            b = parsedate(through, today());
            if ((*from && a.kind != 3) || (*through && b.kind != 3)) {
                strcpy(notice, "Enter valid dates (or leave blank).");
                continue;
            }
            if (*from && *through && a.day > b.day) {
                strcpy(notice, "From date must not follow through date.");
                continue;
            }
            rc = advanced_results(mask, from, through, title, description, location, regex);
            if (rc > 0) {
                free(mask);
                return;
            }
            if (rc < 0)
                snprintf(notice, sizeof notice, "Invalid regex: %.100s", msg);
            continue;
        }
        if (field == 6 && (k == 13 || k == 10 || k == ' ')) {
            regex = !regex;
            continue;
        }
        if (field == 7 && (k == 13 || k == 10 || k == ' ')) {
            from[0] = through[0] = title[0] = description[0] = location[0] = 0;
            memset(mask, 1, (size_t) nc);
            regex = 0;
            continue;
        }
        if (field == 0 && (k == 13 || k == 10 || k == ' ')) {
            calendar_checklist(mask, "Search calendars");
            continue;
        }
        if ((field == 1 || field == 2) && (k == 13 || k == 10 || k == F3)) {
            Date base = today();
            base.day = focus;
            if (field == 2 && *from) {
                Date lower = parsedate(from, base);
                if (lower.kind == 3) base = lower;
            }
            if (datepicker(values[field], base, 1)) { pos = (int)strlen(values[field]); anchor = -1; }
            continue;
        }
        if (k == 9 || k == DOWN || k == UP || k == BTAB || k == 13 || k == 10) {
            field = (field + (k == UP || k == BTAB ? 8 : 1)) % 9;
            pos = values[field] ? (int) strlen(values[field]) : 0;
            anchor = -1;
            continue;
        }
        if (values[field])
            textkey(values[field], caps[field], &pos, &anchor, k, 0);
    }
    parent_w = 0;
    free(mask);
}

static void calendarchoosecolour(void)
{
    static const int preview[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    int i, k, saved;
    i = choose_calendar("Calendar colour", calfilter >= 0 ? calfilter : 0);
    if (i < 0)
        return;
    k = choose_coloured("Colour", colour_names, 8, cals[i].colour, preview);
    if (k < 0)
        return;
    saved = colour_save(cals[i].path, k);
    colourrule(cals[i].path, k);
    colours_apply();
    if (saved)
        snprintf(msg, sizeof msg, "Calendar colour saved: %.180s.", cals[i].name);
    else
        strcpy(msg, "Colour changed for session only: cannot save Oddcal preferences.");
}

/* One entry point for calendar settings. Visibility is session-local, as in
 * Select Calendars; colour and default destination use the existing rc file. */
static void manage_calendars(void)
{
    const char *items[5];
    char visibility[80], def[256];
    int k, i, current = 0;
    while (!stopflag) {
        snprintf(visibility, sizeof visibility, "Visibility (%d of %d shown)...", calcount, nc);
        i = configured_calendar();
        snprintf(def, sizeof def, "Default: %.180s...", !*preferred_calendar ? "Automatic" : i >= 0 ? cals[i].name : "Unavailable");
        items[0] = visibility;
        items[1] = "Calendar colour...";
        items[2] = def;
        items[3] = "Use automatic default";
        items[4] = "Close";
        k = choose("Manage calendars", items, 5, current);
        if (k < 0 || k == 4) return;
        current = k;
        if (k == 0) filter();
        else if (k == 1) calendarchoosecolour();
        else {
            const char *value = "";
            if (k == 2) {
                i = choose_calendar("Default calendar (writable only)", default_calendar());
                if (i < 0) continue;
                if (!cals[i].writable) { strcpy(msg, "Read-only calendar cannot be the default."); continue; }
                value = cals[i].path;
            }
            if (preference_save("default_calendar", value)) {
                snprintf(preferred_calendar, sizeof preferred_calendar, "%s", value);
                strcpy(msg, "Default calendar saved.");
            } else strcpy(msg, "Cannot save default calendar preference.");
        }
    }
}
