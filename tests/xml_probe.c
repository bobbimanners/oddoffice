/* Development-only probe. No reference parser linked into Oddtext. */
#include "../oddtext.h"
static void hex(const char *s)
{
    const unsigned char *p = (const unsigned char *) s;
    for (; * p; p++)
        printf("%02x", (unsigned)*p);
}

int main(void)
{
    Buf b = {0};
    XmlTree t = {0};
    char tmp[4096];
    size_t n, i, j;
    int valid, ok;
    while ((n = fread(tmp, 1, sizeof tmp, stdin)) != 0) {
        add(&b, tmp, n);
        if (b.n > MAX_XML + sizeof tmp)
            break;
    }
    valid = xml_validate(b.s ? b.s : "", b.n);
    ok = tree_parse(&t, 0, "probe.xml", b.s ? b.s : "", b.n);
    printf("%d\t%d\n", ok, valid);
    for (i = 0; i < t.count; i++) {
        XmlNode *x = &t.n[i];
        printf("%d\t%u\t%lu\t%lu\t%lu\t%lu\t%lu\t%d\t", x->kind, x->depth,
                (unsigned long) x->start, (unsigned long) x->open_end, (unsigned long) x->close_start,
                (unsigned long) x->end, (unsigned long) x->na, x->truncated);
        hex(x->name);
        putchar('\t');
        hex(x->value);
        putchar('\n');
        for (j = 0; j < x->na; j++) {
            XmlAttr *a = &x->a[j];
            printf("%lu\t%lu\t", (unsigned long) a->start, (unsigned long) a->end);
            hex(a->name);
            putchar('\t');
            hex(a->value);
            putchar('\n');
        }
    }
    tree_free(&t);
    free(b.s);
    return ferror(stdin) ? 1 : 0;
}
