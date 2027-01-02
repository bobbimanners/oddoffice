/* Stable UID-based scripting interface. Global options precede command. */
static int eventid(const char *uid, int ci)
{
    int i, n = 0, j = -1;
    for (i = 0; i < ne; i++)
        if (!strcmp(events[i].uid, uid) && events[i].rid.kind < 0 && (ci < 0 || ci == files[events[i].file].calendar)) {
            n++;
            j = i;
        }
    return n == 1 ? j : -1;
}

static void tsv(const char *s)
{
    while (*s) {
        unsigned char c = (unsigned char) *s++;
        if (c == '\t')
            fputs("\\t", stdout);
        else if (c == '\n')
            fputs("\\n", stdout);
        else if (c == '\\')
            fputs("\\\\", stdout);
        else if (c < 32 || c == 127)
            putchar('?');
        else
            putchar(c);
    }
}

static void cli_date(Date d)
{
    char text[80], ds[24];
    daystr(d.day, ds);
    if (d.kind == 3)
        printf("%s", ds);
    else {
        sprintf(text, "%sT%02d:%02d:%02d%s", ds, d.sec / 3600, d.sec / 60 % 60, d.sec % 60, d.kind == 1 ? "Z" : "");
        fputs(text, stdout);
    }
}

static const char *zoneof(const Date *d)
{
    return d->kind == 1 ? "UTC" : d->kind == 2 ? d->zone : d->kind == 3 ? "DATE" : "floating";
}

static int zonebase(Date *d, const char *name)
{
    char id[128];
    if (!name)
        return 1;
    if (!zones_resolve(name, id))
        return 0;
    d->kind = !strcmp(id, "UTC") ? 1 : !strcmp(id, "floating") ? 0 : 2;
    strcpy(d->zone, id);
    d->tzref = 0;
    return 1;
}

static int cli_error(const char *s)
{
    fprintf(stderr, "oddcal: %s\n", s);
    return 2;
}

/* Compose a new appointment in the existing editor without running the
 * calendar main loop. Only a successful local save returns zero. */
static int cli_compose(int ci, const char *title, const char *notes,
                       const char *location)
{
    Event draft;
    int saved_event;
    if (!cals[ci].writable)
        return cli_error("Calendar is read-only");
    if (!isatty(0) || !isatty(1))
        return cli_error("Interactive new requires a terminal (or supply --start)");
    memset(&draft, 0, sizeof draft);
    draft.title = (char *)title;
    draft.notes = (char *)(notes ? notes : "");
    draft.location = (char *)(location ? location : "");
    draft.rule = draft.attendees = draft.reminders = draft.transp = draft.visibility = "";
    draft.start.day = focus;
    draft.start.sec = 9 * 3600;
    draft.start.kind = *localzone ? 2 : 0;
    strcpy(draft.start.zone, localzone);
    draft.finish = addminutes(draft.start, default_minutes);
    if (!enterraw())
        return cli_error("Cannot initialise terminal");
    size();
    compose_only = 1;
    draft_calendar = ci;
    saved_event = edit_mode_ex(-1, &draft, 0, -1, 0, 1);
    draft_calendar = -1;
    compose_only = 0;
    restore();
    if (saved_event) {
        tsv(saved_uid);
        putchar('\n');
        return 0;
    }
    return 1;
}

static int cli(int argc, char **argv, int ix)
{
    const char *cmd = argv[ix++], *uid = NULL, *calendar = NULL, *title = NULL, *location = NULL, *notes = NULL,
        *rule = NULL, *start = NULL, *end = NULL, *tz = NULL, *etz = NULL, *tr = NULL, *cl = NULL, *query = NULL, *titlequery = NULL,
        *notesquery = NULL, *locationquery = NULL, *through = NULL, *occurrence = NULL, *destination = NULL, *attendees = NULL,
        *reminders = NULL;
    int i, ci = -1, ei = -1, days = 30, move = 0, scope = SCOPE_ALL, explicit_scope = 0, instance;
    Date a, b, old, initial, rid;
    EventChange change;
    char tailrule[1024];
    Event *e = NULL;
    if (!strcmp(cmd, "history")) {
        int n, k;
        char **items = journal_history(&n);
        if (ix < argc) {
            k = atoi(argv[ix]) - 1;
            if (k < 0 || k >= n) {
                for (i = 0; i < n; i++)
                    free(items[i]);
                free(items);
                return cli_error("History entry not found");
            }
            {
                char *detail = journal_detail(k);
                puts(detail);
                free(detail);
            }
        } else
            for (i = 0; i < n; i++)
                printf("%d\t%s\n", i + 1, items[i]);
        for (i = 0; i < n; i++)
            free(items[i]);
        free(items);
        return 0;
    }
    if (!strcmp(cmd, "undo")) {
        if (readonly)
            return cli_error("Read-only mode");
        if (!journal_undo())
            return cli_error(error);
        puts("Undone");
        return 0;
    }
    if (!strcmp(cmd, "zones")) {
        const char *q = ix < argc ? argv[ix] : "";
        char s[1024];
        zones_init();
        for (i = 0; i < nzones; i++)
            if (zones_match(i, q)) {
                zones_label(i, today(), s, sizeof s);
                printf("%s\t%s\n", zones[i].id, s);
            }
        return 0;
    }
    if (!strcmp(cmd, "edit") || !strcmp(cmd, "delete") || !strcmp(cmd, "show") || !strcmp(cmd, "restore") || !strcmp(cmd,
        "rdate-add") || !strcmp(cmd, "rdate-remove")) {
        if (ix >= argc)
            return cli_error("UID required");
        uid = argv[ix++];
    }
    for (i = ix; i < argc; i++) {
        const char *opt = argv[i], *val;
        if (i + 1 >= argc)
            return cli_error("Option needs a value");
        val = argv[++i];
        if (!strcmp(opt, "--calendar"))
            calendar = val;
        else if (!strcmp(opt, "--occurrence"))
            occurrence = val;
        else if (!strcmp(opt, "--move-to"))
            destination = val;
        else if (!strcmp(opt, "--attendees"))
            attendees = val;
        else if (!strcmp(opt, "--reminders"))
            reminders = val;
        else if (!strcmp(opt, "--scope")) {
            explicit_scope = 1;
            if (!strcmp(val, "one"))
                scope = SCOPE_ONE;
            else if (!strcmp(val, "following"))
                scope = SCOPE_FOLLOWING;
            else if (!strcmp(val, "all"))
                scope = SCOPE_ALL;
            else
                return cli_error("scope: one, following or all");
        } else if (!strcmp(opt, "--title"))
            title = val;
        else if (!strcmp(opt, "--location"))
            location = val;
        else if (!strcmp(opt, "--notes") || !strcmp(opt, "--description"))
            notes = val;
        else if (!strcmp(opt, "--rrule"))
            rule = val;
        else if (!strcmp(opt, "--start"))
            start = val;
        else if (!strcmp(opt, "--end"))
            end = val;
        else if (!strcmp(opt, "--tz"))
            tz = val;
        else if (!strcmp(opt, "--end-tz"))
            etz = val;
        else if (!strcmp(opt, "--query"))
            query = val;
        else if (!strcmp(opt, "--title-query"))
            titlequery = val;
        else if (!strcmp(opt, "--description-query") || !strcmp(opt, "--notes-query"))
            notesquery = val;
        else if (!strcmp(opt, "--location-query"))
            locationquery = val;
        else if (!strcmp(opt, "--through"))
            through = val;
        else if (!strcmp(opt, "--days")) {
            days = atoi(val);
            if (days < 1 || days > 3660)
                return cli_error("Days must be 1..3660");
        } else if (!strcmp(opt, "--from")) {
            a = parsedate(val, today());
            if (a.kind != 3)
                return cli_error("Invalid --from date");
            focus = a.day;
        } else if (!strcmp(opt, "--availability")) {
            if (!strcmp(val, "busy"))
                tr = "OPAQUE";
            else if (!strcmp(val, "free"))
                tr = "TRANSPARENT";
            else
                return cli_error("availability: busy or free");
        } else if (!strcmp(opt, "--visibility")) {
            if (!strcmp(val, "default"))
                cl = "";
            else if (!strcmp(val, "private"))
                cl = "PRIVATE";
            else if (!strcmp(val, "public"))
                cl = "PUBLIC";
            else if (!strcmp(val, "confidential"))
                cl = "CONFIDENTIAL";
            else
                return cli_error("visibility: default/public/private/confidential");
        } else
            return cli_error("Unknown command option");
    }
    if (strcmp(cmd, "list") && (query || titlequery || notesquery || locationquery || through))
        return cli_error("Search options require list");
    if (!strcmp(cmd, "delete") && (title || location || notes || rule || start || end || tz || etz || tr || cl
        || destination || attendees || reminders))
        return cli_error("delete accepts UID, --calendar, --scope and --occurrence");
    if (calendar) {
        ci = calid(calendar);
        if (ci < 0)
            return cli_error("Calendar not found or ambiguous");
    }
    if (!strcmp(cmd, "calendars")) {
        for (i = 0; i < nc; i++) {
            tsv(cals[i].name);
            putchar('\t');
            tsv(cals[i].path);
            putchar('\n');
        }
        return 0;
    }
    if (!strcmp(cmd, "list")) {
        if (through) {
            a = parsedate(through, today());
            if (a.kind != 3 || a.day < focus || a.day - focus >= 3660)
                return cli_error("Invalid --through or range exceeds 3660 days");
            days = (int)(a.day - focus + 1);
        }
        puts("uid\tcalendar\tlocal_start\tlocal_end\ttitle\tlocation");
        expand(focus, focus + days);
        for (i = 0; i < no; i++) {
            Occ *o = &occ[i];
            e = &events[o->event];
            if (ci >= 0 && ci != files[e->file].calendar)
                continue;
            if (!query_all(query, e->title, e->location, e->notes) || !query_all(titlequery, e->title, NULL,
                NULL) || !query_all(notesquery, e->notes, NULL, NULL) || !query_all(locationquery, e->location, NULL,
                NULL))
                continue;
            tsv(e->uid);
            putchar('\t');
            tsv(cals[files[e->file].calendar].name);
            putchar('\t');
            a = o->original;
            if (a.kind != 3)
                a = localdate(o->when);
            cli_date(a);
            putchar('\t');
            if (a.kind == 3) {
                a.day += e->duration / 86400L;
                if (e->duration == 0)
                    a.day++;
            } else
                a = localdate(o->when + e->duration);
            cli_date(a);
            putchar('\t');
            tsv(e->title);
            putchar('\t');
            tsv(e->location);
            putchar('\n');
        }
        return 0;
    }
    if (uid) {
        ei = eventid(uid, ci);
        if (ei < 0)
            return cli_error("UID not found or ambiguous; specify --calendar");
        e = &events[ei];
        ci = files[e->file].calendar;
    }
    memset(&rid, 0, sizeof rid);
    if (occurrence) {
        if (!e)
            return cli_error("--occurrence requires UID");
        rid = parsedate(occurrence, e->start);
        if (rid.kind == 3 && e->start.kind != 3) {
            rid.kind = e->start.kind;
            rid.sec = e->start.sec;
            strcpy(rid.zone, e->start.zone);
        }
        if (rid.kind < 0)
            return cli_error("Invalid occurrence date");
        if (rid.kind == 2 && !strcmp(rid.zone, e->start.zone))
            rid.tzref = e->start.tzref;
        if (!explicit_scope)
            scope = SCOPE_ONE;
    }
    if (scope != SCOPE_ALL && !occurrence)
        return cli_error("--scope requires --occurrence ORIGINAL-DATE/TIME");
    if (scope == SCOPE_ONE && e) {
        instance = event_instance(ei, rid);
        if (instance >= 0) {
            ei = instance;
            e = &events[ei];
        }
    }
    if (!strcmp(cmd, "restore") || !strcmp(cmd, "rdate-add") || !strcmp(cmd, "rdate-remove")) {
        if (readonly || !occurrence)
            return cli_error("Exception management requires writable calendar and --occurrence");
        if (!(!strcmp(cmd, "restore") ? recurrence_restore(ei, rid) : recurrence_rdate(ei, rid, !strcmp(cmd,
            "rdate-add"))))
            return cli_error(error);
        puts(uid);
        return 0;
    }
    if (destination) {
        if (strcmp(cmd, "edit"))
            return cli_error("--move-to requires edit");
        ci = calid(destination);
        if (ci < 0)
            return cli_error("Destination not found or ambiguous");
    }
    if (!strcmp(cmd, "show")) {
        printf("uid\t");
        tsv(e->uid);
        printf("\ncalendar\t");
        tsv(cals[ci].name);
        printf("\ntitle\t");
        tsv(e->title);
        printf("\nstart\t");
        cli_date(e->start);
        printf("\nstart_zone\t%s\nend\t", zoneof(&e->start));
        cli_date(e->finish);
        printf("\nend_zone\t%s\nduration_seconds\t%ld\nlocation\t", zoneof(&e->finish), e->duration);
        tsv(e->location);
        printf("\nnotes\t");
        tsv(e->notes);
        printf("\nrrule\t");
        tsv(e->rule);
        printf("\navailability\t");
        tsv(e->transp);
        printf("\nvisibility\t");
        tsv(e->visibility);
        printf("\nattendees\t");
        tsv(e->attendees);
        printf("\nreminders\t");
        tsv(e->reminders);
        printf("\nother_alarms\t%d\nexdate\t", e->other_alarms);
        tsv(e->ex ? e->ex : "");
        printf("\nrdate\t");
        tsv(e->rd ? e->rd : "");
        if (e->rid.kind >= 0) {
            printf("\nrecurrence_id\t");
            cli_date(e->rid);
        }
        putchar('\n');
        return 0;
    }
    if (readonly)
        return cli_error("Read-only mode");
    if (!strcmp(cmd, "delete")) {
        if (!remove_scoped(ei, scope, rid))
            return cli_error(error);
        tsv(uid);
        putchar('\n');
        return 0;
    }
    if (strcmp(cmd, "new") && strcmp(cmd, "edit"))
        return cli_error("Unknown command");
    if (e) {
        a = e->start;
        b = e->finish;
        if (scope == SCOPE_ONE) {
            if (rule && *rule)
                return cli_error("One occurrence cannot have an RRULE");
            rule = "";
            if (e->rid.kind < 0) {
                a = rid;
                b = occurrence_end(e, rid);
            }
        }
        if (scope == SCOPE_FOLLOWING) {
            a = rid;
            b = occurrence_end(e, rid);
            if (!split_tail_rule(ei, rid, tailrule, sizeof tailrule))
                return cli_error(error);
            if (!rule)
                rule = tailrule;
        }
        old = a;
    } else {
        if (!title || !*title)
            return cli_error("new requires --title");
        if (ci < 0 && *preferred_calendar) {
            ci = configured_calendar();
            if (ci < 0)
                return cli_error("Default calendar missing, ambiguous or read-only; specify --calendar");
        }
        if (ci < 0)
            ci = calid(NULL);
        if (ci < 0)
            return cli_error("Specify --calendar (multiple calendars)");
        if (!start) {
            if (end || tz || etz || rule || tr || cl || attendees || reminders ||
                destination || occurrence || explicit_scope)
                return cli_error("Interactive new accepts --title, --calendar, --notes and --location");
            return cli_compose(ci, title, notes, location);
        }
        memset(&a, 0, sizeof a);
        a.kind = *localzone ? 2 : 0;
        strcpy(a.zone, localzone);
        a.day = focus;
        b = a;
        old = a;
    }
    if (tz) {
        if (!zonebase(&a, tz) || !zonebase(&b, tz))
            return cli_error("Unknown/ambiguous --tz; try oddcal zones QUERY");
    }
    if (etz && !zonebase(&b, etz))
        return cli_error("Unknown/ambiguous --end-tz");
    initial = a;
    if (start)
        a = parsedate(start, initial);
    if (a.kind < 0)
        return cli_error("Invalid --start: use ISO date/time or relative date (e.g. tomorrow 09:00)");
    if (!e && !etz) {
        b.kind = a.kind;
        strcpy(b.zone, a.zone);
    }
    if (end && *end) {
        b.day = a.day;
        b = parsedate(end, b);
    } else if (end || !e || ((start || tz) && !samewall(a, old))) {
        if (a.kind == 3) {
            b = a;
            b.day += e && !end && old.kind == 3 ? e->finish.day - old.day : 1;
        } else if (e && !end && old.kind != 3) {
            /* Shift the old end by the start's wall-clock movement when
             * the original zones match; otherwise preserve elapsed time. */
            if (samewall(old, e->start) && !strcmp(zoneof(&a), zoneof(&b)) && !strcmp(zoneof(&old), zoneof(&e->finish))) {
                long delta = (a.day - old.day) * 86400L + a.sec - old.sec;
                b.day += delta / 86400L;
                b.sec += (int)(delta % 86400L);
                while (b.sec >= 86400) {
                    b.day++;
                    b.sec -= 86400;
                }
                while (b.sec < 0) {
                    b.day--;
                    b.sec += 86400;
                }
            } else
                b = date_in_zone(epoch(a) + e->duration, b);
        } else
            b = addminutes(a, default_minutes);
        if (etz && a.kind != 3)
            move = 1;
    }
    if (move && etz) {
        char id[128];
        if (zones_resolve(etz, id))
            b = zonedate(epoch(b), id);
    }
    if (b.kind < 0)
        return cli_error("Invalid --end");
    memset(&change, 0, sizeof change);
    change.start = a;
    change.end = b;
    change.title = title ? title : e ? e->title : "";
    change.location = location ? location : e ? e->location : "";
    change.notes = notes ? notes : e ? e->notes : "";
    change.rule = rule ? rule : e ? e->rule : "";
    change.transp = tr;
    change.visibility = cl;
    change.attendees = attendees;
    change.reminders = reminders;
    if (!mutate_event(ei, ci, scope, rid, &change))
        return cli_error(error);
    tsv(saved_uid);
    putchar('\n');
    return 0;
}
