CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
CSTD ?= -std=gnu89
CPPFLAGS ?=
LDFLAGS ?=
LDLIBS ?=
OBJ = main.o util.o document.o package.o editor.o format.o tree.o xmlparse.o structure.o table.o ui.o filelist.o recovery.o postscript.o print.o psimage.o export.o diagnostics.o spell.o tabs.o clipboard.o imageedit.o
PREFIX ?= /usr/local
all: oddtext
oddtext: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)
%.o: %.c oddtext.h ui.h filelist.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CSTD) -c -o $@ $<
postscript.o: psmetrics.h psimage.h imageedit.h
psimage.o: psimage.h
imageedit.o editor.o: imageedit.h psimage.h
spell.o editor.o: spell.h
clipboard.o editor.o: clipboard.h
tabs.o editor.o document.o format.o tree.o postscript.o: tabs.h
tests/xml_probe: tests/xml_probe.c $(filter-out main.o,$(OBJ))
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CSTD) $(LDFLAGS) -o $@ $^ $(LDLIBS)
test: oddtext tests/xml_probe
	python3 tests/test_xmlparse.py
	python3 tests/test_oddtext.py
install: oddtext
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 oddtext $(DESTDIR)$(PREFIX)/bin/oddtext
clean:
	rm -f $(OBJ) oddtext tests/xml_probe
.PHONY: all test install clean
