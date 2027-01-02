#ifndef ODDPERSON_CARD_H
#define ODDPERSON_CARD_H
#include "../common/bytebuf.h"
typedef struct {
    char *head, *name, *value, *raw;
} Property;
typedef struct {
    Property *p;
    int n;
    char *original;
} Card;
char *copystr(const char *);
char *copyn(const char *, size_t);
char *readfile(const char *);
int card_parse(Card *, const char *);
void card_free(Card *);
void card_add(Card *, const char *, const char *);
void card_set(Property *, const char *);
void card_remove(Card *, int);
const char *card_get(const Card *, const char *);
char *card_text(const char *);
char *card_escape(const char *);
typedef struct {
    char **v; /* original escaped component strings */
    int n;
} CardParts;
void card_parts(CardParts *, const char *, int);
void card_parts_free(CardParts *);
char *card_parts_join(const CardParts *);
int card_structured(const char *);
char *card_display_value(const char *, const char *, int);
char *card_display_name(const Card *);
char *card_regenerated_name(const Card *);
char *card_write(const Card *);
int card_save(const char *, const char *, const char *);
int card_newid(Card *, char *, size_t);
int card_valid(const Card *);
int card_editable(const Property *);
#endif
