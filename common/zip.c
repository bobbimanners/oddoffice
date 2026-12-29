/* ODT ZIP packaging, file I/O, text conversion and atomic saves. */
#include "odfzip.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/wait.h>
#include <limits.h>
#include <dirent.h>
#include <strings.h>
/* Wait for a child process and check its exit status. */
static int status(pid_t pid)
{
    int s;
    pid_t result;
    do {
        result = waitpid(pid, &s, 0);
    } while (result < 0 && errno == EINTR);
    return result == pid && WIFEXITED(s) && WEXITSTATUS(s) == 0;
}

/* Run an external ZIP utility, optionally collecting bounded stdout. */
int odf_child(const char *dir, char *const argv[], Buf *output)
{
    int pipefd[2], read_ok = 1;
    pid_t pid;
    if (output && pipe(pipefd) < 0) {
        err("pipe: %s", strerror(errno));
        return 0;
    }
    pid = fork();
    if (pid < 0) {
        if (output) {
            close(pipefd[0]);
            close(pipefd[1]);
        }
        err("fork: %s", strerror(errno));
        return 0;
    }
    if (!pid) {
        int dev = open("/dev/null", O_RDWR);
        if (dev >= 0) {
            dup2(dev, 0);
            dup2(dev, 2);
            if (!output)
                dup2(dev, 1);
            if (dev > 2)
                close(dev);
        }
        if (output) {
            close(pipefd[0]);
            dup2(pipefd[1], 1);
            close(pipefd[1]);
        }
        if (dir && chdir(dir) < 0)
            _exit(126);
        unsetenv("ZIPOPT");
        unsetenv("UNZIPOPT");
        unsetenv("UNZIP");
        unsetenv("ZIP");
        execvp(argv[0], argv);
        _exit(127);
    }
    if (output) {
        char tmp[8192];
        ssize_t bytes_read;
        close(pipefd[1]);
        for (; ;) {
            bytes_read = read(pipefd[0], tmp, sizeof tmp);
            if (bytes_read < 0 && errno == EINTR)
                continue;
            if (bytes_read <= 0) {
                if (bytes_read < 0)
                    read_ok = 0;
                break;
            }
            if (output->n + (size_t) bytes_read > MAX_XML) {
                read_ok = 0;
                break;
            }
            add(output, tmp, (size_t) bytes_read);
        }
        close(pipefd[0]);
    }
    if (!status(pid) || !read_ok) {
        err("%s failed (missing tool, invalid ZIP, encryption or size limit)", argv[0]);
        return 0;
    }
    return 1;
}

/* Return an allocated absolute pathname. */
char *odf_absolute(const char *file)
{
    Buf buffer = {0};
    char cwd[PATH_MAX];
    if (file[0] == '/')
        return xs(file);
    if (!getcwd(cwd, sizeof cwd)) {
        err("Cannot determine current directory");
        return NULL;
    }
    str(&buffer, cwd);
    str(&buffer, "/");
    str(&buffer, file);
    return buffer.s;
}

/* Extract a named ZIP member into a growable buffer. */
int odf_extract(const char *file, const char *entry, Buf *buffer)
{
    char *args[] = {"unzip", "-p", "-P", "", (char *) file, (char *) entry, NULL};
    return odf_child(NULL, args, buffer);
}

int odf_writeall(int f, const char *s, size_t n)
{
    while (n) {
        ssize_t w = write(f, s, n);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return 0;
        s += w;
        n -= (size_t) w;
    }
    return 1;
}

/* Write a byte range to a filesystem path. */
int odf_putfile(const char *dir, const char *name, const char *data, size_t len)
{
    Buf buffer = {0};
    int fd, ok = 0;
    fmt(&buffer, "%s/%s", dir, name);
    fd = open(buffer.s, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (fd >= 0) {
        ok = odf_writeall(fd, data, len);
        if (close(fd) < 0)
            ok = 0;
    }
    if (!ok)
        err("Cannot write staging file: %s", strerror(errno));
    free(buffer.s);
    return ok;
}

/* Copy the contents of a file to an open file descriptor. */
int odf_copyto(const char *src, int dst)
{
    int fd = open(src, O_RDONLY), ok = 1;
    char buf[32768];
    ssize_t n;
    if (fd < 0)
        return 0;
    for (; ;) {
        n = read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            if (n < 0)
                ok = 0;
            break;
        }
        if (!odf_writeall(dst, buf, (size_t) n)) {
            ok = 0;
            break;
        }
    }
    close(fd);
    return ok;
}

/* Remove temporary files used during package assembly. */
void odf_cleanup(const char *dir)
{
    const char *files[] = {
        "content.xml",
        "styles.xml",
        "meta.xml",
        "settings.xml",
        "mimetype",
        "META-INF/manifest.xml",
        "archive.odt",
        "META-INF",
        NULL
    };
    size_t i;
    for (i = 0; files[i]; i++) {
        Buf buffer = {0};
        fmt(&buffer, "%s/%s", dir, files[i]);
        if (i == 7)
            rmdir(buffer.s);
        else
            unlink(buffer.s);
        free(buffer.s);
    }
    rmdir(dir);
}

/* Check the required ODF entries and reject unsupported signed packages. */
int odf_package_ok(const char *file, const char *mime_type, const char *kind)
{
    Buf list = {0}, mime = {0};
    char *args[] = {"unzip", "-Z1", (char *) file, NULL};
    int ok = 0, contents = 0, styles = 0, manifest = 0, mimes = 0;
    char *s, *e;
    if (!odf_child(NULL, args, &list))
        goto done;
    for (s = list.s; s && *s; s = e ? e + 1 : NULL) {
        e = strchr(s, '\n');
        if (e)
            *e = 0;
        if (!strcmp(s, "content.xml"))
            contents++;
        if (!strcmp(s, "styles.xml"))
            styles++;
        if (!strcmp(s, "META-INF/manifest.xml"))
            manifest++;
        if (!strcmp(s, "mimetype"))
            mimes++;
        if (!strncmp(s, "META-INF/", 9) && strstr(s, "signatures")) {
            err("Signed %s: editing would invalidate the signature", kind);
            goto done;
        }
    }
    if (contents != 1 || styles != 1 || manifest != 1 || mimes != 1) {
        err("Not a supported %s package (missing or duplicate required entries)", kind);
        goto done;
    }
    if (!odf_extract(file, "mimetype", &mime))
        goto done;
    if (mime.n != strlen(mime_type) || memcmp(mime.s, mime_type, mime.n)) {
        err("Not an %s document", kind);
        goto done;
    }
    ok = 1;
done:
    free(list.s);
    free(mime.s);
    return ok;
}
