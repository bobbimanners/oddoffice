#ifndef ODD_SUITE_H
#define ODD_SUITE_H
#include <stddef.h>
/* Shared preferences are read before the application preferences. */
void suite_config_path(char *out, size_t cap);
typedef struct {
    const char *name;
    int action;
    const char *defaults;
    int keys[12];
} SuiteBinding;
void suite_defaults(SuiteBinding *b, int n);
int suite_bind(SuiteBinding *b, int n, const char *name, const char *spec);
int suite_dispatch(const SuiteBinding *b, int n, int key);
void suite_print(const SuiteBinding *b, int n);
void suite_shortcut(const SuiteBinding *b, int n, int action, char *out, size_t cap);
void suite_keyname(int key, char *out, size_t cap);
#endif
