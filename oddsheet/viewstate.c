/* Private, per-workbook terminal view state. Kept out of ODS so other
 * applications' settings.xml is not changed merely by navigating. */
#include "sheet.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#define VIEW_LIMIT (256u*1024u)
static char *view_path(const char *path, int create)
{
    const char *home = getenv("HOME"), *p;
    Buf out = {0};
    struct stat st;
    unsigned long hash = 2166136261UL;
    if (!path || !home || *home != '/')
        return NULL;
    fmt(&out, "%s/.oddsheet-views", home);
    if (create && mkdir(out.s, 0700) < 0 && errno != EEXIST)
        goto bad;
    if (lstat(out.s, &st) < 0 || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode&077))
        goto bad;
    for (p = path; *p; p++)
        hash = ((hash ^ (unsigned char)*p)*16777619UL)&0xffffffffUL;
    fmt(&out, "/%08lx", hash);
    return out.s;
bad:
    free(out.s);
    return NULL;
}

static int safe_file(struct stat *st)
{
    return S_ISREG(st->st_mode) && st->st_uid == getuid() && !(st->st_mode&077) && st->st_nlink == 1 &&
        st->st_size <= VIEW_LIMIT;
}

static int valid_place(const Place *p)
{
    return p->row >= 0 && p->row < ROWMAX && p->col >= 0 && p->col < COLMAX && p->top >= 0 && p->top < ROWMAX &&
        p->left >= 0 && p->left < COLMAX && p->freeze_r >= 0 && p->freeze_r < ROWMAX && p->freeze_c >= 0 &&
        p->freeze_c < COLMAX;
}

/* Length-prefixed names support spaces, Unicode and even newlines. */
static char *read_name(FILE *f)
{
    char line[32], *end, *s;
    unsigned long len;
    if (!fgets(line, sizeof line, f))
        return NULL;
    errno = 0;
    len = strtoul(line, &end, 10);
    if (errno || end == line || strcmp(end, "\n") || len > 16384)
        return NULL;
    s = xmalloc((size_t) len + 1);
    if (fread(s, 1, (size_t) len, f) != len || memchr(s, 0, (size_t) len) || fgetc(f) != '\n') {
        free(s);
        return NULL;
    }
    s[len] = 0;
    return s;
}

static unsigned long content_hash(Book *b)
{
    size_t i;
    unsigned long h = 2166136261UL;
    for (i = 0; i < b->tree.len[0]; i++)
        h = ((h ^ (unsigned char) b->tree.raw[0][i])*16777619UL)&0xffffffffUL;
    return h;
}

static void write_name(Buf *out, const char *name)
{
    fmt(out, "%lu\n", (unsigned long) strlen(name));
    str(out, name);
    str(out, "\n");
}

int view_load(Book *b, Place *places, unsigned char **hidden, int *first, int *last)
{
    char *path = view_path(b->path, 0), *s = NULL, line[256];
    FILE *f = NULL;
    int fd = -1, active = 0, flags = O_RDONLY | O_NONBLOCK;
    struct stat before, after;
    size_t i;
    Place p;
    int version, lo, hi, j;
    unsigned long dev, ino, size, mt, ct, hash;
    unsigned char *mask;
    if (!path || lstat(path, &before) < 0 || !safe_file(&before))
        goto done;
#ifdef O_NOFOLLOW
    flags |= O_NOFOLLOW;
#endif
    fd = open(path, flags);
    if (fd < 0 || fstat(fd, &after) < 0 || !safe_file(&after) || before.st_dev != after.st_dev ||
        before.st_ino != after.st_ino)
        goto done;
    f = fdopen(fd, "r");
    if (!f)
        goto done;
    fd = -1;
    if (!fgets(line, sizeof line, f))
        goto done;
    version = !strcmp(line, "ODDSHEET_VIEW2\n") ? 2 : !strcmp(line, "ODDSHEET_VIEW1\n") ? 1 : 0;
    if (!version)
        goto done;
    s = read_name(f);
    if (!s || strcmp(s, b->path))
        goto done;
    free(s);
    s = read_name(f);
    if (!s)
        goto done;
    for (i = 0; i < b->n; i++)
        if (!strcmp(s, b->s[i].name)) {
            active = (int) i;
            break;
        }
    free(s);
    s = NULL;
    if (version == 2) {
        if (!fgets(line, sizeof line, f))
            goto done;
        if (strcmp(line, "0\n")) {
            if (sscanf(line, "1 %d %d %lu %lu %lu %lu %lu %lu", &lo, &hi, &dev, &ino, &size, &mt, &ct,
                    &hash) != 8 ||
                lo < 0 || hi < lo || hi >= ROWMAX || hi - lo >= 100000)
                goto done;
            mask = xmalloc((size_t)(hi - lo + 1));
            if (fread(mask, 1, (size_t)(hi - lo + 1), f) != (size_t)(hi - lo + 1) || fgetc(f) != '\n') {
                free(mask);
                goto done;
            }
            for (j = 0; j <= hi - lo; j++)
                if (mask[j] > 1)
                    break;
            if (j > hi - lo && b->existing && dev == (unsigned long) b->st.st_dev && ino == (unsigned long) b->st.st_ino &&
                size == (unsigned long) b->st.st_size && mt == (unsigned long) b->st.st_mtime &&
                ct == (unsigned long) b->st.st_ctime && hash == content_hash(b)) {
                *hidden = mask;
                *first = lo;
                *last = hi;
            } else
                free(mask);
        }
    }
    while ((s = read_name(f)) != NULL) {
        if (!fgets(line, sizeof line, f) || sscanf(line, "%d %d %d %d %d %d", &p.row, &p.col, &p.top, &p.left, &p.freeze_r,
                &p.freeze_c) != 6 || !valid_place(&p))
            goto done;
        for (i = 0; i < b->n; i++)
            if (!strcmp(s, b->s[i].name)) {
                places[i] = p;
                break;
            }
        free(s);
        s = NULL;
    }
done:
    free(s);
    free(path);
    if (f)
        fclose(f);
    if (fd >= 0)
        close(fd);
    return active;
}

void view_save(Book *b, const Place *places, int active, const unsigned char *hidden, int first, int last)
{
    char *path;
    Buf out = {0}, tmp = {0};
    struct stat st;
    size_t i;
    int fd = -1, created = 0;
    if (!b->existing || active < 0 || (size_t) active >= b->n || !places || strlen(b->path) > 16384)
        return;
    path = view_path(b->path, 1);
    if (!path)
        return;
    if (lstat(path, &st) == 0) {
        if (!safe_file(&st))
            goto done;
    } else if (errno != ENOENT)
        goto done;
    str(&out, "ODDSHEET_VIEW2\n");
    write_name(&out, b->path);
    write_name(&out, b->s[active].name);
    /* Snapshot only, associated with the saved file identity. Do not
     * restore a mask after an external replacement or unsaved edits. */
    if (hidden && !b->dirty && first >= 0 && last >= first && last < ROWMAX && last - first < 100000) {
        fmt(&out, "1 %d %d %lu %lu %lu %lu %lu %lu\n", first, last, (unsigned long) b->st.st_dev,
            (unsigned long) b->st.st_ino, (unsigned long) b->st.st_size, (unsigned long) b->st.st_mtime,
            (unsigned long) b->st.st_ctime, content_hash(b));
        add(&out, (const char *) hidden, (size_t)(last - first + 1));
        str(&out, "\n");
    } else
        str(&out, "0\n");
    for (i = 0; i < b->n; i++) {
        const Place *p = &places[i];
        if (strlen(b->s[i].name) > 16384 || !valid_place(p))
            continue;
        write_name(&out, b->s[i].name);
        fmt(&out, "%d %d %d %d %d %d\n", p->row, p->col, p->top, p->left, p->freeze_r, p->freeze_c);
        if (out.n > VIEW_LIMIT)
            goto done;
    }
    fmt(&tmp, "%s-XXXXXX", path);
    fd = mkstemp(tmp.s);
    if (fd < 0)
        goto done;
    created = 1;
    if (fchmod(fd, 0600) < 0 || !odf_writeall(fd, out.s, out.n) || fsync(fd) < 0)
        goto done;
    if (close(fd) < 0) {
        fd = -1;
        goto done;
    }
    fd = -1;
    if (rename(tmp.s, path) == 0)
        created = 0;
done:
    if (fd >= 0)
        close(fd);
    if (created)
        unlink(tmp.s);
    free(path);
    free(out.s);
    free(tmp.s);
}
