#ifndef LAYOUT_H
#define LAYOUT_H
typedef struct {
    int id, first, last, lane, lanes, group;
} Block;
void lanes(Block *, int);
#endif
