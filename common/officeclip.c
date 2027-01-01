#include "odf.h"
#include "officeclip.h"
#include <sys/wait.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <signal.h>
#include <time.h>
#include <sys/select.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#ifdef OFFCLIP_STANDALONE
/* Calendar and notebook already supply byte-buffer allocation. */
char error_msg[512];
void err(const char *f, ...)
{
    va_list a;
    va_start(a, f);
    vsnprintf(error_msg, sizeof error_msg, f, a);
    va_end(a);
}
void fmt(Buf *b, const char *f, ...)
{
    char tmp[8192];
    va_list a;
    int n;
    va_start(a, f);
    n = vsnprintf(tmp, sizeof tmp, f, a);
    va_end(a);
    if (n >= 0 && n < (int)sizeof tmp) add(b, tmp, (size_t)n);
}
#endif
#define CLIP_BYTES (2u*OFFCLIP_LIMIT+256u)
static char *clip_path(int create)
{
    const char *home = getenv("HOME");
    struct stat st;
    Buf dir = {0};
    if (!home || home[0] != '/') {
        err("Shared clipboard requires an absolute HOME");
        return NULL;
    }
    fmt(&dir, "%s/.oddoffice-clipboard", home);
    if (create && mkdir(dir.s, 0700) < 0 && errno != EEXIST) {
        err("Cannot create shared clipboard: %s", strerror(errno));
        goto fail;
    }
    if (lstat(dir.s, &st) < 0) {
        if (errno == ENOENT)
            err("Shared clipboard empty");
        else
            err("Cannot access shared clipboard: %s", strerror(errno));
        goto fail;
    }
    if (!S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077)) {
        err("Shared clipboard directory must be private (mode 0700)");
        goto fail;
    }
    str(&dir, "/packet");
    return dir.s;
fail:
    free(dir.s);
    return NULL;
}

/* Test a file before any open, replacement or removal. */
static int private_file(const char *path, struct stat *st, int missing)
{
    if (lstat(path, st) < 0) {
        if (errno == ENOENT && missing)
            return 1;
        if (errno == ENOENT)
            err("Shared clipboard empty");
        else
            err("Cannot access shared clipboard: %s", strerror(errno));
        return 0;
    }
    if (!S_ISREG(st->st_mode) || st->st_uid != getuid() ||
        (st->st_mode & 077) || st->st_nlink != 1) {
        err("Unsafe shared clipboard file (must be private, regular, singly linked)");
        return 0;
    }
    return 1;
}

static int file_write(const Buf *xml)
{
    char *path = clip_path(1);
    Buf tmp = {0};
    struct stat st;
    size_t at = 0;
    int fd = -1, ok = 0, created = 0;
    ssize_t n;
    if (!path)
        return 0;
    if (!private_file(path, &st, 1))
        goto done;
    fmt(&tmp, "%s-XXXXXX", path);
    fd = mkstemp(tmp.s);
    if (fd < 0) {
        err("Cannot create clipboard staging file: %s", strerror(errno));
        goto done;
    }
    created = 1;
    if (fchmod(fd, 0600) < 0) {
        err("Cannot set clipboard permissions: %s", strerror(errno));
        goto done;
    }
    while (at < xml->n) {
        n = write(fd, xml->s + at, xml->n - at);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            err("Cannot write shared clipboard");
            goto done;
        }
        at += (size_t) n;
    }
    if (close(fd) < 0) {
        fd = -1;
        err("Cannot close clipboard staging file");
        goto done;
    }
    fd = -1;
    /* Atomic rename means readers observe the old or the new fragment. */
    if (rename(tmp.s, path) < 0) {
        err("Cannot publish shared clipboard: %s", strerror(errno));
        goto done;
    }
    ok = 1;
done:
    if (fd >= 0)
        close(fd);
    if (!ok && created)
        unlink(tmp.s);
    free(tmp.s);
    free(path);
    return ok;
}

static int file_read(Buf *xml)
{
    char *path = clip_path(0);
    struct stat before, after;
    int fd = -1, flags = O_RDONLY | O_NONBLOCK, ok = 0;
    char chunk[4096];
    ssize_t n;
    if (!path)
        return 0;
    if (!private_file(path, &before, 0))
        goto done;
#ifdef O_NOFOLLOW
    flags |= O_NOFOLLOW;
#endif
    fd = open(path, flags);
    if (fd < 0 || fstat(fd, &after) < 0 || !S_ISREG(after.st_mode) ||
        after.st_uid != getuid() || (after.st_mode & 077) ||
        after.st_nlink != 1 || after.st_size <= 0 || after.st_size > CLIP_BYTES) {
        err("Cannot read private shared clipboard (empty or too large)");
        goto done;
    }
    /* A simultaneous publisher may have replaced it after lstat. That is
       safe if the opened inode is itself private and regular. */
#ifndef O_NOFOLLOW
    if (after.st_dev != before.st_dev || after.st_ino != before.st_ino) {
        err("Clipboard changed while opening; try again");
        goto done;
    }
#endif
    for (; ;) {
        n = read(fd, chunk, sizeof chunk);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 || xml->n + (size_t) n > CLIP_BYTES) {
            err("Cannot read shared clipboard (too large or unreadable)");
            goto done;
        }
        if (!n)
            break;
        add(xml, chunk, (size_t) n);
    }
    if (!xml->n) {
        err("Shared clipboard empty");
        goto done;
    }
    ok = 1;
done:
    if (fd >= 0)
        close(fd);
    free(path);
    return ok;
}

enum { AUTO, X11, FILE_ONLY, LOCAL };
static int backend, local_only;
static Buf last;
static unsigned long serial;
static const char *modes[] = {"auto", "x11", "file", "local"};

int officeclip_config(const char *mode)
{
    int i;
    for (i = 0; i < 4; i++)
        if (!strcmp(mode, modes[i])) {
            backend = i;
            return 1;
        }
    return 0;
}
const char *officeclip_mode(void) { return modes[backend]; }

void officeclip_free(OfficeClip *c)
{
    free(c->text.s);
    free(c->rich.s);
    memset(c, 0, sizeof *c);
}

static int packet(const Buf *b, OfficeClip *c)
{
    unsigned long nt, nr;
    int n = 0, kind, x11;
    char id[64];
    if (!b->s || sscanf(b->s, "ODDOFFICE2 %d %63s %lu %lu %d%n", &kind, id, &nt, &nr, &x11, &n) != 5 ||
        kind < 0 || kind > OFFCLIP_NOTE || x11 < 0 || x11 > 1 || nt > OFFCLIP_LIMIT || nr > OFFCLIP_LIMIT ||
        n < 0 || (size_t)n >= b->n || b->s[n] != '\n' ||
        nt + nr != b->n - n - 1 || memchr(b->s+n+1, 0, nt+nr)) {
        err("Invalid Oddoffice clipboard packet");
        return 0;
    }
    c->kind = kind;
    c->x11 = x11;
    strcpy(c->id, id);
    add(&c->text, b->s+n+1, nt);
    add(&c->rich, b->s+n+1+nt, nr);
    return 1;
}

static int executable(const char *name)
{
    const char *p = getenv("PATH"), *q;
    Buf path = {0};
    int found = 0;
    if (!p) return 0;
    do {
        q = strchr(p, ':');
        add(&path, p, q ? (size_t)(q-p) : strlen(p));
        if (path.n) str(&path, "/");
        str(&path, name);
        found = access(path.s, X_OK) == 0;
        free(path.s);
        memset(&path, 0, sizeof path);
        if (found || !q) break;
        p = q+1;
    } while (1);
    return found;
}

/* No shell, no X library dependency. The helper owns CLIPBOARD after exit.
 * A bounded anonymous temporary stream avoids pipe deadlocks and SIGPIPE;
 * the child has a write-size limit and a finite wait. */
static int xhelper(Buf *text, int writing)
{
    const char *display = getenv("DISPLAY"), *helper;
    FILE *stream;
    pid_t pid, got;
    int status, i, fd, nullfd, ok = 0;
    char buf[4096];
    size_t n;
    struct rlimit limit;
    if (!display || !*display) return -1;
    helper = executable("xclip") ? "xclip" : executable("xsel") ? "xsel" : NULL;
    if (!helper) return -1;
    stream = tmpfile();
    if (!stream) return 0;
    if (writing && (fwrite(text->s ? text->s : "", 1, text->n, stream) != text->n ||
        fflush(stream) || fseek(stream, 0, SEEK_SET))) goto done;
    fd = fileno(stream);
    pid = fork();
    if (pid == 0) {
        nullfd = open("/dev/null", O_RDWR);
        if (nullfd < 0) _exit(127);
        dup2(writing ? fd : nullfd, 0);
        dup2(writing ? nullfd : fd, 1);
        dup2(nullfd, 2);
        if (fd > 2) close(fd);
        if (nullfd > 2) close(nullfd);
        if (!writing) {
            limit.rlim_cur = limit.rlim_max = OFFCLIP_LIMIT+1;
            if (setrlimit(RLIMIT_FSIZE, &limit)) _exit(127);
        }
        if (!strcmp(helper, "xclip"))
            execlp(helper, helper, "-selection", "clipboard", "-target", "UTF8_STRING",
                writing ? "-in" : "-out", (char *)NULL);
        else
            execlp(helper, helper, "--clipboard", writing ? "--input" : "--output", (char *)NULL);
        _exit(127);
    }
    if (pid < 0) goto done;
    for (i = 0; i < 300; i++) {
        got = waitpid(pid, &status, WNOHANG);
        if (got == pid) break;
        if (got < 0 && errno != EINTR) goto done;
        { struct timeval delay = {0, 10000}; select(0, NULL, NULL, NULL, &delay); }
    }
    if (i == 300) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) ;
        goto done;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status)) goto done;
    if (!writing) {
        if (fseek(stream, 0, SEEK_SET)) goto done;
        while ((n = fread(buf, 1, sizeof buf, stream)) != 0) {
            if (text->n+n > OFFCLIP_LIMIT || memchr(buf, 0, n)) goto done;
            add(text, buf, n);
        }
        if (ferror(stream)) goto done;
    }
    ok = 1;
done:
    fclose(stream);
    return ok;
}

int officeclip_put(int kind, const Buf *text, const Buf *rich, char id[64])
{
    Buf data = {0};
    int disk = 0, x = 0;
    struct timeval tv;
    if (text->n > OFFCLIP_LIMIT || rich->n > OFFCLIP_LIMIT) {
        err("Clipboard too large");
        return 0;
    }
    gettimeofday(&tv, NULL);
    snprintf(id, 64, "%lu-%lu-%lu-%lu", (unsigned long)getpid(),
        (unsigned long)tv.tv_sec, (unsigned long)tv.tv_usec, ++serial);
    if (backend == X11 || backend == AUTO) x = xhelper((Buf *)text, 1);
    fmt(&data, "ODDOFFICE2 %d %s %lu %lu %d\n", kind, id,
        (unsigned long)text->n, (unsigned long)rich->n, x == 1);
    if (text->n) add(&data, text->s, text->n);
    if (rich->n) add(&data, rich->s, rich->n);
    if (backend == X11 && x != 1) {
        err("X11 clipboard unavailable (install xclip or xsel)");
        free(data.s);
        return 0;
    }
    if (backend != LOCAL) disk = file_write(&data);
    if (backend == FILE_ONLY && !disk) {
        free(data.s);
        return 0;
    }
    free(last.s);
    last = data;
    local_only = !disk && x != 1;
    return 1;
}

int officeclip_get(OfficeClip *c)
{
    Buf data = {0}, text = {0};
    int ok = 0, x = 0;
    memset(c, 0, sizeof *c);
    if (backend == LOCAL || local_only) {
        if (last.n) return packet(&last, c);
        err("Clipboard empty");
        return 0;
    }
    if (backend == X11 || backend == AUTO) x = xhelper(&text, 0);
    if (backend == X11 && x != 1) {
        err("X11 clipboard unavailable or empty");
        goto done;
    }
    if (file_read(&data)) ok = packet(&data, c);
    if (backend == AUTO && x == 0 && ok && c->x11) {
        officeclip_free(c);
        err("X11 clipboard unavailable or empty");
        ok = 0;
        goto done;
    }
    if (x == 1) {
        /* Only use the private rich sidecar when its text agrees with the
         * actual X11 selection. Otherwise the external selection wins. */
        if (ok && c->text.n == text.n && (!text.n || !memcmp(c->text.s, text.s, text.n)))
            goto done;
        officeclip_free(c);
        if (!ok && last.n && packet(&last, c) && c->text.n == text.n &&
            (!text.n || !memcmp(c->text.s, text.s, text.n))) {
            ok = 1;
            goto done;
        }
        officeclip_free(c);
        c->text = text;
        memset(&text, 0, sizeof text);
        ok = 1;
    }
done:
    free(data.s);
    free(text.s);
    return ok;
}

int officeclip_clear(void)
{
    char *path;
    struct stat st;
    Buf empty = {0};
    int ok = 1;
    if (backend == X11 || backend == AUTO) xhelper(&empty, 1);
    if (backend != LOCAL) {
        path = clip_path(0);
        if (path) {
            if (private_file(path, &st, 1) && (unlink(path) == 0 || errno == ENOENT)) ;
            else ok = 0;
            free(path);
        }
    }
    free(last.s);
    memset(&last, 0, sizeof last);
    local_only = 0;
    return ok;
}
