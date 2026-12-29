#ifndef ODDTEXT_TABS_H
#define ODDTEXT_TABS_H
#include "oddtext.h"
#define TAB_MAX 32
#define TAB_KEY NS_STY "|tab-stops"
typedef struct {
    double position;
    int kind, decimal, leader;
    /* L/R/C/D; decimal separator; '.', '-', '_' */
} TabStop;
typedef struct {
    TabStop stop[TAB_MAX];
    size_t count;
    double interval;
} TabSet;
int tabs_parse(const char *spec, TabSet *set);
int tabs_read(XmlTree *tree, size_t node, Buf *spec);
int tabs_emit(Buf *out, const char *spec);
#endif
