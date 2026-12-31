static int template_dir(char *path)
{
    const char *home = getenv("HOME");
    struct stat st;
    if (!home || snprintf(path, 4096, "%s/.oddcal-templates", home) >= 4096)
        return 0;
    if (mkdir(path, 0700) && errno != EEXIST)
        return 0;
    return !lstat(path, &st) && S_ISDIR(st.st_mode) && st.st_uid == getuid() && !(st.st_mode & 077);
}

static int template_name(const char *name)
{
    const unsigned char *p = (const unsigned char *) name;
    if (!*p || strlen(name) > 100 || *p == '.')
        return 0;
    for (; *p; p++)
        if (!isalnum(*p) && *p != ' ' && *p != '-' && *p != '_')
            return 0;
    return 1;
}

static void template_field(FILE *f, const char *s)
{
    fprintf(f, "%lu\n", (unsigned long) strlen(s));
    fputs(s, f);
}

static char *template_read(FILE *f)
{
    char n[64], *end, *p;
    long len;
    if (!fgets(n, sizeof n, f))
        return NULL;
    len = strtol(n, &end, 10);
    if (*end != '\n' || len < 0 || len > 65535)
        return NULL;
    p = grow(NULL, (size_t) len + 1);
    if (fread(p, 1, (size_t) len, f) != (size_t) len) {
        free(p);
        return NULL;
    }
    p[len] = 0;
    return p;
}

static void template_save(void)
{
    char name[128] = "", dir[4096], path[4096], tmp[4096], a[64], z[64];
    Event *e;
    FILE *f;
    int fd;
    struct stat st;
    if (!nlist)
        return;
    e = &events[occ[list[sel]].event];
    if (e->start.tzref || e->finish.tzref) {
        strcpy(msg, "Templates require installed timezones (not embedded definitions).");
        return;
    }
    if (!template_dir(dir)) {
        strcpy(msg, "Cannot create private template directory.");
        return;
    }
    if (!prompt("Save event as template", "Template name (letters, numbers, spaces, - and _)", name, sizeof name))
        return;
    if (!template_name(name) || snprintf(path, sizeof path, "%s/%s", dir, name) >= (int) sizeof path) {
        strcpy(msg, "Invalid template name.");
        return;
    }
    if (!lstat(path, &st) && !confirm("Replace existing template?"))
        return;
    if (snprintf(tmp, sizeof tmp, "%s/.tmp-XXXXXX", dir) >= (int) sizeof tmp)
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
    fputs("ODDCAL-TEMPLATE-2\n", f);
    datestr(e->start, a);
    datestr(e->finish, z);
    template_field(f, a);
    template_field(f, e->start.zone);
    template_field(f, z);
    template_field(f, e->finish.zone);
    template_field(f, e->title);
    template_field(f, e->location);
    template_field(f, e->notes);
    template_field(f, e->rule);
    template_field(f, e->reminders);
    template_field(f, e->transp);
    template_field(f, e->visibility);
    template_field(f, cals[files[e->file].calendar].path);
    if (!fclose(f) && !rename(tmp, path))
        strcpy(msg, "Template saved (attendees not copied).");
    else {
        unlink(tmp);
        strcpy(msg, "Cannot save template.");
    }
}

static void template_new(void)
{
    char dir[4096], path[4096], head[64], **names = NULL, *v[12];
    DIR *d;
    struct dirent *de;
    Event e;
    FILE *f;
    int n = 0, i, k, ok = 1, count = 12;
    if (!template_dir(dir) || (d = opendir(dir)) == NULL) {
        strcpy(msg, "Templates unavailable.");
        return;
    }
    while ((de = readdir(d)) != NULL)
        if (template_name(de->d_name)) {
            names = grow(names, (size_t)(n + 1) * sizeof *names);
            names[n++] = dupstr(de->d_name);
        }
    closedir(d);
    if (!n) {
        strcpy(msg, "No templates. Save one from an existing event.");
        free(names);
        return;
    }
    k = choose("New event from template", (const char **) names, n, 0);
    if (k >= 0 && snprintf(path, sizeof path, "%s/%s", dir, names[k]) < (int) sizeof path && (f = fopen(path,
        "rb")) != NULL) {
        if (!fgets(head, sizeof head, f))
            ok = 0;
        else if (!strcmp(head, "ODDCAL-TEMPLATE-1\n"))
            count = 11;
        else if (strcmp(head, "ODDCAL-TEMPLATE-2\n"))
            ok = 0;
        for (i = 0; i < 12; i++) {
            v[i] = ok && i < count ? template_read(f) : NULL;
            if (i < count && !v[i])
                ok = 0;
        }
        fclose(f);
        if (ok) {
            memset(&e, 0, sizeof e);
            e.start = dateparse(v[0], *v[1] ? 2 : 0, v[1]);
            e.finish = dateparse(v[2], *v[3] ? 2 : 0, v[3]);
            e.title = v[4];
            e.location = v[5];
            e.notes = v[6];
            e.rule = v[7];
            e.reminders = v[8];
            e.transp = v[9];
            e.visibility = v[10];
            e.attendees = "";
            e.hasend = 1;
            if (e.start.kind >= 0 && e.finish.kind >= 0) {
                draft_calendar = -1;
                if (v[11])
                    for (i = 0; i < nc; i++)
                        if (!strcmp(cals[i].path, v[11]))
                            draft_calendar = i;
                edit_mode(-1, &e, 0);
                draft_calendar = -1;
            } else
                strcpy(msg, "Invalid template date.");
        } else
            strcpy(msg, "Invalid template.");
        for (i = 0; i < 12; i++)
            free(v[i]);
    }
    for (i = 0; i < n; i++)
        free(names[i]);
    free(names);
}
