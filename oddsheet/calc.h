#ifndef ODDSHEET_CALC_H
#define ODDSHEET_CALC_H
/* Private interface between OpenFormula parser and function library. */
#include "sheet.h"
#include <math.h>
#include <float.h>
#include <ctype.h>
#include <errno.h>
#include <strings.h>
#define MAX_DEPTH 64
#define MAX_RANGE 100000
#define MAX_OPS 10000
#define MAX_TEXT 65536
#define MAX_TEXT_TOTAL (1024u*1024u)
enum { V_BLANK, V_NUM, V_TEXT, V_BOOL};
typedef struct {
    int kind;
    double n;
    const char *s;
} Val;
typedef struct {
    int sh, r, c, r2, c2;
} Range;
typedef struct {
    Book *b;
    int sh, row, col, err, depth, level, ops, visits;
    const char *p;
    char **owned;
    size_t no, cap, bytes;
    int pattern_cached, pattern_mode, regex_whole;
    void *regex_cache;
} Parser;
void spaces(Parser *p);
int take(Parser *p, char c);
void bad(Parser *p, int e);
int finite_number(double d);
Val val_num(double n);
Val val_bool(int n);
Val val_text(const char *s);
Val val_blank(void);
Val own_text(Parser *p, Buf *b);
const char *as_text(Parser *p, Val v);
double as_num(Parser *p, Val v);
int val_compare(Val a, Val b, int exact);
Val expr(Parser *p);
int read_range(Parser *p, Range *r);
int range_size(Parser *p, Range *r);
int argument(Parser *p, Range *r, Val *v);
Val calc_cell(Parser *p, int sh, int r, int c);
int skip_arg(Parser *p);
Val calc_function(Parser *p, const char *name);
Val calc_extra(Parser *p, const char *name);
int calc_extra_known(const char *name);
int calc_known(const char *name);
void calc_patterns_free(Parser *p);
#endif
