/* Command-line entry point and dispatch. */
#include "oddtext.h"
#include "ui.h"
#include <locale.h>
#include <unistd.h>

/* Parse command-line options and dispatch the editor or a document utility. */
int main(int argc, char **argv)
{
    Doc doc;
    const char *file = NULL;
    int dump = 0, ok;
    setlocale(LC_CTYPE, "");
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        puts("Oddtext 0.9.9pl9");
        return 0;
    }
    if (argc > 1 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        puts("Oddtext 0.9.9pl9 - terminal ODT structure editor\n"
            "Usage: oddtext [file.odt|file.txt]\n"
            "       oddtext --dump file.odt\n"
            "       oddtext --text file.odt|file.txt\n"
            "       oddtext --postscript file.odt|file.txt\n"
            "       oddtext --pdf file.odt|file.txt\n"
            "       oddtext --html file.odt|file.txt\n"
            "       oddtext --markdown file.odt|file.txt\n"
            "       oddtext --diagnostics file.odt|file.txt\n"
            "       oddtext --tree file.odt\n"
            "       oddtext --check file.odt\n"
            "       oddtext --xml file.odt [member]\n"
            "       oddtext --recover-text file.odt\n"
            "       oddtext --recoveries\n"
            "Open ODT or UTF-8 text, or create a new document. Alt-H for help.\n"
            "       oddtext --default-config\n"
            "       oddtext --keybindings");
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--default-config") || !strcmp(argv[1], "--keybindings"))) {
        UiConfig c;
        if (!strcmp(argv[1], "--default-config"))
            ui_defaults(&c);
        else
            ui_load(&c);
        ui_print(&c);
        if (*c.warning)
            fprintf(stderr, "%s\n", c.warning);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "--check"))
        return argc == 3 ? package_check(argv[2]) : 2;
    if (argc >= 2 && !strcmp(argv[1], "--tree"))
        return argc == 3 ? package_tree(argv[2]) : 2;
    if (argc >= 2 && !strcmp(argv[1], "--xml"))
        return argc == 3 || argc == 4 ? package_raw(argv[2], argc == 4 ? argv[3] : NULL) : 2;
    if (argc == 2 && !strcmp(argv[1], "--recoveries"))
        return recovery_list();
    if (argc >= 2 && !strcmp(argv[1], "--recover-text"))
        return argc == 3 ? package_recover(argv[2]) : 2;
    if (argc > 1 && (!strcmp(argv[1], "--dump") || !strcmp(argv[1], "--text") || !strcmp(argv[1], "--postscript") ||
            !strcmp(argv[1], "--pdf") || !strcmp(argv[1], "--html") || !strcmp(argv[1], "--markdown") || !strcmp(argv[1],
                "--diagnostics"))) {
        dump = !strcmp(argv[1], "--diagnostics") ? 7 : !strcmp(argv[1], "--markdown") ? 6 : !strcmp(argv[1],
            "--html") ? 5 : !strcmp(argv[1], "--pdf") ? 4 : !strcmp(argv[1], "--postscript") ? 3 : !strcmp(argv[1],
            "--text") ? 2 : 1;
        argv++;
        argc--;
    }
    if (argc > 2 || (dump && argc != 2)) {
        fputs("Usage: oddtext [file.odt|file.txt]\n", stderr);
        return 2;
    }
    if (argc == 2)
        file = argv[1];
    if (!dump && file)
        busy_begin("Loading document", 0);
    ok = doc_load(&doc, file);
    if (!dump && file)
        busy_end();
    if (!ok) {
        fprintf(stderr, "Oddtext: %s\n", error_msg);
        doc_free(&doc);
        return 1;
    }
    if (dump >= 2 && !doc.existing && !doc.text_existing) {
        err("Input file does not exist");
        ok = 0;
    } else if (dump == 3 || dump == 4) {
        unsigned warnings = 0;
        Buf out = {0};
        ok = dump == 4 ? doc_pdf(&doc, STDOUT_FILENO, &warnings) : doc_postscript(&doc, stdout, &warnings);
        postscript_warnings(warnings, &out);
        if (out.n)
            fprintf(stderr, "Oddtext PostScript: %s\n", out.s);
        free(out.s);
    } else if (dump == 7) {
        Buf out = {0};
        ok = doc_diagnostics(&doc, &out);
        if (ok && fwrite(out.s, 1, out.n, stdout) != out.n) {
            err("Cannot write diagnostics");
            ok = 0;
        }
        free(out.s);
    } else if (dump == 5 || dump == 6) {
        Buf out = {0}, warning = {0};
        unsigned flags = 0;
        doc_markup(&doc, &out, dump == 6, &flags);
        ok = !out.n || fwrite(out.s, 1, out.n, stdout) == out.n;
        free(out.s);
        markup_warnings(flags, &warning);
        if (warning.n)
            fprintf(stderr, "Oddtext export: %s\n", warning.s);
        free(warning.s);
        if (!ok)
            err("Cannot write markup output");
    } else if (dump == 2) {
        Buf out = {0};
        doc_text(&doc, &out, 0);
        ok = !out.n || fwrite(out.s, 1, out.n, stdout) == out.n;
        free(out.s);
        if (!ok)
            err("Cannot write text output");
    } else if (dump) {
        size_t i, j;
        for (i = 0; i < doc.n; i++) {
            Block *block = &doc.b[i];
            Buf out = {0};
            if (block->hidden || block->invisible)
                continue;
            if (block->ro)
                fmt(&out, "[%s: read-only] ", block->label);
            for (j = 0; j < block->n; j++)
                utfput(&out, block->g[j].ch);
            puts(out.s ? out.s : "");
            free(out.s);
        }
        ok = 1;
    } else
        ok = editor(&doc);
    if (!ok)
        fprintf(stderr, "Oddtext: %s\n", error_msg);
    doc_free(&doc);
    return ok ? 0 : 1;
}
