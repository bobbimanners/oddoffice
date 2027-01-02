#ifndef CAL_H
#define CAL_H
#define _POSIX_C_SOURCE 199506L
#define _XOPEN_SOURCE 500
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <ctype.h>
#include <strings.h>
#include "../common/bytebuf.h"
char *dupstr(const char *);
void *grow(void *, size_t);
/* A civil date/time, retaining its original iCalendar time representation.
 * day is relative to 1970-01-01; sec is the time of day. */
typedef struct {
    long day;
    int sec, kind;
    char zone[128];
    int tzref;
} Date;
/* kind: 0 floating/local, 1 UTC, 2 TZID, 3 DATE, -1 invalid */
/* Source file and its original contents; calendar is an index into cals. */
typedef struct {
    char *path, *raw, *name;
    int calendar;
} File;
/* Parsed event; begin/end identify its component in the source file. */
typedef struct {
    int file, begin, end, cancelled, sequence, unsafe, hasend, hasduration;
    char *uid, *title, *location, *notes, *rule, *ex, *rd, *transp, *visibility;
    char *attendees, *reminders;
    int other_alarms;
    Date start, finish, rid;
    long duration;
} Event;
typedef struct {
    char *path, *name;
    int writable, colour;
} Calendar;
/* Expanded occurrence for the display range; original preserves recurrence identity. */
typedef struct {
    int event;
    Date original;
    long day, last;
    int sec, endsec;
    long when;
} Occ;
extern File *files;
extern int nf;
extern Event *events;
extern int ne;
extern Calendar *cals;
extern int nc;
extern Occ *occ;
extern int no;
extern int warnings, default_minutes;
extern char saved_uid[512];
extern char error[256], localzone[128];
extern char conflict_local[512], conflict_disk[512];
long civil(int, int, int);
void ymd(long, int *, int *, int *);
int weekday(long);
int monthdays(int, int);
Date dateparse(const char *, int, const char *);
void datestr(Date, char *);
void daystr(long, char *);
long epoch(Date);
Date localdate(long);
Date today(void);
void zoneinit(const char *);
int load(const char *);
void unload(void);
void expand(long, long);
void history_latest(long, int, long *, int *);
void history_next(long, long *, int *);
int query_next(const char **, const char **, size_t *, int *);
int query_contains(const char *, const char *, size_t);
int query_all(const char *, const char *, const char *, const char *);
int hit(const Occ *, long);
int save_event(int, int, Date, Date, const char *, const char *, const char *, const char *);
int delete_event(int);
/* RECURRENCE-ID is the original slot, not the possibly moved start. */
enum {
    SCOPE_ALL,
    SCOPE_ONE,
    SCOPE_FOLLOWING
};
typedef struct {
    Date start, end;
    const char *title, *location, *notes, *rule, *transp, *visibility, *attendees, *reminders;
} EventChange;
int event_master(int);
int event_instance(int, Date);
int recurrence_restore(int, Date);
int recurrence_rdate(int, Date, int);
char *journal_detail(int);
extern void (*calendar_progress)(void);
Date occurrence_end(const Event *, Date);
int split_tail_rule(int, Date, char *, size_t);
int mutate_event(int, int, int, Date, const EventChange *);
int refresh_appointment(int);
int mutate_reconciled(int, int, int, Date, EventChange *);
int remove_scoped(int, int, Date);
int journal_init(const char *);
int journal_begin(const char *);
int journal_finish(int);
int journal_undo(void);
char **journal_history(int *);
void calendar_readonly_add(const char *);
int valid_reminders(const char *);
int valid_attendees(const char *);
int attendee_email_valid(const char *);
int attendee_display(char *, size_t, const char *);
int save_event_full(int, int, Date, Date, const char *, const char *, const char *, const char *, const char *,
    const char *);
int zonevalid(const char *);
Date zonedate(long, const char *);
Date date_in_zone(long, Date);
Date parsedate(const char *, Date);
Date addminutes(Date, int);
int samewall(Date, Date);
int validrule(const char *);
int recurrence_preview(Date, const char *, int *, Date *);
#endif
