#include "sheet.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#define CLIP_BYTES (512u*1024u)
static char *clip_path(int create)
{
    const char *home = getenv("HOME");
    struct stat st;
    Buf dir = {0};
    if (!home || home[0] != '/') {
        err("Shared clipboard requires an absolute HOME");
        return NULL;
    }
    fmt(&dir, "%s/.oddsheet-clipboard", home);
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
    str(&dir, "/values");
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

int shared_write(const Buf *xml)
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

int shared_read(Buf *xml)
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
