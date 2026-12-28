/* Private recovery session files and enumeration. */
#include "oddtext.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>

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
    fmt(&path, "%s/.oddtext-recovery", home);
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

/* Allocate a pathname for a new recovery session. */
char *recovery_create(const char *original)
{
    char *root = recovery_root(1);
    Buf dir = {0}, path = {0}, info = {0};
    int fd;
    if (!root)
        return NULL;
    fmt(&dir, "%s/session-XXXXXX", root);
    free(root);
    if (!mkdtemp(dir.s)) {
        err("Cannot create recovery session: %s", strerror(errno));
        free(dir.s);
        return NULL;
    }
    fmt(&info, "%s/original", dir.s);
    fd = open(info.s, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd >= 0) {
        const char *s = original ? original : "(untitled)";
        size_t n = strlen(s);
        ssize_t w;
        while (n) {
            w = write(fd, s, n);
            if (w < 0 && errno == EINTR)
                continue;
            if (w <= 0)
                break;
            s += w;
            n -= (size_t) w;
        }
        close(fd);
    }
    fmt(&path, "%s/recovery.odt", dir.s);
    free(dir.s);
    free(info.s);
    return path.s;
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
            fprintf(stderr, "Oddtext: %s\n", error_msg);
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
        fmt(&path, "%s/%s/recovery.odt", root, de->d_name);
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
