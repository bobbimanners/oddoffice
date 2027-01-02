/* Allocation, buffers, UTF-8 and basic document-array operations. */
#include "oddtext.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/wait.h>
/* Release all allocations owned by a document block. */
void block_free(Block *block)
{
    free(block->open);
    free(block->close);
    free(block->style);
    free(block->label);
    free(block->outline_label);
    free(block->g);
    memset(block, 0, sizeof *block);
}

/* Return a deep copy of a block, including its glyph array. */
Block block_copy(const Block *block)
{
    Block c = *block;
    c.open = xs(block->open);
    c.close = xs(block->close);
    c.style = xs(block->style);
    c.label = xs(block->label);
    c.outline_label = block->outline_label ? xs(block->outline_label) : NULL;
    c.cap = c.n;
    c.g = xmalloc(c.n * sizeof *c.g);
    if (c.n)
        memcpy(c.g, block->g, c.n * sizeof *c.g);
    return c;
}

/* Insert glyphs at a block offset, growing the array as needed. */
void glyph_insert(Block *block, size_t at, const Glyph *glyph, size_t count)
{
    if (!count)
        return;
    if (block->n + count > block->cap) {
        size_t capacity = block->cap ? block->cap : 32;
        while (capacity < block->n + count)
            capacity *= 2;
        block->g = xrealloc(block->g, capacity * sizeof *block->g);
        block->cap = capacity;
    }
    memmove(block->g + at + count, block->g + at, (block->n - at)*sizeof *block->g);
    memcpy(block->g + at, glyph, count * sizeof *glyph);
    block->n += count;
}

/* Remove a range of glyphs from a block. */
void glyph_delete(Block *block, size_t at, size_t count)
{
    if (!count)
        return;
    memmove(block->g + at, block->g + at + count, (block->n - at - count)*sizeof *block->g);
    block->n -= count;
}

/* Insert a block into the document, transferring ownership of its fields. */
void doc_insert(Doc *doc, size_t at, Block block)
{
    if (doc->n == doc->cap) {
        doc->cap = doc->cap ? doc->cap * 2 : 32;
        doc->b = xrealloc(doc->b, doc->cap * sizeof *doc->b);
    }
    memmove(doc->b + at + 1, doc->b + at, (doc->n - at)*sizeof *doc->b);
    doc->b[at] = block;
    doc->n++;
}

/* A tiny child animates a terminal-only progress marker even while the
 * parent is blocked in disk I/O or a package utility. Closing the pipe
 * stops it; close-on-exec keeps external utilities from prolonging it.
 * No threads, timers in signal handlers, or extra libraries are needed. */
static pid_t busy_pid;
static int busy_pipe = -1, busy_bottom;

static void busy_position(int bottom, const char *label, int frame)
{
    char buf[128];
    struct winsize ws;
    int row = 25, cols = 80, width, n;
    if (ioctl(1, TIOCGWINSZ, &ws) == 0) {
        if (ws.ws_row)
            row = ws.ws_row;
        if (ws.ws_col)
            cols = ws.ws_col;
    }
    width = cols - 7;
    if (width > 48)
        width = 48;
    if (width < 0)
        width = 0;
    if (bottom)
        n = snprintf(buf, sizeof buf, "\033[%d;1H\033[0m\033[2K", row);
    else
        n = snprintf(buf, sizeof buf, "\r\033[0m\033[2K");
    if (label && width)
        n += snprintf(buf + n, sizeof buf - (size_t) n, " %.*s... %c", width, label, "|/-\\"[frame & 3]);
    else if (label && cols > 1)
        n += snprintf(buf + n, sizeof buf - (size_t) n, "%c", "|/-\\"[frame & 3]);
    if (n > 0 && (size_t) n < sizeof buf)
        (void) write(1, buf, (size_t) n);
}

void busy_begin(const char *label, int bottom)
{
    int p[2];
    pid_t pid;
    if (busy_pipe >= 0 || !isatty(0) || !isatty(1))
        return;
    if (pipe(p) < 0)
        return;
    if (p[0] >= FD_SETSIZE || fcntl(p[1], F_SETFD, FD_CLOEXEC) < 0) {
        close(p[0]);
        close(p[1]);
        return;
    }
    pid = fork();
    if (pid == 0) {
        int frame = 0;
        close(p[1]);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        for (; ;) {
            fd_set set;
            struct timeval delay;
            int ready;
            FD_ZERO(&set);
            FD_SET(p[0], &set);
            delay.tv_sec = 0;
            delay.tv_usec = 250000;
            ready = select(p[0] + 1, &set, NULL, NULL, &delay);
            if (ready > 0)
                break;
            if (ready < 0) {
                if (errno == EINTR)
                    continue;
                break;
            }
            busy_position(bottom, label, frame);
            frame = (frame + 1)&3;
        }
        close(p[0]);
        _exit(0);
    }
    close(p[0]);
    if (pid < 0) {
        close(p[1]);
        return;
    }
    busy_pid = pid;
    busy_pipe = p[1];
    busy_bottom = bottom;
}

void busy_end(void)
{
    int saved_errno = errno;
    if (busy_pipe >= 0) {
        close(busy_pipe);
        busy_pipe = -1;
        while (waitpid(busy_pid, NULL, 0) < 0 && errno == EINTR) {
        }
        busy_position(busy_bottom, NULL, 0);
    }
    errno = saved_errno;
}
