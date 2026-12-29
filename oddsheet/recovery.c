/* Private recovery session files and enumeration. */
#include "sheet.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <signal.h>

/* Recovery directories are private and separate from user documents. */
static char *recovery_root(int create)
{
    const char *home = getenv("HOME");
    Buf path = {0};
    struct stat st;
    if (!home || home[0] != '/') {
        err("Recovery requires an absolute HOME");
        return NULL;
    }
    fmt(&path, "%s/.oddsheet-recovery", home);
    if (create && mkdir(path.s, 0700) < 0 && errno != EEXIST) {
        err("Cannot create recovery directory: %s", strerror(errno));
        free(path.s);
        return NULL;
    }
    if (lstat(path.s, &st) < 0) {
        if (errno != ENOENT || create)
            err("Cannot access recovery directory: %s", strerror(errno));
        free(path.s);
        return NULL;
    }
    if (!S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077)) {
        err("Recovery directory must be private (mode 0700)");
        free(path.s);
        return NULL;
    }
    return path.s;
}

/* The original's identity is recorded so that a recovery is never offered
 * automatically against an externally replaced or modified document. */
static void origin_stamp(const char *path, Buf *out)
{
    struct stat st;
    if (lstat(path, &st) < 0) {
        str(out, errno == ENOENT ? "missing" : "unavailable");
        return;
    }
    fmt(out, "%lu %lu %lu %lu %lu", (unsigned long) st.st_dev, (unsigned long) st.st_ino, (unsigned long) st.st_size,
        (unsigned long) st.st_mtime, (unsigned long) st.st_ctime);
#if defined(__linux__) && defined(__GLIBC__) && (__GLIBC__>2 || (__GLIBC__==2 && __GLIBC_MINOR__>=12))
    fmt(out, " %lu %lu", (unsigned long) st.st_mtim.tv_nsec, (unsigned long) st.st_ctim.tv_nsec);
#endif
}

static int write_private(const char *path, const char *data)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600), ok;
    if (fd < 0)
        return 0;
    ok = odf_writeall(fd, data, strlen(data));
    if (close(fd) < 0)
        ok = 0;
    return ok;
}

static int read_private(const char *path, Buf *out, size_t limit)
{
    int fd, flags = O_RDONLY | O_NONBLOCK, ok = 0;
    struct stat st;
    char buf[1024];
    ssize_t n;
#ifdef O_NOFOLLOW
    flags |= O_NOFOLLOW;
#endif
    if (lstat(path, &st) < 0 || !S_ISREG(st.st_mode) || st.st_uid != getuid() || (st.st_mode&077) ||
        st.st_nlink != 1)
        return 0;
    fd = open(path, flags);
    if (fd < 0)
        return 0;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_uid != getuid() || (st.st_mode&077) ||
        st.st_nlink != 1)
        goto done;
    for (; ;) {
        n = read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 || out->n + (size_t) n > limit)
            goto done;
        if (!n)
            break;
        add(out, buf, (size_t) n);
    }
    ok = out->n && !memchr(out->s, 0, out->n);
done:
    close(fd);
    return ok;
}

/* Allocate a pathname for a new recovery session. */
char *recovery_create(const char *original)
{
    char *root = recovery_root(1);
    Buf dir = {0}, path = {0}, info = {0}, stamp = {0}, owner = {0};
    int ok = 0;
    if (!root)
        return NULL;
    fmt(&dir, "%s/session-XXXXXX", root);
    free(root);
    if (!mkdtemp(dir.s)) {
        err("Cannot create recovery session: %s", strerror(errno));
        free(dir.s);
        return NULL;
    }
    fmt(&path, "%s/recovery.ods", dir.s);
    fmt(&info, "%s/original", dir.s);
    if (!original || !write_private(info.s, original))
        goto done;
    info.n = 0;
    info.s[0] = 0;
    fmt(&info, "%s/owner", dir.s);
    fmt(&owner, "%ld\n", (long) getpid());
    origin_stamp(original, &stamp);
    str(&owner, stamp.s);
    if (!write_private(info.s, owner.s))
        goto done;
    ok = 1;
done:
    free(dir.s);
    free(info.s);
    free(stamp.s);
    free(owner.s);
    if (!ok) {
        recovery_remove(path.s);
        err("Cannot create recovery metadata");
        return NULL;
    }
    return path.s;
}

/* New-format sessions have a PID and original identity; older sessions
 * remain available through --recoveries, but are not automatically offered. */
char *recovery_candidate(const char *original)
{
    char *root = recovery_root(0), *best = NULL;
    DIR *dir;
    struct dirent *de;
    struct stat st;
    time_t latest = 0;
    Buf current = {0};
    if (!root)
        return NULL;
    dir = opendir(root);
    if (!dir) {
        free(root);
        return NULL;
    }
    origin_stamp(original, &current);
    while ((de = readdir(dir)) != NULL) {
        Buf base = {0}, file = {0}, info = {0}, owner = {0};
        char *end;
        long pid;
        if (strncmp(de->d_name, "session-", 8))
            continue;
        fmt(&base, "%s/%s", root, de->d_name);
        if (lstat(base.s, &st) < 0 || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode&077))
            goto next;
        fmt(&file, "%s/original", base.s);
        if (!read_private(file.s, &info, 16384) || strcmp(info.s, original))
            goto next;
        file.n = 0;
        file.s[0] = 0;
        fmt(&file, "%s/owner", base.s);
        if (!read_private(file.s, &owner, 512))
            goto next;
        errno = 0;
        pid = strtol(owner.s, &end, 10);
        if (errno || pid <= 1 || pid > 2147483647L || *end != '\n' || strcmp(end + 1, current.s) || !strcmp(current.s,
                "unavailable"))
            goto next;
        if (kill((pid_t) pid, 0) == 0 || errno != ESRCH)
            goto next;
        file.n = 0;
        file.s[0] = 0;
        fmt(&file, "%s/recovery.ods", base.s);
        if (lstat(file.s, &st) < 0 || !S_ISREG(st.st_mode) || st.st_uid != getuid() || (st.st_mode&077) ||
            st.st_nlink != 1)
            goto next;
        if (!best || st.st_mtime > latest) {
            free(best);
            best = xs(file.s);
            latest = st.st_mtime;
        }
next:
        free(base.s);
        free(file.s);
        free(info.s);
        free(owner.s);
    }
    closedir(dir);
    free(root);
    free(current.s);
    return best;
}

/* Remove a recovery copy and its session directory. */
void recovery_remove(char *path)
{
    char *p;
    Buf info = {0};
    if (!path)
        return;
    unlink(path);
    p = strrchr(path, '/');
    if (p) {
        *p = 0;
        fmt(&info, "%s/original", path);
        unlink(info.s);
        info.n = 0;
        info.s[0] = 0;
        fmt(&info, "%s/owner", path);
        unlink(info.s);
        rmdir(path);
        free(info.s);
    }
    free(path);
}

/* List copies, including those belonging to another running session. No
 * automatic overwrite/recovery of an original is ever attempted. */
int recovery_list(void)
{
    char *root;
    DIR*dir;
    struct dirent*de;
    int count = 0;
    error_msg[0] = 0;
    root = recovery_root(0);
    if (!root) {
        if (*error_msg) {
            fprintf(stderr, "Oddsheet: %s\n", error_msg);
            return 1;
        }
        puts("No recovery copies.");
        return 0;
    }
    dir = opendir(root);
    if (!dir) {
        fprintf(stderr, "Cannot list recovery directory: %s\n", strerror(errno));
        free(root);
        return 1;
    }
    while ((de = readdir(dir)) != NULL) {
        Buf path = {0}, info = {0};
        struct stat st;
        FILE *stream;
        char buf[1024];
        if (strncmp(de->d_name, "session-", 8))
            continue;
        fmt(&path, "%s/%s/recovery.ods", root, de->d_name);
        if (lstat(path.s, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == getuid()) {
            printf("%s\n", path.s);
            count++;
            fmt(&info, "%s/%s/original", root, de->d_name);
            stream = fopen(info.s, "r");
            if (stream) {
                if (fgets(buf, sizeof buf, stream))
                    printf("  Original: %s\n", buf);
                fclose(stream);
            }
        }
        free(path.s);
        free(info.s);
    }
    closedir(dir);
    free(root);
    if (!count)
        puts("No recovery copies.");
    return 0;
}
