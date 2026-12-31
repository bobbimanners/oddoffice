/* Local, private write-ahead journal. File images are exact, including
 * metadata that Oddcal does not understand. No journal lives in the vdir. */
typedef struct {
    char *path, *before, *after;
} JChange;
typedef struct {
    JChange *v;
    int n;
    char label[512];
} Journal;
static Journal pending;
static size_t pending_bytes;
static char jdir[4096], jroot[4096];
static int jactive, jlock = -1, jbroken;

static void jfree(Journal *j)
{
    int i;
    for (i = 0; i < j->n; i++) {
        free(j->v[i].path);
        free(j->v[i].before);
        free(j->v[i].after);
    }
    free(j->v);
    memset(j, 0, sizeof *j);
}

static int jerror(const char *s)
{
    snprintf(error, sizeof error, "%s", s);
    return 0;
}

static int jprivate(const char *path)
{
    struct stat s;
    if (mkdir(path, 0700) && errno != EEXIST)
        return 0;
    return !lstat(path, &s) && S_ISDIR(s.st_mode) && s.st_uid == getuid() && !(s.st_mode & 077);
}

int journal_init(const char *root)
{
    const char *home = getenv("HOME");
    char base[4096];
    unsigned long h = 5381;
    const char *p;
    if (!home || !realpath(root, jroot))
        return jerror("Cannot resolve journal root.");
    for (p = jroot; *p; p++)
        h = (h * 33 + (unsigned char) *p) & 0xffffffffUL;
    if (snprintf(base, sizeof base, "%s/.oddcal-journal", home) >= (int) sizeof base || !jprivate(base))
        return jerror("Cannot create private ~/.oddcal-journal.");
    if (snprintf(jdir, sizeof jdir, "%s/%08lx", base, h) >= (int) sizeof jdir || !jprivate(jdir)) {
        jdir[0] = 0;
        return jerror("Cannot create private calendar journal.");
    }
    return 1;
}

static int jlock_acquire(void)
{
    char path[4096];
    struct flock l;
    DIR *d;
    struct dirent *e;
    if (!*jdir)
        return 1;
    if (snprintf(path, sizeof path, "%s/lock", jdir) >= (int) sizeof path)
        return 0;
    jlock = open(path, O_RDWR | O_CREAT, 0600);
    if (jlock < 0)
        return jerror("Cannot open journal lock.");
    memset(&l, 0, sizeof l);
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    if (fcntl(jlock, F_SETLK, &l)) {
        close(jlock);
        jlock = -1;
        return jerror("Another Oddcal is writing the journal.");
    }
    d = opendir(jdir);
    if (!d) {
        close(jlock);
        jlock = -1;
        return jerror("Cannot inspect journal.");
    }
    jbroken = 0;
    while ((e = readdir(d)) != NULL)
        if (strstr(e->d_name, ".pending") || strstr(e->d_name, ".undoing"))
            jbroken = 1;
    closedir(d);
    if (jbroken) {
        close(jlock);
        jlock = -1;
        return jerror("Incomplete journal transaction; inspect journal before more writes.");
    }
    return 1;
}

static void junlock(void)
{
    if (jlock >= 0) {
        close(jlock);
        jlock = -1;
    }
}

int journal_begin(const char *label)
{
    if (jactive)
        return 0;
    if (!jlock_acquire())
        return 0;
    jfree(&pending);
    pending_bytes = 0;
    snprintf(pending.label, sizeof pending.label, "%s", label);
    jactive = 1;
    return 1;
}

static int jpath_allowed(const char *path)
{
    char parent[4096], resolved[4096], *slash;
    int i;
    size_t n;
    if (strlen(path) >= sizeof parent)
        return 0;
    strcpy(parent, path);
    slash = strrchr(parent, '/');
    if (!slash)
        return 0;
    *slash = 0;
    if (!realpath(*parent ? parent : "/", resolved))
        return 0;
    n = strlen(jroot);
    if (*jroot && (strncmp(resolved, jroot, n) || (resolved[n] && resolved[n] != '/')))
        return 0;
    for (i = 0; i < nc; i++) {
        char c[4096];
        if (realpath(cals[i].path, c) && !strcmp(c, resolved))
            return cals[i].writable;
    }
    return 0;
}

static int jmatches(const char *path, const char *image)
{
    struct stat st;
    char *s;
    int ok;
    if (lstat(path, &st))
        return errno == ENOENT && !image;
    if (!image || !S_ISREG(st.st_mode))
        return 0;
    s = readfile(path);
    ok = s && !strcmp(s, image);
    free(s);
    return ok;
}

static int jstage(const char *path, const char *before, const char *after)
{
    JChange *c;
    int i;
    char parent[4096], resolved[4096], full[4096], *slash;
    {
        size_t bytes = (before ? strlen(before) : 0) + (after ? strlen(after) : 0);
        if (pending.n >= 1000 || bytes > 8UL * 1024 * 1024 - pending_bytes)
            return jerror("Transaction exceeds 1000 resources or 8 MiB of snapshots; select fewer events.");
        pending_bytes += bytes;
    }
    if (!jpath_allowed(path))
        return jerror("Calendar is read-only or path is outside the calendar root.");
    if (!jmatches(path, before))
        return jerror("File changed on disk; reload before editing.");
    strcpy(parent, path);
    slash = strrchr(parent, '/');
    *slash++ = 0;
    if (!realpath(*parent ? parent : "/", resolved) || snprintf(full, sizeof full, "%s/%s", resolved, slash) >= (int) sizeof full)
        return jerror("Invalid journal path.");
    for (i = 0; i < pending.n; i++)
        if (!strcmp(pending.v[i].path, full))
            return jerror("Duplicate resource in one transaction.");
    pending.v = grow(pending.v, (size_t)(pending.n + 1) * sizeof *pending.v);
    c = &pending.v[pending.n++];
    c->path = dupstr(full);
    c->before = before ? dupstr(before) : NULL;
    c->after = after ? dupstr(after) : NULL;
    return 1;
}

static int atomicwrite(const char *path, Buf *b, File *old)
{
    return jactive ? jstage(path, old ? old->raw : NULL, b->s) : atomicwrite_raw(path, b, old);
}

static int stage_delete(File *f)
{
    return jactive ? jstage(f->path, f->raw, NULL) : jmatches(f->path, f->raw) && !unlink(f->path);
}

static int japply(const char *path, const char *before, const char *after)
{
    File old;
    Buf b;
    int ok;
    if (!jmatches(path, before))
        return jerror("Resource changed on disk; not overwritten.");
    if (!after)
        return !unlink(path) || jerror("Cannot remove resource.");
    memset(&old, 0, sizeof old);
    old.path = (char *) path;
    old.raw = (char *) before;
    b.s = (char *) after;
    b.n = strlen(after);
    b.cap = b.n + 1;
    ok = atomicwrite_raw(path, &b, before ? &old : NULL);
    return ok;
}

static void jfield(Buf *b, const char *s)
{
    char n[64];
    if (!s) {
        str(b, "-1\n");
        return;
    }
    sprintf(n, "%lu\n", (unsigned long) strlen(s));
    str(b, n);
    str(b, s);
}

static int jrecord(Journal *j, char *path)
{
    Buf b = { 0, 0, 0 };
    char n[64];
    int i;
    struct timeval tv;
    static unsigned serial;
    unsigned long seq = 0, q;
    DIR *dir;
    struct dirent *de;
    if (!*jdir) {
        *path = 0;
        return 1;
    }
    dir = opendir(jdir);
    if (!dir)
        return jerror("Cannot inspect journal sequence.");
    while ((de = readdir(dir)) != NULL)
        if (isdigit((unsigned char) de->d_name[0])) {
            q = strtoul(de->d_name, NULL, 10);
            if (q > seq)
                seq = q;
        }
    closedir(dir);
    if (seq == ULONG_MAX)
        return jerror("Journal sequence exhausted.");
    gettimeofday(&tv, NULL);
    if (snprintf(path, 4096, "%s/%010lu-%020ld-%06ld-%08ld-%06u.pending", jdir, seq + 1, (long) tv.tv_sec, (long) tv.tv_usec,
        (long) getpid(), ++serial) >= 4096)
        return jerror("Journal path too long.");
    str(&b, "ODDCAL-JOURNAL-1\n");
    jfield(&b, jroot);
    jfield(&b, j->label);
    sprintf(n, "%d\n", j->n);
    str(&b, n);
    for (i = 0; i < j->n; i++) {
        jfield(&b, j->v[i].path);
        jfield(&b, j->v[i].before);
        jfield(&b, j->v[i].after);
    }
    i = atomicwrite_raw(path, &b, NULL);
    free(b.s);
    return i;
}

static int jrename(char *p, const char *extension)
{
    char target[4096], *dot;
    if (!*p)
        return 1;
    strcpy(target, p);
    dot = strrchr(target, '.');
    if (!dot || strlen(target) - strlen(dot) + strlen(extension) >= sizeof target)
        return 0;
    strcpy(dot, extension);
    if (rename(p, target))
        return 0;
    strcpy(p, target);
    return 1;
}

int journal_finish(int ok)
{
    char path[4096] = "", why[256];
    int i, k, rollback = 1;
    if (!jactive)
        return ok;
    if (ok && pending.n) {
        for (i = 0; i < pending.n; i++)
            if (!jmatches(pending.v[i].path, pending.v[i].before)) {
                ok = jerror("Calendar changed during operation; nothing saved.");
                break;
            }
        if (ok)
            ok = jrecord(&pending, path);
        if (ok) {
            for (i = 0; i < pending.n; i++) {
                if (calendar_progress)
                    calendar_progress();
                if (!japply(pending.v[i].path, pending.v[i].before, pending.v[i].after))
                    break;
            }
            if (i != pending.n || !jrename(path, ".done")) {
                snprintf(why, sizeof why, "%s", *error ? error : "Journal finalization failed.");
                for (k = i - 1; k >= 0; k--)
                    if (!japply(pending.v[k].path, pending.v[k].after, pending.v[k].before))
                        rollback = 0;
                if (rollback && *path)
                    unlink(path);
                ok = jerror(rollback ? why : "Rollback incomplete: pending journal retained. Stop syncing and inspect it.");
            }
        }
    }
    jactive = 0;
    jfree(&pending);
    junlock();
    return ok;
}

static char *jreadfield(FILE *f, int *ok)
{
    char buf[64], *end, *s;
    long n;
    if (!fgets(buf, sizeof buf, f)) {
        *ok = 0;
        return NULL;
    }
    n = strtol(buf, &end, 10);
    if (*end != '\n' || n < -1 || n > 16 * 1024 * 1024) {
        *ok = 0;
        return NULL;
    }
    if (n == -1)
        return NULL;
    s = grow(NULL, (size_t) n + 1);
    if (fread(s, 1, (size_t) n, f) != (size_t) n) {
        free(s);
        *ok = 0;
        return NULL;
    }
    s[n] = 0;
    if (strlen(s) != (size_t) n) {
        free(s);
        *ok = 0;
        return NULL;
    }
    return s;
}

static int jload(const char *path, Journal *j)
{
    FILE *f = fopen(path, "rb");
    char h[64], *r, *label, *end;
    int ok = 1, i;
    long n;
    memset(j, 0, sizeof *j);
    if (!f)
        return 0;
    if (!fgets(h, sizeof h, f) || strcmp(h, "ODDCAL-JOURNAL-1\n")) {
        fclose(f);
        return 0;
    }
    r = jreadfield(f, &ok);
    label = jreadfield(f, &ok);
    if (!ok || !r || strcmp(r, jroot) || !label || !fgets(h, sizeof h, f)) {
        free(r);
        free(label);
        fclose(f);
        return 0;
    }
    snprintf(j->label, sizeof j->label, "%s", label);
    free(r);
    free(label);
    n = strtol(h, &end, 10);
    if (n < 1 || n > 10000 || *end != '\n') {
        fclose(f);
        return 0;
    }
    j->v = grow(NULL, (size_t) n * sizeof *j->v);
    memset(j->v, 0, (size_t) n * sizeof *j->v);
    j->n = (int) n;
    for (i = 0; i < j->n && ok; i++) {
        j->v[i].path = jreadfield(f, &ok);
        j->v[i].before = jreadfield(f, &ok);
        j->v[i].after = jreadfield(f, &ok);
        if (!j->v[i].path)
            ok = 0;
    }
    fclose(f);
    if (!ok)
        jfree(j);
    return ok;
}

static int jcmp(const void *a, const void *b)
{
    return strcmp(*(char *const *) b, *(char *const *) a);
}

static char **jlist(int *n)
{
    DIR *d;
    struct dirent *e;
    char **v = NULL;
    const char *p;
    *n = 0;
    if (!*jdir || (d = opendir(jdir)) == NULL)
        return NULL;
    while ((e = readdir(d)) != NULL) {
        p = strrchr(e->d_name, '.');
        if (p && (!strcmp(p, ".done") || !strcmp(p, ".undone") || !strcmp(p, ".pending") || !strcmp(p,
            ".undoing"))) {
            v = grow(v, (size_t)(*n + 1) * sizeof *v);
            v[(*n)++] = dupstr(e->d_name);
        }
    }
    closedir(d);
    if (*n > 1)
        qsort(v, *n, sizeof *v, jcmp);
    return v;
}

static void jlistfree(char **v, int n)
{
    int i;
    for (i = 0; i < n; i++)
        free(v[i]);
    free(v);
}

static int jmeta(const char *path, Journal *j)
{
    FILE *f = fopen(path, "rb");
    char h[64], *r = NULL, *label = NULL, *end;
    int ok = 1;
    long n;
    memset(j, 0, sizeof *j);
    if (!f)
        return 0;
    if (!fgets(h, sizeof h, f) || strcmp(h, "ODDCAL-JOURNAL-1\n")) {
        fclose(f);
        return 0;
    }
    r = jreadfield(f, &ok);
    label = jreadfield(f, &ok);
    if (ok && r && !strcmp(r, jroot) && label && fgets(h, sizeof h, f)) {
        n = strtol(h, &end, 10);
        if (n > 0 && n <= 10000 && *end == '\n') {
            j->n = (int) n;
            snprintf(j->label, sizeof j->label, "%s", label);
        } else
            ok = 0;
    } else
        ok = 0;
    free(r);
    free(label);
    fclose(f);
    return ok;
}

char **journal_history(int *n)
{
    char **v = jlist(n), path[4096], buf[1024], dt[32];
    Journal j;
    int i;
    long t;
    struct tm *tm;
    time_t stamp;
    for (i = 0; i < *n; i++) {
        {
            char *dash = strchr(v[i], '-');
            t = strtol(dash ? dash + 1 : v[i], NULL, 10);
        }
        stamp = (time_t) t;
        tm = localtime(&stamp);
        if (tm)
            strftime(dt, sizeof dt, "%Y-%m-%d %H:%M:%S", tm);
        else
            strcpy(dt, "Unknown time");
        if (snprintf(path, sizeof path, "%s/%s", jdir, v[i]) < (int) sizeof path && jmeta(path, &j)) {
            snprintf(buf, sizeof buf, "%s %s [%s, %d file%s]", dt, j.label, strrchr(v[i], '.') + 1, j.n, j.n == 1
                ? "" : "s");
        } else
            snprintf(buf, sizeof buf, "%s [unreadable journal]", dt);
        free(v[i]);
        v[i] = dupstr(buf);
    }
    return v;
}

int journal_undo(void)
{
    char **v, path[4096];
    int n, i, k, ok = 0, rollback = 1;
    Journal j;
    if (!*jdir)
        return jerror("Journal unavailable.");
    if (!jlock_acquire())
        return 0;
    v = jlist(&n);
    for (i = 0; i < n; i++)
        if (!strcmp(strrchr(v[i], '.'), ".done"))
            break;
    if (i == n) {
        jerror("No further changes to undo.");
        goto done;
    }
    if (snprintf(path, sizeof path, "%s/%s", jdir, v[i]) >= (int) sizeof path || !jload(path, &j)) {
        jerror("Cannot read undo record.");
        goto done;
    }
    for (i = 0; i < j.n; i++)
        if (!jpath_allowed(j.v[i].path) || !jmatches(j.v[i].path, j.v[i].after)) {
            jerror("Undo blocked: a resource changed since this action or calendar is read-only.");
            goto loaded;
        }
    if (!jrename(path, ".undoing")) {
        jerror("Cannot mark undo transaction.");
        goto loaded;
    }
    for (i = j.n - 1; i >= 0; i--)
        if (!japply(j.v[i].path, j.v[i].after, j.v[i].before))
            break;
    if (i < 0 && jrename(path, ".undone"))
        ok = 1;
    else {
        for (k = i + 1; k < j.n; k++)
            if (!japply(j.v[k].path, j.v[k].before, j.v[k].after))
                rollback = 0;
        if (rollback)
            jrename(path, ".done");
        jerror(rollback ? "Undo failed; rolled back." : "Undo incomplete: stop syncing; inspect journal.");
    }
loaded:
    jfree(&j);
done:
    jlistfree(v, n);
    junlock();
    return ok;
}

char *journal_detail(int index)
{
    char **v, path[4096], ds[80];
    int n, i;
    Journal j;
    Buf b = { 0, 0, 0 };
    v = jlist(&n);
    if (index < 0 || index >= n || snprintf(path, sizeof path, "%s/%s", jdir, v[index]) >= (int) sizeof path ||
        !jload(path, &j)) {
        jlistfree(v, n);
        return dupstr("Cannot read journal entry.");
    }
    str(&b, j.label);
    str(&b, "\n");
    for (i = 0; i < j.n; i++) {
        sprintf(ds, "\nResource %d: ", i + 1);
        str(&b, ds);
        str(&b, j.v[i].path);
        str(&b, "\nBEFORE:\n");
        str(&b, j.v[i].before ? j.v[i].before : "(did not exist)\n");
        str(&b, "\nAFTER:\n");
        str(&b, j.v[i].after ? j.v[i].after : "(deleted)\n");
    }
    jfree(&j);
    jlistfree(v, n);
    return b.s;
}
