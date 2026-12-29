#ifndef ODDTEXT_FILELIST_H
#define ODDTEXT_FILELIST_H
typedef struct {
    char *name;
    int dir;
    unsigned long long size;
} FileEntry;
typedef struct {
    FileEntry *v;
    size_t n, cap;
    int truncated;
} FileList;
void filelist_free(FileList *l);
/* On failure keep the previous listing. Never changes process cwd.
 * Filter: 0 = documents, 1 = all regular files, 2 = PNG/JPEG images, 3 = ODS, 4 = CSV/TSV. */
int filelist_load(FileList *l, const char *dir, int all, int hidden, char *error, size_t cap);
char *filelist_resolve(const char *dir, const char *name);
char *filelist_join(const char *dir, const char *name);
char *filelist_dirname(const char *path);
const char *filelist_basename(const char *path);
#endif
