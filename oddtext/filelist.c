/* Filesystem paths and directory enumeration for the file chooser. */
#include "odf.h"
#include "filelist.h"
#include <dirent.h>
#include <unistd.h>
#include <strings.h>
#include <errno.h>
#define FILELIST_LIMIT 16384

/* Return the basename portion of a pathname. */
const char *filelist_basename(const char *path)
{
    const char *p = strrchr(path, '/');
    return p ? p + 1 : path;
}

/* Return an allocated directory portion of a pathname. */
char *filelist_dirname(const char *path)
{
    const char *p = strrchr(path, '/');
    if (!p)
        return xs(".");
    if (p == path)
        return xs("/");
    return xn(path, (size_t)(p - path));
}

/* Join a directory and a filename into an allocated pathname. */
char *filelist_join(const char *dir, const char *name)
{
    Buf buffer = {0};
    str(&buffer, dir);
    if (buffer.n && buffer.s[buffer.n - 1] != '/')
        str(&buffer, "/");
    str(&buffer, name);
    return buffer.s;
}

/* Resolve a filename relative to the chooser's directory. */
char *filelist_resolve(const char *dir, const char *name)
{
    Buf buffer = {0};
    const char *home;
    if (*name == '/')
        return xs(name);
    if (name[0] == '~' && (!name[1] || name[1] == '/')) {
        home = getenv("HOME");
        if (!home || !*home)
            return NULL;
        str(&buffer, home);
        str(&buffer, name + 1);
        return buffer.s;
    }
    return filelist_join(dir, name);
}

/* Release the directory listing and its owned strings. */
void filelist_free(FileList *file_list)
{
    size_t i;
    for (i = 0; i < file_list->n; i++)
        free(file_list->v[i].name);
    free(file_list->v);
    memset(file_list, 0, sizeof *file_list);
}

/* Add an entry to the directory listing. */
static void entry(FileList *file_list, const char *name, int dir, unsigned long long size)
{
    FileEntry *v;
    if (file_list->n == file_list->cap) {
        file_list->cap = file_list->cap ? file_list->cap * 2 : 64;
        file_list->v = xrealloc(file_list->v, file_list->cap * sizeof *file_list->v);
    }
    v = &file_list->v[file_list->n++];
    v->name = xs(name);
    v->dir = dir;
    v->size = size;
}

/* Compare directory entries for display ordering. */
static int cmp(const void *left, const void *right)
{
    const FileEntry *entry = left, *y = right;
    int c;
    if (!strcmp(entry->name, ".."))
        return strcmp(y->name, "..") ? -1 : 0;
    if (!strcmp(y->name, ".."))
        return 1;
    if (entry->dir != y->dir)
        return y->dir - entry->dir;
    c = strcasecmp(entry->name, y->name);
    return c ? c : strcmp(entry->name, y->name);
}

/* Read and sort a bounded directory listing for the file chooser. */
int filelist_load(FileList *file_list, const char *dir, int all, int hidden, char *error, size_t cap)
{
    FileList tmp = {0};
    DIR*d = opendir(dir);
    struct dirent*de;
    int fail = 0;
    if (!d) {
        snprintf(error, cap, "Cannot read directory: %s", strerror(errno));
        return 0;
    }
    entry(&tmp, "..", 1, 0);
    for (; ;) {
        struct stat st;
        char *p;
        size_t n;
        int isdir;
        errno = 0;
        de = readdir(d);
        if (!de) {
            fail = errno;
            break;
        }
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        if (!hidden && de->d_name[0] == '.')
            continue;
        p = filelist_join(dir, de->d_name);
        if (!p || stat(p, &st) < 0) {
            free(p);
            continue;
        }
        free(p);
        isdir = S_ISDIR(st.st_mode);
        if (!isdir && !S_ISREG(st.st_mode))
            continue;
        n = strlen(de->d_name);
        if (!isdir && all == 0 && (n < 4 || (strcasecmp(de->d_name + n - 4, ".odt") && strcasecmp(de->d_name + n - 4,
                        ".txt"))))
            continue;
        if (!isdir && all == 2 && !((n >= 4 && (!strcasecmp(de->d_name + n - 4, ".png") || !strcasecmp(de->d_name + n - 4,
                            ".jpg"))) ||
                (n >= 5 && !strcasecmp(de->d_name + n - 5, ".jpeg"))))
            continue;
        if (!isdir && all == 3 && (n < 4 || strcasecmp(de->d_name + n - 4, ".ods")))
            continue;
        if (!isdir && all == 4 && (n < 4 || (strcasecmp(de->d_name + n - 4, ".csv") && strcasecmp(de->d_name + n - 4,
                        ".tsv"))))
            continue;
        if (tmp.n >= FILELIST_LIMIT) {
            tmp.truncated = 1;
            break;
        }
        entry(&tmp, de->d_name, isdir, (unsigned long long) st.st_size);
    }
    closedir(d);
    if (fail) {
        snprintf(error, cap, "Cannot read directory: %s", strerror(fail));
        filelist_free(&tmp);
        return 0;
    }
    qsort(tmp.v, tmp.n, sizeof *tmp.v, cmp);
    filelist_free(file_list);
    *file_list = tmp;
    return 1;
}
