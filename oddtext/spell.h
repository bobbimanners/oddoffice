#ifndef ODDTEXT_SPELL_H
#define ODDTEXT_SPELL_H
#include "oddtext.h"
#define SPELL_WORD_MAX 127
#define SPELL_SUGGESTIONS 3
typedef struct {
    Buf words; /* Packed, NUL-separated words. Index points into this buffer. */
    char **index;
    size_t count;
} SpellDict;
int spell_load(SpellDict *dict, const char *path);
void spell_free(SpellDict *dict);
int spell_letter(uint32_t c);
int spell_apostrophe(uint32_t c);
char *spell_key(const char *word);
int spell_has(const SpellDict *dict, const char *key);
size_t spell_suggest(const SpellDict *dict, const char *key,
        char output[SPELL_SUGGESTIONS][SPELL_WORD_MAX + 1]);
#endif
