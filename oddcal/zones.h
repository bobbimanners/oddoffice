#ifndef ZONES_H
#define ZONES_H
typedef struct {
    char *id, *label, *tags;
    int recent;
} Zone;
extern Zone *zones;
extern int nzones;
void zones_init(void);
int zones_match(int, const char *);
void zones_remember(const char *);
int zones_resolve(const char *, char *);
void zones_label(int, Date, char *, size_t);
#endif
