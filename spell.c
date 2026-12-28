/* Optional local spell checking. No external program, daemon or dictionary
 * is bundled. A plain UTF-8 one-word-per-line file supplies the lexicon. */
#include "spell.h"
#include <wchar.h>
#include <wctype.h>
#define DICT_LIMIT (4u * 1024u * 1024u)
#define WORD_LIMIT 300000u

int spell_letter(uint32_t c)
{
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
        return 1;
    /* Latin-1 remains usable even on old C-locale console systems. */
    if ((c >= 0xc0 && c <= 0xd6) || (c >= 0xd8 && c <= 0xf6) ||
            (c >= 0xf8 && c <= 0xff))
        return 1;
    return c > 127 && (uint32_t)(wint_t)c == c && iswalpha((wint_t)c);
}

int spell_apostrophe(uint32_t c)
{
    return c == '\'' || c == 0x2019;
}

static uint32_t spell_lower(uint32_t c)
{
    if ((c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xd6) ||
            (c >= 0xd8 && c <= 0xde))
        return c + 32;
    if ((uint32_t)(wint_t)c == c)
        return (uint32_t)towlower((wint_t)c);
    return c;
}

/* Simple case-folding and apostrophe normalisation. Reject nonwords rather
 * than quietly treating arbitrary dictionary records as valid tokens. */
char *spell_key(const char *word)
{
    Buf key = {0};
    size_t i = 0, n = strlen(word);
    int previous = 0;
    if (!n || n > SPELL_WORD_MAX)
        return NULL;
    while (i < n) {
        uint32_t c = utfget(word, n, &i);
        if (spell_apostrophe(c) && previous && i < n) {
            utfput(&key, '\'');
            previous = 0;
        } else if (spell_letter(c)) {
            utfput(&key, spell_lower(c));
            previous = 1;
        } else
            goto bad;
    }
    if (!previous || key.n > SPELL_WORD_MAX)
        goto bad;
    return key.s;
bad:
    free(key.s);
    return NULL;
}

static int compare(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

void spell_free(SpellDict *dict)
{
    free(dict->words.s);
    free(dict->index);
    memset(dict, 0, sizeof *dict);
}

static int dict_line(SpellDict *dict, size_t **offset, size_t *cap, char *line)
{
    char *key = spell_key(line);
    if (!key)
        return 1; /* blank, comment, affix record or unsupported token */
    if (dict->count >= WORD_LIMIT || dict->words.n + strlen(key) + 1 > DICT_LIMIT) {
        free(key);
        return 0;
    }
    if (dict->count == *cap) {
        *cap = *cap ? *cap * 2 : 1024;
        *offset = xrealloc(*offset, *cap * sizeof **offset);
    }
    (*offset)[dict->count++] = dict->words.n;
    add(&dict->words, key, strlen(key) + 1);
    free(key);
    return 1;
}

/* Load once per spelling session. Limit input and retained size separately;
 * a bad, huge or nonregular file is not a partially trusted dictionary. */
int spell_load(SpellDict *dict, const char *path)
{
    static const char *defaults[] = {"/usr/share/dict/words", "/usr/dict/words"};
    struct stat st;
    FILE *f = NULL;
    size_t *offset = NULL, cap = 0, n = 0, bytes = 0, i, unique;
    char line[SPELL_WORD_MAX + 2];
    int c, skip = 0, ok = 1;
    memset(dict, 0, sizeof *dict);
    if (!path || !*path || !strcmp(path, "auto")) {
        for (i = 0; i < sizeof defaults / sizeof defaults[0]; i++)
            if (stat(defaults[i], &st) == 0 && S_ISREG(st.st_mode) &&
                    (f = fopen(defaults[i], "rb")) != NULL)
                break;
        if (!f) {
            err("No word list. Set spell_dictionary in preferences.");
            return 0;
        }
    } else if (stat(path, &st) == 0 && S_ISREG(st.st_mode))
        f = fopen(path, "rb");
    if (!f) {
        err("Cannot read spelling word list: %s", path);
        return 0;
    }
    if (st.st_size < 0 || st.st_size > (off_t)DICT_LIMIT) {
        err("Spelling word list exceeds 4 MiB limit");
        fclose(f);
        return 0;
    }
    /* Read complete lines, accepting CRLF and a final unterminated line. */
    while ((c = fgetc(f)) != EOF) {
        if (++bytes > DICT_LIMIT) {
            ok = 0;
            break;
        }
        if (c == '\n') {
            if (n && line[n - 1] == '\r')
                n--;
            line[n] = 0;
            if (!skip && !dict_line(dict, &offset, &cap, line)) {
                ok = 0;
                break;
            }
            n = 0;
            skip = 0;
        } else if (!c || n == sizeof line - 1)
            skip = 1;
        else if (!skip)
            line[n++] = (char)c;
    }
    if (ok && !skip && n) {
        if (line[n - 1] == '\r')
            n--;
        line[n] = 0;
        ok = dict_line(dict, &offset, &cap, line);
    }
    if (ferror(f))
        ok = 0;
    fclose(f);
    if (!ok || !dict->count) {
        err(ok ? "Spelling word list contains no usable words" :
                "Spelling word list unreadable or exceeds size limit");
        free(offset);
        spell_free(dict);
        return 0;
    }
    dict->index = xmalloc(dict->count * sizeof *dict->index);
    for (i = 0; i < dict->count; i++)
        dict->index[i] = dict->words.s + offset[i];
    free(offset);
    qsort(dict->index, dict->count, sizeof *dict->index, compare);
    unique = 1;
    for (i = 1; i < dict->count; i++)
        if (strcmp(dict->index[unique - 1], dict->index[i]))
            dict->index[unique++] = dict->index[i];
    dict->count = unique;
    return 1;
}

int spell_has(const SpellDict *dict, const char *key)
{
    size_t a = 0, z = dict->count;
    while (a < z) {
        size_t i = a + (z - a) / 2;
        int order = strcmp(key, dict->index[i]);
        if (!order)
            return 1;
        if (order < 0)
            z = i;
        else
            a = i + 1;
    }
    return 0;
}

static void suggest(const SpellDict *dict, const char *key, const char *candidate,
        char output[SPELL_SUGGESTIONS][SPELL_WORD_MAX + 1], size_t *count)
{
    size_t i;
    if (*count >= SPELL_SUGGESTIONS || !strcmp(key, candidate) ||
            !spell_has(dict, candidate))
        return;
    for (i = 0; i < *count; i++)
        if (!strcmp(output[i], candidate))
            return;
    strcpy(output[(*count)++], candidate);
}

/* One-edit suggestions via binary lookups, not a dictionary-wide distance
 * scan. Transpositions first. This avoids quadratic work on a 486. */
size_t spell_suggest(const SpellDict *dict, const char *key,
        char output[SPELL_SUGGESTIONS][SPELL_WORD_MAX + 1])
{
    char candidate[SPELL_WORD_MAX + 1], c;
    const char *letters = "abcdefghijklmnopqrstuvwxyz'";
    size_t i, j, n = strlen(key), count = 0;
    if (n > 40 || !n)
        return 0;
    for (i = 0; i < n; i++)
        if (!strchr(letters, key[i]))
            return 0; /* lookup is multilingual; suggestions currently Latin ASCII */
    for (i = 0; i + 1 < n && count < SPELL_SUGGESTIONS; i++) {
        strcpy(candidate, key);
        c = candidate[i];
        candidate[i] = candidate[i + 1];
        candidate[i + 1] = c;
        suggest(dict, key, candidate, output, &count);
    }
    for (i = 0; i < n && count < SPELL_SUGGESTIONS; i++) {
        memcpy(candidate, key, i);
        strcpy(candidate + i, key + i + 1);
        suggest(dict, key, candidate, output, &count);
    }
    for (i = 0; i < n && count < SPELL_SUGGESTIONS; i++)
        for (j = 0; letters[j] && count < SPELL_SUGGESTIONS; j++) {
            strcpy(candidate, key);
            candidate[i] = letters[j];
            suggest(dict, key, candidate, output, &count);
        }
    for (i = 0; i <= n && count < SPELL_SUGGESTIONS; i++)
        for (j = 0; letters[j] && count < SPELL_SUGGESTIONS; j++) {
            memcpy(candidate, key, i);
            candidate[i] = letters[j];
            strcpy(candidate + i + 1, key + i);
            suggest(dict, key, candidate, output, &count);
        }
    return count;
}
