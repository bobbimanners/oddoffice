/* A deliberately conservative RRULE form. Rules outside the representable
 * subset remain byte-for-byte custom rules until explicitly replaced. */
enum {
    RP_FREQ,
    RP_INTERVAL,
    RP_DAYS,
    RP_MONTH,
    RP_END,
    RP_NUMBER,
    RP_UNTIL,
    RP_RAW,
    RP_SOURCE,
    RP_SAVE,
    RP_CANCEL,
    RP_COUNT
};
typedef struct {
    int freq, interval, days, pattern, end, count, wkst;
    char until[32], raw[1024];
} RepeatForm;
static const char *freqs[] = { "Does not repeat", "Daily", "Weekly", "Monthly", "Yearly", "Custom RRULE" };
static const char *rfreq[] = { "", "DAILY", "WEEKLY", "MONTHLY", "YEARLY" };
static const char *daycode[] = { "MO", "TU", "WE", "TH", "FR", "SA", "SU" };
static const char *endnames[] = { "Never", "After a number of occurrences", "On a date" };
static const char *patterns[] = { "Same day of month", "Same ordinal weekday", "Last weekday" };
static const char *rfields[] = {
    "Frequency",
    "Every",
    "Weekdays",
    "Monthly by",
    "Ends",
    "Occurrences",
    "End date",
    "Advanced rule",
    "iCalendar data",
    "Save",
    "Cancel"
};

static int goodint(const char *v, int max)
{
    char *p;
    long n;
    if (!*v)
        return 0;
    errno = 0;
    n = strtol(v, &p, 10);
    return errno || *p || n < 1 || n > max ? 0 : (int) n;
}

static void repeat_parse(RepeatForm *f, const char *rule, Date start)
{
    char tmp[1024], *p, *q, *eq, *d, *end;
    int n, i, bad = 0, sawdays = 0, ord = 0, yy, mm, dd;
    Date u;
    memset(f, 0, sizeof *f);
    f->interval = 1;
    f->wkst = -1;
    f->count = 10;
    f->days = 1 << weekday(start.day);
    daystr(start.day, f->until);
    snprintf(f->raw, sizeof f->raw, "%s", rule);
    if (!*rule)
        return;
    strcpy(tmp, rule);
    p = tmp;
    while (p && *p) {
        q = strchr(p, ';');
        if (q)
            *q++ = 0;
        eq = strchr(p, '=');
        if (!eq) {
            bad = 1;
            break;
        }
        *eq++ = 0;
        if (!strcmp(p, "FREQ")) {
            for (i = 1; i < 5; i++)
                if (!strcmp(eq, rfreq[i]))
                    break;
            if (i == 5)
                bad = 1;
            else
                f->freq = i;
        } else if (!strcmp(p, "INTERVAL")) {
            n = goodint(eq, 9999);
            if (n)
                f->interval = n;
            else
                bad = 1;
        } else if (!strcmp(p, "COUNT")) {
            n = goodint(eq, 999999);
            if (n) {
                f->end = 1;
                f->count = n;
            } else
                bad = 1;
        } else if (!strcmp(p, "UNTIL")) {
            u = dateparse(eq, 0, "");
            if (u.kind < 0)
                bad = 1;
            else {
                if (u.kind != 3 && u.kind == 1 && start.kind == 2)
                    u = date_in_zone(epoch(u), start);
                f->end = 2;
                daystr(u.day, f->until);
                /* Preserve precise time-of-day UNTIL via custom mode. */
                if (u.kind != 3 && u.sec != 86399)
                    bad = 1;
            }
        } else if (!strcmp(p, "WKST")) {
            for (i = 0; i < 7; i++) if (!strcmp(eq, daycode[i])) break;
            if (i == 7) bad = 1; else f->wkst = i;
        } else if (!strcmp(p, "BYDAY")) {
            sawdays = 1;
            f->days = 0;
            d = eq;
            while (d && *d) {
                end = strchr(d, ',');
                if (end)
                    *end++ = 0;
                for (i = 0; i < 7; i++)
                    if (!strcmp(d, daycode[i]))
                        break;
                if (i == 7) {
                    int len = (int) strlen(d);
                    if (len >= 3 && len <= 4) {
                        for (i = 0; i < 7; i++)
                            if (!strcmp(d + len - 2, daycode[i]))
                                break;
                        if (i < 7) {
                            char c = d[len - 2];
                            d[len - 2] = 0;
                            ord = atoi(d);
                            d[len - 2] = c;
                            ymd(start.day, &yy, &mm, &dd);
                            if (i == weekday(start.day) && (ord == -1 || ord == (dd - 1) / 7 + 1) && !end) {
                                f->pattern = ord == -1 ? 2 : 1;
                                f->days = 1 << i;
                                break;
                            }
                        }
                    }
                    bad = 1;
                    break;
                }
                f->days |= 1 << i;
                d = end;
            }
        } else
            bad = 1;
        p = q;
    }
    if (!f->freq || bad || (sawdays && f->freq != 2 && !(f->freq == 3 && f->pattern)) || (ord && f->freq != 3))
        f->freq = 5;
}

/* Summarise only rules the guided editor can represent faithfully. */
static void repeat_summary(const char *rule, Date start, char *out, size_t cap)
{
    RepeatForm f;
    static const char *units[] = { "", "day", "week", "month", "year" };
    static const char *days[] = { "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun" };
    char b[256];
    int i, first = 1;
    repeat_parse(&f, rule, start);
    if (f.freq == 5) { snprintf(out, cap, "Custom recurrence (Enter to edit)"); return; }
    if (!f.freq) { snprintf(out, cap, "Does not repeat"); return; }
    if (f.interval == 1) snprintf(b, sizeof b, "Every %s", units[f.freq]);
    else snprintf(b, sizeof b, "Every %d %ss", f.interval, units[f.freq]);
    if (f.freq == 2) {
        for (i = 0; i < 7; i++) if (f.days & (1 << i)) {
            strcat(b, first ? " on " : ", "); strcat(b, days[i]); first = 0;
        }
    } else if (f.freq == 3 && f.pattern) {
        strcat(b, f.pattern == 2 ? " (last weekday)" : " (ordinal weekday)");
    }
    if (f.end == 1) snprintf(b + strlen(b), sizeof b - strlen(b), "; %d occurrences", f.count);
    else if (f.end == 2) snprintf(b + strlen(b), sizeof b - strlen(b), "; until %s", f.until);
    snprintf(out, cap, "%s", b);
}

static int repeat_build(RepeatForm *f, Date a, char *dest)
{
    char b[256], tmp[80];
    int i, first = 1, y, m, d;
    Date u;
    if (f->freq == 5) {
        if (!validrule(f->raw))
            return 0;
        strcpy(dest, f->raw);
        return 1;
    }
    if (!f->freq) {
        dest[0] = 0;
        return 1;
    }
    sprintf(dest, "FREQ=%s", rfreq[f->freq]);
    if (f->interval > 1) {
        sprintf(b, ";INTERVAL=%d", f->interval);
        strcat(dest, b);
    }
    if (f->freq == 2) {
        if (!f->days)
            return 0;
        strcat(dest, ";BYDAY=");
        for (i = 0; i < 7; i++)
            if (f->days & (1 << i)) {
                if (!first)
                    strcat(dest, ",");
                strcat(dest, daycode[i]);
                first = 0;
            }
    } else if (f->freq == 3 && f->pattern) {
        ymd(a.day, &y, &m, &d);
        sprintf(b, ";BYDAY=%d%s", f->pattern == 2 ? -1 : (d - 1) / 7 + 1, daycode[weekday(a.day)]);
        strcat(dest, b);
    }
    if (f->wkst >= 0) {
        sprintf(b, ";WKST=%s", daycode[f->wkst]);
        strcat(dest, b);
    }
    if (f->end == 1) {
        sprintf(b, ";COUNT=%d", f->count);
        strcat(dest, b);
    } else if (f->end == 2) {
        u = parsedate(f->until, a);
        if (u.kind != 3 || u.day < a.day)
            return 0;
        if (a.kind != 3) {
            u.kind = a.kind;
            u.sec = 86399;
            strcpy(u.zone, a.zone);
            u.tzref = a.tzref;
            if (u.kind == 1 || u.kind == 2) {
                long t = epoch(u);
                u.kind = 1;
                u.day = t / 86400L;
                u.sec = (int)(t % 86400L);
                if (u.sec < 0) {
                    u.sec += 86400;
                    u.day--;
                }
            }
        }
        datestr(u, tmp);
        strcat(dest, ";UNTIL=");
        strcat(dest, tmp);
    }
    return validrule(dest);
}

static void weekdays_picker(RepeatForm *f)
{
    int y, x, w, h, k, i, s = 0, top = 0, room, days = f->days;
    char b[80];
    while (!stopflag) {
        box(&y, &x, &w, &h, "Repeat on weekdays", 48, 13);
        room = h - 3;
        if (room < 1)
            return;
        if (s < top)
            top = s;
        if (s >= top + room)
            top = s - room + 1;
        for (i = top; i < 8 && i < top + room; i++) {
            if (i == 7)
                strcpy(b, "[ Accept weekdays ]");
            else
                sprintf(b, "[%c] %s", days & (1 << i) ? 'x' : ' ', weekdays[i]);
            put(y + 1 + i - top, x + 2, w - 4, i == s ? C_SELECT : C_NORMAL, b);
        }
        put(y + h - 2, x + 2, w - 4, C_BAR, "Space toggle | Ctrl-S accept | Esc");
        k = key();
        if (k == 27)
            return;
        if (k == 19) {
            f->days = days;
            return;
        }
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && mx >= x && mx < x + w && my >= y + 1 && my < y + 1 + room && my - y - 1 + top < 8) {
                s = my - y - 1 + top;
                k = 13;
            }
        }
        if (k == UP)
            s = (s + 7) % 8;
        else if (k == DOWN || k == 9)
            s = (s + 1) % 8;
        else if (k == 13 || k == 10 || k == ' ') {
            if (s == 7) {
                f->days = days;
                return;
            }
            days ^= 1 << s;
        }
    }
}

static int recurrence_details_ex(const Event *e, const char *rule, Date rid, int manage)
{
    Buf b = { 0, 0, 0 };
    char d[64];
    int y, x, w, h, k = 27, off = 0, p, i;
    str(&b, "Proposed RRULE: ");
    str(&b, *rule ? rule : "(none)");
    str(&b, "\n");
    if (e) {
        int m = event_master((int)(e - events));
        const Event *master = m >= 0 ? &events[m] : e;
        str(&b, "Stored RRULE: ");
        str(&b, master->rule);
        str(&b, "\nEXDATE: ");
        str(&b, master->ex ? master->ex : "(none)");
        str(&b, "\nRDATE: ");
        str(&b, master->rd ? master->rd : "(none)");
        datestr(master->start, d);
        str(&b, "\nDTSTART: ");
        str(&b, d);
        if (master->start.kind == 2) {
            str(&b, " TZID=");
            str(&b, master->start.zone);
        }
        datestr(rid, d);
        str(&b, "\nSelected original slot: ");
        str(&b, d);
        if (rid.kind == 2) {
            str(&b, " TZID=");
            str(&b, rid.zone);
        }
        str(&b, "\nDetached RECURRENCE-ID values:");
        for (i = 0; i < ne; i++)
            if (events[i].file == master->file && events[i].rid.kind >= 0) {
                datestr(events[i].rid, d);
                str(&b, "\n");
                str(&b, d);
                if (events[i].cancelled)
                    str(&b, " (cancelled)");
            }
    }
    while (!stopflag) {
        box(&y, &x, &w, &h, "iCalendar recurrence relation", 76, 23);
        titlepaint(b.s, y + 1, x + 2, w - 4, h - 3, off, C_NORMAL, 0, -1);
        put(y + h - 2, x + 2, w - 4, C_BAR, manage ? "Up/Down scroll | E manage exceptions | Esc close" : "Up/Down scroll | Esc back");
        k = key();
        if (k == UP && off > 0)
            off--;
        else if (k == DOWN) {
            p = 0;
            for (i = 0; i < off + h - 3 && b.s[p]; i++)
                p = titlenext(b.s, titleend(b.s, p, w - 4));
            if (b.s[p])
                off++;
        } else if (k != RESIZE && k != UP)
            break;
    }
    free(b.s);
    return manage && (k == 'e' || k == 'E');
}

static void recurrence_details(const Event *e, const char *rule, Date rid)
{
    (void) recurrence_details_ex(e, rule, rid, 0);
}

static int repeatpicker(char *rule, Date a, const Event *source, Date rid)
{
    RepeatForm f, initial;
    int y, x, w, h, room, field = 0, top = 0, k, i, n;
    char line[1200], value[80], candidate[1024], previous[1024] = "", notice[128] = "";
    int total = 0, preview = 0, valid, previous_valid = -1;
    Date last;
    const char *v;
    repeat_parse(&f, rule, a);
    initial = f;
    while (!stopflag) {
        valid = repeat_build(&f, a, candidate);
        if (previous_valid != valid || (valid && strcmp(previous, candidate))) {
            preview = valid ? recurrence_preview(a, candidate, &total, &last) : 0;
            if (valid) strcpy(previous, candidate);
            previous_valid = valid;
        }
        box(&y, &x, &w, &h, "Repeat event", 66, 18);
        room = h - 4;
        if (room < 1 || w < 20)
            return 0;
        if (field < top)
            top = field;
        if (field >= top + room)
            top = field - room + 1;
        for (i = top; i < RP_COUNT && i < top + room; i++) {
            line[0] = 0;
            v = line;
            switch (i) {
            case RP_FREQ:
                v = freqs[f.freq];
                break;
            case RP_INTERVAL:
                sprintf(line, "%d %s", f.interval, f.freq == 1 ? "day(s)" : f.freq == 2 ? "week(s)" : f.freq == 3
                    ? "month(s)" : f.freq == 4 ? "year(s)" : "");
                break;
            case RP_DAYS:
                for (n = 0; n < 7; n++)
                    if (f.days & (1 << n)) {
                        if (*line)
                            strcat(line, " ");
                        strcat(line, daycode[n]);
                    }
                if (!*line)
                    strcpy(line, "(none)");
                break;
            case RP_MONTH:
                v = patterns[f.pattern];
                break;
            case RP_END:
                v = endnames[f.end];
                break;
            case RP_NUMBER:
                if (f.freq > 0 && f.freq < 5 && f.end == 1)
                    sprintf(line, "%d (editable)", f.count);
                else if (preview == 1)
                    sprintf(line, "%d (calculated)", total);
                else
                    v = !f.freq ? "(not repeating)" : preview < 0 ? "(beyond preview range)" : "(no end)";
                break;
            case RP_UNTIL:
                if (f.freq > 0 && f.freq < 5 && f.end == 2)
                    snprintf(line, sizeof line, "%s (editable)", f.until);
                else if (preview == 1) {
                    daystr(last.day, value);
                    snprintf(line, sizeof line, "%s (last occurrence)", value);
                } else
                    v = !f.freq ? "(not repeating)" : preview < 0 ? "(beyond preview range)" : "(no end)";
                break;
            case RP_RAW:
                v = repeat_build(&f, a, candidate) ? (*candidate ? candidate : "(none)") : "(invalid)";
                break;
            case RP_SOURCE:
                v = "[ Inspect recurrence relation ]";
                break;
            case RP_SAVE:
                v = "[ Save recurrence ]";
                break;
            case RP_CANCEL:
                v = "[ Cancel ]";
                break;
            }
            if (i == RP_DAYS && f.freq != 2)
                v = "(weekly only)";
            if (i == RP_MONTH && f.freq != 3)
                v = "(monthly only)";
            put(y + 1 + i - top, x + 2, 14, C_ACCENT, rfields[i]);
            put(y + 1 + i - top, x + 17, w - 19, i == field ? C_SELECT : C_NORMAL, v);
        }
        put(y + h - 3, x + 2, w - 4, C_DIM, *notice ? notice : "Edit count or end date; the other is calculated.");
        put(y + h - 2, x + 2, w - 4, C_BAR, "Enter change | Ctrl-S save | Esc cancel");
        k = key();
        notice[0] = 0;
        if (k == MOUSE) {
            if (wheel())
                k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && mx >= x && mx < x + w && my >= y + 1 && my < y + 1 + room && my - y - 1 + top < RP_COUNT) {
                field = my - y - 1 + top;
                k = 13;
            }
        }
        if (k == 27 || ((k == 13 || k == 10) && field == RP_CANCEL))
            return 0;
        if (k == 19 || ((k == 13 || k == 10) && field == RP_SAVE)) {
            if (!memcmp(&f, &initial, sizeof f))
                return 1;
            if (repeat_build(&f, a, candidate)) {
                strcpy(rule, candidate);
                return 1;
            }
            strcpy(notice, "Invalid recurrence or end date.");
            continue;
        }
        if (k == UP || k == BTAB) {
            field = (field + RP_COUNT - 1) % RP_COUNT;
            continue;
        }
        if (k == DOWN || k == 9) {
            field = (field + 1) % RP_COUNT;
            continue;
        }
        if (k != 13 && k != 10 && k != ' ')
            continue;
        switch (field) {
        case RP_FREQ:
            n = choose("Frequency", freqs, 6, f.freq);
            if (n == 5 && f.freq != 5) {
                if (repeat_build(&f, a, candidate) && *candidate)
                    strcpy(f.raw, candidate);
                if (prompt("Advanced recurrence", "Complete RRULE without prefix", f.raw, sizeof f.raw))
                    f.freq = 5;
            } else if (n >= 0) {
                if (f.freq != 5 || n == 5 || confirm("Replace custom RRULE with a guided recurrence? Advanced properties may be lost."))
                    f.freq = n;
            }
            break;
        case RP_INTERVAL:
            if (f.freq > 0 && f.freq < 5) {
                sprintf(value, "%d", f.interval);
                if (prompt("Interval", "Repeat every N units", value, sizeof value) && (n = goodint(value, 9999)) > 0)
                    f.interval = n;
            }
            break;
        case RP_DAYS:
            if (f.freq == 2)
                weekdays_picker(&f);
            break;
        case RP_MONTH:
            if (f.freq == 3) {
                n = choose("Monthly pattern", patterns, 3, f.pattern);
                if (n >= 0)
                    f.pattern = n;
            }
            break;
        case RP_END:
            if (f.freq > 0 && f.freq < 5) {
                n = choose("End condition", endnames, 3, f.end);
                if (n >= 0) {
                    if (preview == 1 && n == 1 && f.end != 1) f.count = total;
                    if (preview == 1 && n == 2 && f.end != 2) daystr(last.day, f.until);
                    f.end = n;
                }
            }
            break;
        case RP_NUMBER:
            if (f.freq > 0 && f.freq < 5) {
                sprintf(value, "%d", f.end != 1 && preview == 1 ? total : f.count);
                if (prompt("Occurrence count", "Total occurrences", value, sizeof value) &&
                    (n = goodint(value, 999999)) > 0) { f.count = n; f.end = 1; }
            } else strcpy(notice, "Choose a guided frequency to edit the occurrence count.");
            break;
        case RP_UNTIL:
            if (f.freq > 0 && f.freq < 5) {
                if (f.end != 2 && preview == 1) daystr(last.day, value);
                else strcpy(value, f.until);
                if (date_prompt("Until date", "Last date (inclusive YYYY-MM-DD)", value, sizeof value, a, 0)) {
                    Date until = parsedate(value, a);
                    if (until.kind == 3 && until.day >= a.day) {
                        daystr(until.day, f.until); f.end = 2;
                    } else strcpy(notice, "Choose a date on or after the start date.");
                }
            } else strcpy(notice, "Choose a guided frequency to edit the end date.");
            break;
        case RP_SOURCE:
            if (!repeat_build(&f, a, candidate))
                strcpy(candidate, rule);
            recurrence_details(source, candidate, rid);
            break;
        case RP_RAW:
            if (f.freq != 5 && repeat_build(&f, a, candidate))
                strcpy(f.raw, candidate);
            if (prompt("Advanced recurrence", "Complete RRULE without prefix", f.raw, sizeof f.raw))
                f.freq = 5;
            break;
        }
    }
    return 0;
}
