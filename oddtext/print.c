/* Optional print/preview/PDF integration. Native PostScript remains usable
 * without any of these external programs. Never run a shell or document text. */
#include "oddtext.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <ctype.h>
#include <sys/wait.h>
#include <signal.h>

/* Caller owns the returned private file and must unlink it. */
char *print_temp(Doc *doc, unsigned *warnings)
{
    char path[] = "/tmp/oddtext-print-XXXXXX";
    int fd = mkstemp(path), ok;
    FILE *out;
    if (fd < 0) {
        err("Cannot create print temporary file: %s", strerror(errno));
        return NULL;
    }
    out = fdopen(fd, "w");
    if (!out) {
        close(fd);
        unlink(path);
        err("Cannot open print temporary stream");
        return NULL;
    }
    ok = doc_postscript(doc, out, warnings);
    if (fclose(out) == EOF) {
        err("Cannot finish PostScript output");
        ok = 0;
    }
    if (!ok) {
        unlink(path);
        return NULL;
    }
    return xs(path);
}

/* Stream the optional Ghostscript conversion to a caller-owned descriptor. */
int doc_pdf(Doc *doc, int fd, unsigned *warnings)
{
    char *path = print_temp(doc, warnings);
    int ok;
    if (!path)
        return 0;
    ok = print_run("ps2pdf %s -", path, fd);
    unlink(path);
    free(path);
    return ok;
}
