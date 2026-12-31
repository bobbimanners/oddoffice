/* Preserve existing package members; replace edited XML parts atomically. */
#include "sheet.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
static const char initial[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><office:document-content xmlns:office=\"" NS_OFF "\" xmlns:table=\"" NS_TABLE "\" xmlns:text=\"" NS_TXT "\" xmlns:of=\"" OFNS "\" office:version=\"1.2\"><office:automatic-styles/><office:body><office:spreadsheet><table:table table:name=\"Sheet1\"><table:table-row><table:table-cell/></table:table-row></table:table></office:spreadsheet></office:body></office:document-content>";
static const char styles[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><office:document-styles xmlns:office=\"" NS_OFF "\" xmlns:style=\"" NS_STY "\" office:version=\"1.2\"><office:styles/><office:automatic-styles/><office:master-styles/></office:document-styles>";
static const char manifest[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><manifest:manifest xmlns:manifest=\"" NS_MAN "\" manifest:version=\"1.2\"><manifest:file-entry manifest:full-path=\"/\" manifest:version=\"1.2\" manifest:media-type=\"" ODSMIME "\"/><manifest:file-entry manifest:full-path=\"content.xml\" manifest:media-type=\"text/xml\"/><manifest:file-entry manifest:full-path=\"styles.xml\" manifest:media-type=\"text/xml\"/></manifest:manifest>";
static int unchanged(Book *b)
{
    struct stat st;
    if (!b->existing)
        return 1;
    if (lstat(b->path, &st) < 0 || !S_ISREG(st.st_mode) || st.st_dev != b->st.st_dev || st.st_ino != b->st.st_ino ||
        st.st_size != b->st.st_size || st.st_mtime != b->st.st_mtime || st.st_ctime != b->st.st_ctime
#if defined(__linux__) && defined(__GLIBC__) && (__GLIBC__>2 || (__GLIBC__==2 && __GLIBC_MINOR__>=12))
        || st.st_mtim.tv_nsec != b->st.st_mtim.tv_nsec || st.st_ctim.tv_nsec != b->st.st_ctim.tv_nsec
#endif
       ) {
        err("Original changed externally; refusing to overwrite");
        return 0;
    }
    return 1;
}

int book_open(Book *b, const char *path)
{
    Buf xml = {0}, stylexml = {0};
    int ok = 0;
    struct stat st;
    ProfileSample sample;
    if (!path)
        return book_parse(b, initial, strlen(initial)) && tree_parse(&b->styles, 0, "styles.xml", styles,
            strlen(styles));
    b->path = odf_absolute(path);
    if (!b->path)
        return 0;
    if (lstat(b->path, &st) < 0) {
        if (errno != ENOENT) {
            err("Cannot access file: %s", strerror(errno));
            return 0;
        }
        return book_parse(b, initial, strlen(initial)) && tree_parse(&b->styles, 0, "styles.xml", styles,
            strlen(styles));
    }
    if (!S_ISREG(st.st_mode)) {
        err("Not a regular file (symlinks are not followed)");
        return 0;
    }
    profile_start(&sample);
    if (!odf_package_ok(b->path, ODSMIME, "ODS"))
        goto done;
    profile_end(&sample, "package_check");
    profile_start(&sample);
    if (!odf_extract(b->path, "content.xml", &xml))
        goto done;
    profile_end(&sample, "content_extract");
    profile_start(&sample);
    if (!book_parse(b, xml.s, xml.n))
        goto done;
    profile_end(&sample, "content_parse_index");
    profile_start(&sample);
    if (odf_extract(b->path, "styles.xml", &stylexml)) {
        if (!tree_parse(&b->styles, 0, "styles.xml", stylexml.s, stylexml.n) || b->styles.limited)
            tree_free(&b->styles);
    }
    profile_end(&sample, "styles_extract_parse");
    b->st = st;
    b->existing = 1;
    ok = 1;
done:
    free(xml.s);
    free(stylexml.s);
    return ok;
}

static int save_to(Book *b, const char *recovery, const char *saveas)
{
    char dir[] = "/tmp/oddsheet-XXXXXX";
    Buf xml = {0}, archive = {0}, tmp = {0}, meta = {0}, verify = {0};
    struct stat st;
    int stage = 0, fd = -1, ok = 0, unsupported = 0;
    char *add_mime[] = {"zip", "-q", "-X", "-0", "archive.odt", "mimetype", NULL};
    char *add_new[] = {"zip", "-q", "-X", "archive.odt", "content.xml", "styles.xml", "META-INF/manifest.xml",
        NULL};
    char *del_old[] = {"zip", "-q", "-d", "archive.odt", "content.xml", NULL};
    char *del_styles[] = {"zip", "-q", "-d", "archive.odt", "styles.xml", NULL};
    char *add_styles[] = {"zip", "-q", "-X", "archive.odt", "styles.xml", NULL};
    char *add_content[] = {"zip", "-q", "-X", "archive.odt", "content.xml", NULL};
    if (!b->path && !recovery && !saveas) {
        err("Choose a filename first");
        return 0;
    }
    if (!unchanged(b))
        return 0;
    if (!b->dirty && b->existing && !saveas && !recovery) {
        err("No changes");
        return 1;
    }
    if (!book_refresh_cache(b, &xml, &unsupported) || xml.n > MAX_XML || !xml_validate(xml.s, xml.n)) {
        err("Invalid or oversized generated XML; file untouched");
        goto done;
    }
    if (!mkdtemp(dir)) {
        err("Cannot create staging directory");
        goto done;
    }
    stage = 1;
    fmt(&archive, "%s/archive.odt", dir);
    if (!odf_putfile(dir, "content.xml", xml.s, xml.n))
        goto done;
    if (b->styles_dirty && (!b->styles.raw[0] || !xml_validate(b->styles.raw[0], b->styles.len[0]) || !odf_putfile(dir,
                "styles.xml", b->styles.raw[0], b->styles.len[0])))
        goto done;
    if (b->existing) {
        fd = open(archive.s, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd < 0 || !odf_copyto(b->path, fd)) {
            err("Cannot stage original archive");
            goto done;
        }
        if (close(fd) < 0) {
            fd = -1;
            err("Cannot close archive");
            goto done;
        }
        fd = -1;
        if (!odf_child(dir, del_old, NULL) || !odf_child(dir, add_content, NULL))
            goto done;
        if (b->styles_dirty && (!odf_child(dir, del_styles, NULL) || !odf_child(dir, add_styles, NULL)))
            goto done;
    } else {
        fmt(&meta, "%s/META-INF", dir);
        if (mkdir(meta.s, 0700) < 0 || !odf_putfile(dir, "mimetype", ODSMIME, strlen(ODSMIME)) || (!b->styles_dirty &&
                !odf_putfile(dir, "styles.xml", styles, strlen(styles))) || !odf_putfile(dir, "META-INF/manifest.xml", manifest,
                strlen(manifest)) || !odf_child(dir, add_mime, NULL) || !odf_child(dir, add_new, NULL))
            goto done;
    }
    if (!odf_extract(archive.s, "content.xml", &verify) || verify.n != xml.n || memcmp(verify.s, xml.s,
            xml.n)) {
        err("ZIP verification failed; file untouched");
        goto done;
    }
    if (b->styles_dirty) {
        free(verify.s);
        memset(&verify, 0, sizeof verify);
        if (!odf_extract(archive.s, "styles.xml", &verify) || verify.n != b->styles.len[0] || memcmp(verify.s,
                b->styles.raw[0], verify.n)) {
            err("Styles ZIP verification failed; file untouched");
            goto done;
        }
    }
    fmt(&tmp, "%s.oddsheet-XXXXXX", saveas ? saveas : recovery ? recovery : b->path);
    fd = mkstemp(tmp.s);
    if (fd < 0 || !odf_copyto(archive.s, fd) || (!recovery && b->existing && fchmod(fd, b->st.st_mode&0777) < 0) ||
        fsync(fd) < 0) {
        err("Cannot write destination: %s", strerror(errno));
        goto done;
    }
    if (close(fd) < 0) {
        fd = -1;
        err("Cannot close destination");
        goto done;
    }
    fd = -1;
    if (!unchanged(b))
        goto done;
    if (recovery) {
        if (rename(tmp.s, recovery) < 0) {
            err("Cannot install recovery copy");
            goto done;
        }
        ok = 1;
        err("Recovery copy saved");
        goto done;
    }
    if (saveas) {
        if (link(tmp.s, saveas) < 0) {
            err("Cannot install new destination: %s", strerror(errno));
            goto done;
        }
    } else if (b->existing) {
        if (rename(tmp.s, b->path) < 0) {
            err("Cannot replace destination: %s", strerror(errno));
            goto done;
        }
    } else if (link(tmp.s, b->path) < 0) {
        err("Cannot install new destination: %s", strerror(errno));
        goto done;
    }
    if (stat(saveas ? saveas : b->path, &st) < 0) {
        err("Saved but cannot stat destination");
        goto done;
    }
    if (saveas) {
        free(b->path);
        b->path = xs(saveas);
    }
    b->st = st;
    b->existing = 1;
    b->dirty = b->styles_dirty = 0;
    ok = 1;
    if (!book_parse(b, xml.s, xml.n)) {
        err("Saved, but could not reload XML index");
        goto done;
    }
    if (unsupported)
        err("Saved; %d formula run(s) retain potentially stale cached results", unsupported);
    else
        err("Saved");
done:
    if (fd >= 0)
        close(fd);
    if (tmp.s)
        unlink(tmp.s);
    if (stage)
        odf_cleanup(dir);
    free(xml.s);
    free(archive.s);
    free(tmp.s);
    free(meta.s);
    free(verify.s);
    return ok;
}

int book_save(Book *b)
{
    return save_to(b, NULL, NULL);
}

int book_recovery(Book *b, const char *path)
{
    return save_to(b, path, NULL);
}

int book_save_as(Book *b, const char *path)
{
    char *abs = odf_absolute(path);
    int ok;
    if (!abs)
        return 0;
    ok = save_to(b, NULL, abs);
    free(abs);
    return ok;
}
