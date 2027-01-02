/* vCard 3.0 property storage. Keep untouched physical lines byte-for-byte,
* including groups, parameters, folding and opaque vendor extensions. */
#define _POSIX_C_SOURCE 200809L
#include "card.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>

static void *alloc(void *p, size_t n)
{
    p = realloc(p, n ? n : 1);
    if (!p) {
        perror("realloc");
        exit(2);
    }
    return p;
}

char *copyn(const char *s, size_t n)
{
    char *p = alloc(NULL, n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

char *copystr(const char *s)
{
    return copyn(s, strlen(s));
}

void add(Buf *b, const char *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2 + 64;
        b->s = alloc(b->s, b->cap);
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}

void str(Buf *b, const char *s)
{
    add(b, s, strlen(s));
}

/* Bounded file input. */
char *readfile(const char *path)
{
    FILE *f;
    struct stat st;
    char *s;
    size_t n;
    int fd;
    fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return NULL;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > 16 * 1024 * 1024) {
        close(fd);
        return NULL;
    }
    f = fdopen(fd, "rb");
    if (!f) {
        close(fd);
        return NULL;
    }
    s = alloc(NULL, (size_t) st.st_size + 1);
    n = fread(s, 1, (size_t) st.st_size, f);
    if (n != (size_t) st.st_size || memchr(s, 0, n) || fgetc(f) != EOF || ferror(f)) {
        free(s);
        s = NULL;
    } else s[n] = 0;
    fclose(f);
    return s;
}

/* Owned property storage. */
static void prop_free(Property *p)
{
    free(p->head);
    free(p->name);
    free(p->value);
    free(p->raw);
}

void card_free(Card *c)
{
    int i;
    for (i = 0; i < c->n; i++) prop_free(c->p + i);
    free(c->p);
    free(c->original);
    memset(c, 0, sizeof * c);
}

static char *name_of(const char *head)
{
    const char *s = head, * e = head + strcspn(head, ";"), * p;
    for (p = head; p < e; p++) if (*p == '.') s = p + 1;
    return copyn(s, e - s);
}

static Property *append(Card *c, const char *h, const char *v)
{
    Property *p;
    c->p = alloc(c->p, (c->n + 1) * sizeof * p);
    p = c->p + c->n++;
    p->head = copystr(h);
    p->name = name_of(h);
    p->value = copystr(v);
    p->raw = NULL;
    return p;
}

void card_add(Card *c, const char *h, const char *v)
{
    /* Insert before END:VCARD, if present. */
    Property *p = append(c, h, v), tmp;
    if (c->n > 1 && !strcasecmp(p[-1].name, "END")) {
        tmp = p[-1];
        p[-1] = * p;
        *p = tmp;
    }
}

void card_set(Property *p, const char *v)
{
    if (!strcmp(p->value, v)) return;
    free(p->value);
    p->value = copystr(v);
    free(p->raw);
    p->raw = NULL;
}

void card_remove(Card *c, int i)
{
    prop_free(c->p + i);
    memmove(c->p + i, c->p + i + 1, (c->n - i - 1) * sizeof * c->p);
    c->n--;
}

const char *card_get(const Card *c, const char *key)
{
    int i;
    for (i = 0; i < c->n; i++) if (!strcasecmp(c->p[i].name, key)) return c->p[i].value;
    return "";
}

/* Parsing physical and logical vCard lines. */
static int logical(Card *c, Buf *b, const char *start, const char *end)
{
    char *p;
    int quoted = 0;
    Property *prop;
    if (!b->n) return 0;
    for (p = b->s; * p; p++) {
        if (*p == '"') quoted = !quoted;
        else if (*p == ':' && !quoted) break;
    }
    if (*p != ':' || p == b->s) return 0;
    *p = 0;
    prop = append(c, b->s, p + 1);
    prop->raw = copyn(start, end - start);
    return 1;
}

int card_parse(Card *c, const char *s)
{
    const char *p = s, * start = s, * e, * next;
    Buf b =  { 0 };
    int n = 0, i, ok = 0;
    memset(c, 0, sizeof * c);
    while (*p) {
        e = strchr(p, '\n');
        next = e ? e + 1 : p + strlen(p);
        if (!e) e = next;
        if (e > p && e[-1] == '\r') e--;
        if ((*p == ' ' || * p == '\t') && n) add( &b, p + 1, e - p - 1);
        else {
            if (n && !logical(c, &b, start, p)) goto done;
            b.n = 0;
            start = p;
            n++;
            add( &b, p, e - p);
        }
        p = next;
    }
    if (n && !logical(c, &b, start, p)) goto done;
    if (c->n < 3 || strcasecmp(c->p[0].head, "BEGIN") || strcasecmp(c->p[0].value, "VCARD") || strcasecmp(c->p[c->n - 1].head, "END") || strcasecmp(c->p[c->n - 1].value, "VCARD")) goto done;
    for (i = 1; i < c->n - 1; i++) if (!strcasecmp(c->p[i].name, "BEGIN") || !strcasecmp(c->p[i].name, "END")) goto done;
    if (strcmp(card_get(c, "VERSION"), "3.0") && strcmp(card_get(c, "VERSION"), "4.0")) goto done;
    c->original = copystr(s);
    ok = 1;
    done : free(b.s);
    if (!ok) card_free(c);
    return ok;
}
/* For display/search only. Keep original escaping for editing structured data. */

char *card_text(const char *s)
{
    Buf b =  { 0 };
    char ch;
    for (; * s; s++) {
        ch = * s;
        if (ch == '\\' && s[1]) {
            ch = *++ s;
            if (ch == 'n' || ch == 'N') ch = '\n';
        }
        add( &b, &ch, 1);
    }
    return b.s ? b.s : copystr("");
}
/* Split only unescaped semicolons; preserve each original component verbatim.
* A backslash quotes the following byte (including another backslash). */

/* Structured values and escaping. */
void card_parts(CardParts * parts, const char *s, int minimum)
{
    const char *start = s, * p = s;
    memset(parts, 0, sizeof * parts);
    for (;;) {
        if (*p == '\\' && p[1]) {
            p += 2;
            continue;
        }
        if (*p == ';' || ! * p) {
            parts->v = alloc(parts->v, (parts->n + 1) * sizeof * parts->v);
            parts->v[parts->n++] = copyn(start, p - start);
            if (! * p) break;
            start = p + 1;
        }
        p++;
    } while (parts->n < minimum) {
        parts->v = alloc(parts->v, (parts->n + 1) * sizeof * parts->v);
        parts->v[parts->n++] = copystr("");
    }
}

void card_parts_free(CardParts * parts)
{
    int i;
    for (i = 0; i < parts->n; i++) free(parts->v[i]);
    free(parts->v);
    memset(parts, 0, sizeof * parts);
}

char *card_parts_join(const CardParts * parts)
{
    Buf b =  { 0 };
    int i;
    for (i = 0; i < parts->n; i++) {
        if (i) str( &b, ";");
        str( &b, parts->v[i]);
    }
    return b.s ? b.s : copystr("");
}

char *card_escape(const char *s)
{
    Buf b =  { 0 };
    for (; * s; s++) {
        if (*s == '\r' || * s == '\n') {
            if (*s == '\r' && s[1] == '\n') s++;
            str( &b, "\\n");
        } else {
            if (*s == '\\' || * s == ';' || * s == ',') str( &b, "\\");
            add( &b, s, 1);
        }
    }
    return b.s ? b.s : copystr("");
}

int card_structured(const char *name)
{
    if (!strcasecmp(name, "N")) return 5;
    if (!strcasecmp(name, "ADR")) return 7;
    if (!strcasecmp(name, "ORG")) return 1;
    return 0;
}

static int meaningful(const char *s)
{
    while (*s && isspace((unsigned char) * s)) s++;
    return * s != 0;
}

static void display_part(Buf *b, const char *raw, const char *sep)
{
    char *s = card_text(raw);
    if (meaningful(s)) {
        if (b->n) str(b, sep);
        str(b, s);
    }
    free(s);
}

char *card_display_value(const char *name, const char *value, int multiline)
{
    CardParts p;
    Buf b =  { 0 };
    int i, min = card_structured(name);
    static const int order[] =  { 3, 1, 2, 0, 4 };
    if (!min) return card_text(value);
    card_parts( &p, value, min);
    if (min == 5) {
        for (i = 0; i < 5; i++) display_part( &b, p.v[order[i]], " ");
        for (i = 5; i < p.n; i++) display_part( &b, p.v[i], " ");
    } else if (min == 7) {
        for (i = 0; i < p.n; i++) display_part( &b, p.v[i], multiline ? "\n" : ", ");
    } else {
        for (i = 0; i < p.n; i++) display_part( &b, p.v[i], " / ");
    }
    card_parts_free( &p);
    return b.s ? b.s : copystr("");
}

char *card_display_name(const Card *c)
{
    static const char *keys[] =  { "FN", "N", "ORG", "NICKNAME", "EMAIL", "TEL" };
    char *s;
    unsigned i;
    int j;
    for (i = 0; i < sizeof keys / sizeof * keys; i++) {
        for (j = 0; j < c->n; j++) if (!strcasecmp(c->p[j].name, keys[i]) && card_editable(c->p + j)) {
            s = card_display_value(keys[i], c->p[j].value, 0);
            if (meaningful(s)) return s;
            free(s);
        }
    }
    return copystr("");
}

/* Build a display name without consulting the old FN until all structured
 * sources have been exhausted. Collapse ASCII whitespace in the result;
 * do not alter the source components or embedded UTF-8 characters. */
char *card_regenerated_name(const Card *c)
{
    static const char *keys[] = {"N", "ORG", "FN"};
    char *candidate, *src, *dst;
    unsigned int i;
    int j, pending;
    for (i = 0; i < sizeof keys / sizeof *keys; i++) {
        for (j = 0; j < c->n; j++) {
            const Property *p = c->p + j;
            if (strcasecmp(p->name, keys[i]) || !card_editable(p)) continue;
            candidate = card_display_value(p->name, p->value, 0);
            src = dst = candidate;
            pending = 0;
            while (*src) {
                if (isspace((unsigned char)*src)) pending = dst != candidate;
                else {
                    if (pending) *dst++ = ' ';
                    *dst++ = *src;
                    pending = 0;
                }
                src++;
            }
            *dst = 0;
            if (*candidate) return candidate;
            free(candidate);
        }
    }
    return copystr("");
}

/* Supported editable properties and validation. */
int card_editable(const Property *p)
{
    static const char *names[] =  { "FN", "N", "NICKNAME", "TEL", "EMAIL", "ADR", "ORG", "TITLE", "ROLE", "BDAY", "ANNIVERSARY", "URL", "NOTE", "CATEGORIES", "IMPP" };
    unsigned i;
    /* Encoded values must not be casually rewritten as plain text. */
    const char *q;
    for (q = p->head; * q; q++) if (*q == ';' && !strncasecmp(q + 1, "ENCODING=", 9)) return 0;
    for (i = 0; i < sizeof names / sizeof * names; i++) if (!strcasecmp(p->name, names[i])) return 1;
    return 0;
}

int card_valid(const Card *c)
{
    int i, fn = 0, n = 0, ok;
    char *name;
    for (i = 0; i < c->n; i++) {
        if (!strcasecmp(c->p[i].name, "FN")) fn = 1;
        if (!strcasecmp(c->p[i].name, "N")) n = 1;
    }
    name = card_display_name(c);
    ok = fn && * name && * card_get(c, "UID") && (strcmp(card_get(c, "VERSION"), "3.0") || n);
    free(name);
    return ok;
}

/* Serialization and guarded replacement. */
static void fold(Buf *out, const char *s)
{
    size_t n = strlen(s), take, limit = 75;
    while (n > limit) {
        take = limit;
        while (take && ((unsigned char) s[take] & 0xc0) == 0x80) take--;
        if (!take) take = limit;
        add(out, s, take);
        str(out, "\r\n ");
        s += take;
        n -= take;
        limit = 74;
    }
    add(out, s, n);
    str(out, "\r\n");
}

char *card_write(const Card *c)
{
    Buf out =  { 0 }, line =  { 0 };
    int i;
    for (i = 0; i < c->n; i++) {
        Property *p = c->p + i;
        if (p->raw) {
            str( &out, p->raw);
            if (i < c->n - 1 && out.n && out.s[out.n - 1] != '\n') str( &out, "\r\n");
        } else {
            line.n = 0;
            str( &line, p->head);
            str( &line, ":");
            str( &line, p->value);
            fold( &out, line.s);
        }
    }
    free(line.s);
    return out.s ? out.s : copystr("");
}

int card_save(const char *path, const char *s, const char *expected)
{
    char *tmp, * now;
    size_t n = strlen(path);
    int fd, ok;
    FILE *f;
    struct stat st;
    tmp = alloc(NULL, n + 16);
    sprintf(tmp, "%s.tmp.XXXXXX", path);
    fd = mkstemp(tmp);
    if (fd < 0) {
        free(tmp);
        return 0;
    }
    if (expected && !lstat(path, &st) && S_ISREG(st.st_mode)) fchmod(fd, st.st_mode & 0777);
    f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(tmp);
        free(tmp);
        return 0;
    }
    ok = fwrite(s, 1, strlen(s), f) == strlen(s);
    if (fflush(f) || fsync(fd)) ok = 0;
    if (fclose(f)) ok = 0;
    if (ok && expected) {
        now = readfile(path);
        ok = now && !strcmp(now, expected) && !lstat(path, &st) && S_ISREG(st.st_mode);
        free(now);
        if (ok) ok = rename(tmp, path) == 0;
    } else if (ok) ok = link(tmp, path) == 0;
    /* never overwrite a new card/export */
    unlink(tmp);
    free(tmp);
    return ok;
}

/* Unique identifiers for copies and new cards. */
int card_newid(Card *c, char *uid, size_t cap)
{
    unsigned char b[16];
    int fd, i, found = 0;
    ssize_t n;
    if (cap < 37) return 0;
    fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) return 0;
    n = read(fd, b, sizeof b);
    close(fd);
    if (n != sizeof b) return 0;
    b[6] = (b[6] & 15) | 64;
    b[8] = (b[8] & 63) | 128;
    sprintf(uid, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    for (i = c->n - 1; i >= 0; i--) {
        if (!strcasecmp(c->p[i].name, "UID")) {
            if (found) card_remove(c, i);
            else {
                card_set(c->p + i, uid);
                found = 1;
            }
        } else if (!strcasecmp(c->p[i].name, "REV")) card_remove(c, i);
    }
    if (!found) card_add(c, "UID", uid);
    return 1;
}
