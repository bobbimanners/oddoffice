#include <stdlib.h>
#include "layout.h"

static int compare(const void *x, const void *y)
{
    const Block *a = x, *b = y;
    if (a->first != b->first)
        return a->first - b->first;
    if (a->last != b->last)
        return b->last - a->last;
    return a->id - b->id;
}

/* Round to occupied screen rows. End exclusive, zero-length events still
 * occupy one cell; after quantisation overlapping cells always get lanes. */
/* height and span are passed via the caller's conversion; layout is
 * intentionally independent of terminal output. */
void lanes(Block *v, int n)
{
    int i, j, g, end, num, max, *ends;
    if (n < 1)
        return;
    qsort(v, n, sizeof *v, compare);
    ends = malloc((size_t) n * sizeof *ends);
    if (!ends) {
        for (i = 0; i < n; i++) {
            v[i].lane = i;
            v[i].lanes = n;
            v[i].group = 0;
        }
        return;
    }
    g = 0;
    while (g < n) {
        end = v[g].last;
        for (j = g + 1; j < n && v[j].first < end; j++)
            if (v[j].last > end)
                end = v[j].last;
        max = 0;
        for (i = g; i < j; i++) {
            for (num = 0; num < max; num++)
                if (ends[num] <= v[i].first)
                    break;
            if (num == max)
                max++;
            ends[num] = v[i].last;
            v[i].lane = num;
            v[i].group = g;
        }
        for (i = g; i < j; i++)
            v[i].lanes = max;
        g = j;
    }
    free(ends);
}
