/* A private, atomic cross-process clipboard carrying a small ODF document
 * fragment. No source package members, external references or user styles
 * are imported: only supported effective formatting and ordinary text. */
#include "clipboard.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <ctype.h>

#define CLIP_BYTES (512u * 1024u)
#define CLIP_GLYPHS 65536u
#define CLIP_BLOCKS 512u
#define CLIP_STYLES 256u
#define CLIP_NODES 8192u
#define T(tag) NS_TXT "|" tag
#define O(tag) NS_OFF "|" tag
#define S(tag) NS_STY "|" tag
static const char empty_xml[] =
"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
"<office:document-content xmlns:office=\"" NS_OFF "\" xmlns:text=\"" NS_TXT
"\" xmlns:style=\"" NS_STY "\" xmlns:fo=\"" NS_FO "\" office:version=\"1.2\">"
"<office:automatic-styles/><office:body><office:text></office:text>"
"</office:body></office:document-content>";

/* The dedicated directory, not a predictable file in /tmp, provides the
 * same-account privacy boundary. Refuse unsafe permissions and symlinks. */
static char *clip_path(int create)
{
    const char *home = getenv("HOME");
    struct stat st;
    Buf dir = {0};
    if (!home || home[0] != '/') {
        err("Shared clipboard requires an absolute HOME");
        return NULL;
    }
    fmt(&dir, "%s/.oddtext-clipboard", home);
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
    str(&dir, "/content.xml");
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

static int clip_write(const Buf *xml)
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

static int clip_read(Buf *xml)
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

int shared_clip_clear(void)
{
    char *path = clip_path(0);
    struct stat st;
    int ok = 0;
    if (!path)
        return 0;
    if (private_file(path, &st, 0)) {
        if (unlink(path) == 0)
            ok = 1;
        else
            err("Cannot clear shared clipboard: %s", strerror(errno));
    }
    free(path);
    return ok;
}

void shared_clip_free(Clip *clip)
{
    size_t i;
    for (i = 0; i < clip->count; i++)
        block_free(&clip->b[i]);
    free(clip->b);
    memset(clip, 0, sizeof *clip);
}

/* Check fragment geometry before projecting text:s repetitions. The
 * clipboard accepts only flat paragraphs/headings, spans and whitespace
 * elements, plus its own self-contained style definitions. This rejects
 * embedded objects, lists, tables, notes and arbitrary foreign markup. */
static int fragment_valid(const Buf *xml)
{
    XmlTree tree = {0};
    size_t i, bytes = 0, blocks = 0, styles = 0, root = NO_NODE;
    size_t auto_node = NO_NODE, body = NO_NODE, text = NO_NODE;
    int ok = 0;
    if (xml->n > CLIP_BYTES || !tree_parse(&tree, 0, "clipboard", xml->s, xml->n) ||
        tree.limited || tree.count > CLIP_NODES)
        goto done;
    for (i = 0; i < tree.count; i++) {
        XmlNode *n = &tree.n[i];
        size_t parent = n->parent;
        if (n->kind == XN_PART || n->kind == XN_PI)
            continue;
        if (n->kind == XN_TEXT) {
            if (tree_is(&tree, parent, T("p")) || tree_is(&tree, parent, T("h")) ||
                tree_is(&tree, parent, T("span"))) {
                if (n->truncated)
                    goto done;
                bytes += strlen(n->value);
            } else if (!tree_whitespace(&tree, n->part, n->start, n->end))
                goto done;
            if (bytes > CLIP_GLYPHS * 4u)
                goto done;
            continue;
        }
        if (n->kind != XN_ELEMENT)
            goto done;
        if (tree_is(&tree, i, O("document-content"))) {
            if (root != NO_NODE || parent == NO_NODE || tree.n[parent].kind != XN_PART)
                goto done;
            root = i;
        } else if (parent == root && tree_is(&tree, i, O("automatic-styles"))) {
            if (auto_node != NO_NODE)
                goto done;
            auto_node = i;
        } else if (parent == root && tree_is(&tree, i, O("body"))) {
            if (body != NO_NODE)
                goto done;
            body = i;
        } else if (parent == body && tree_is(&tree, i, O("text"))) {
            if (text != NO_NODE)
                goto done;
            text = i;
        } else if (parent == auto_node && tree_is(&tree, i, S("style"))) {
            if (++styles > CLIP_STYLES || xml_attr(n, S("parent-style-name")))
                goto done;
        } else if (tree_is(&tree, parent, S("style")) &&
            (tree_is(&tree, i, S("paragraph-properties")) ||
                tree_is(&tree, i, S("text-properties")))) {
            /* Flattening only reads supported properties. */
        } else if (tree_is(&tree, parent, S("paragraph-properties")) &&
            tree_is(&tree, i, S("tab-stops"))) {
        } else if (tree_is(&tree, parent, S("tab-stops")) &&
            tree_is(&tree, i, S("tab-stop")) && n->first == NO_NODE) {
        } else if (parent == text && (tree_is(&tree, i, T("p")) ||
                tree_is(&tree, i, T("h")))) {
            if (++blocks > CLIP_BLOCKS)
                goto done;
        } else if (tree_is(&tree, parent, T("p")) || tree_is(&tree, parent, T("h")) ||
            tree_is(&tree, parent, T("span"))) {
            if (tree_is(&tree, i, T("span")))
                continue;
            if (n->first != NO_NODE)
                goto done;
            if (tree_is(&tree, i, T("s"))) {
                const char *v = xml_attr(n, T("c"));
                char *end;
                unsigned long count = v ? strtoul(v, &end, 10) : 1;
                if ((v && (end == v || *end)) || count == 0 || count > CLIP_GLYPHS)
                    goto done;
                bytes += count;
            } else if (tree_is(&tree, i, T("tab")) || tree_is(&tree, i, T("line-break")))
                bytes++;
            else
                goto done;
            if (bytes > CLIP_GLYPHS * 4u)
                goto done;
        } else
            goto done;
    }
    ok = root != NO_NODE && auto_node != NO_NODE && text != NO_NODE && blocks != 0;
done:
    tree_free(&tree);
    if (!ok)
        err("Invalid, unsupported or oversized shared clipboard fragment");
    return ok;
}

/* Cache a run by its source paragraph style and inline path. The source
 * document remains alive until conversion finishes. */
typedef struct {
    const char *para_style;
    unsigned path, mapped;
    int para;
    char *name;
} Mapping;

static Mapping *map_style(Doc *dst, Doc *src, const Block *b, unsigned path,
    int para, Mapping *map, size_t *count, int *approx)
{
    size_t i;
    Mapping *m;
    Buf open = {0};
    for (i = 0; i < *count; i++)
        if (map[i].para == para && map[i].path == path &&
            !strcmp(map[i].para_style, b->style))
            return &map[i];
    if (*count >= CLIP_STYLES) {
        err("Shared clipboard has too many distinct formatting runs");
        return NULL;
    }
    m = &map[(*count)++];
    memset(m, 0, sizeof *m);
    m->para = para;
    m->path = path;
    m->para_style = b->style;
    m->name = style_transfer(dst, src, b, path, para, approx);
    if (!para) {
        str(&open, "<text:span xmlns:text=\"" NS_TXT "\" text:style-name=\"");
        escxml(&open, m->name);
        str(&open, "\">");
        m->mapped = pathadd(dst, 0, open.s, "</text:span>", m->name);
        free(open.s);
    }
    return m;
}

static int convert(Doc *dst, Doc *src, size_t first, size_t start, size_t last,
    size_t end, Clip *clip, int plain, int portable)
{
    size_t i, j, count = 0, total = 0, paragraphs = 0;
    Mapping *map = xmalloc(CLIP_STYLES * sizeof *map);
    int ok = 0, source_plain = src->plain && !doc_text_loss(src);
    /* Bound allocations before projecting the selection, and protect atoms. */
    for (i = first; i <= last; i++) {
        Block *b = &src->b[i];
        size_t a = i == first ? start : 0, z = i == last ? end : b->n;
        if (b->hidden)
            continue;
        if (b->ro || b->invisible || a > z || z > b->n ||
            paragraphs == CLIP_BLOCKS || z - a > CLIP_GLYPHS - total) {
            err("Shared clipboard selection is protected or too large");
            goto done;
        }
        for (j = a; j < z; j++)
            if (path_atom(src, b->g[j].path)) {
                err("Shared clipboard does not copy protected inline objects");
                goto done;
            }
        total += z - a;
        paragraphs++;
    }
    if (!paragraphs) {
        err("Shared clipboard empty");
        goto done;
    }
    clip->b = xmalloc(paragraphs * sizeof *clip->b);
    for (i = first; i <= last; i++) {
        Block *b = &src->b[i], *out;
        Mapping *m;
        size_t a = i == first ? start : 0, z = i == last ? end : b->n;
        unsigned prev = (unsigned) - 1, mapped = 0;
        int bare = !*b->style && (portable || source_plain);
        if (b->hidden)
            continue;
        out = &clip->b[clip->count++];
        *out = new_block(NULL);
        if (!plain && !bare) {
            m = map_style(dst, src, b, 0, 1, map, &count, &clip->approx);
            if (!m)
                goto done;
            free(out->style);
            out->style = xs(m->name);
        }
        out->heading = plain ? 0 : b->heading;
        if (b->list != NO_NODE || b->table != NO_NODE)
            clip->approx = 1;
        glyph_insert(out, 0, b->g ? b->g + a : NULL, z - a);
        for (j = 0; j < out->n; j++) {
            unsigned p = out->g[j].path;
            if (p != prev) {
                prev = p;
                mapped = 0;
                if (!plain && (!bare || p)) {
                    m = map_style(dst, src, b, p, 0, map, &count, &clip->approx);
                    if (!m)
                        goto done;
                    mapped = m->mapped;
                }
            }
            out->g[j].path = mapped;
        }
        clip->glyphs += out->n;
    }
    ok = 1;
done:
    for (i = 0; i < count; i++)
        free(map[i].name);
    free(map);
    if (!ok)
        shared_clip_free(clip);
    return ok;
}

int shared_clip_copy(Doc *src, size_t first, size_t start, size_t last,
    size_t end, size_t *glyphs, int *approx)
{
    Doc fragment = {0};
    Clip clip = {0};
    Buf xml = {0};
    size_t i;
    int ok = 0;
    if (!doc_parse(&fragment, xs(empty_xml), strlen(empty_xml), NULL, 0))
        goto done;
    if (!convert(&fragment, src, first, start, last, end, &clip, 0, 0))
        goto done;
    /* The empty template has a synthesized editing paragraph. Replace it
       with the portable blocks; then use the normal ODF serializer. */
    for (i = 0; i < fragment.n; i++)
        block_free(&fragment.b[i]);
    fragment.n = 0;
    for (i = 0; i < clip.count; i++) {
        Block b = block_copy(&clip.b[i]);
        b.parent = fragment.body_node;
        doc_insert(&fragment, fragment.n, b);
        doc_restyle(&fragment, fragment.n - 1, b.style, b.heading);
    }
    doc_xml(&fragment, &xml);
    if (!fragment_valid(&xml) || !clip_write(&xml))
        goto done;
    *glyphs = clip.glyphs;
    *approx = clip.approx;
    ok = 1;
done:
    free(xml.s);
    shared_clip_free(&clip);
    doc_free(&fragment);
    return ok;
}

int shared_clip_load(Doc *dst, Clip *clip, int plain)
{
    Doc fragment = {0};
    Buf xml = {0};
    int ok = 0;
    if (!clip_read(&xml) || !fragment_valid(&xml))
        goto done;
    {
        char *data = xml.s;
        xml.s = NULL;
        if (!doc_parse(&fragment, data, xml.n, NULL, 0))
            goto done;
    }
    if (!fragment.n || fragment.n > CLIP_BLOCKS || fragment.tracked) {
        err("Unsupported shared clipboard fragment");
        goto done;
    }
    ok = convert(dst, &fragment, 0, 0, fragment.n - 1,
        fragment.b[fragment.n - 1].n, clip, plain, 1);
done:
    free(xml.s);
    doc_free(&fragment);
    return ok;
}
