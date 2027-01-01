CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
CSTD ?= -std=gnu89
CPPFLAGS ?=
INCLUDES = -I../common -I../oddtext
LDFLAGS ?=
LDLIBS ?= -lm
PREFIX ?= /usr/local
OBJ = filelist.o viewstate.o printing.o main.o styles.o model.o formula.o functions.o extra.o dates.o package.o recovery.o buffer.o xmltree.o xmlparse.o zip.o printcmd.o appearance.o suite.o officeclip.o
all: oddsheet
oddsheet: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)
%.o: %.c ../common/appearance.h ../common/suite.h ../common/bytebuf.h sheet.h calc.h ../common/odf.h ../common/odfzip.h ../common/keys.h
	$(CC) $(CPPFLAGS) $(INCLUDES) $(CFLAGS) $(CSTD) -c -o $@ $<
buffer.o xmltree.o xmlparse.o zip.o printcmd.o appearance.o suite.o officeclip.o: %.o: ../common/%.c ../common/appearance.h ../common/suite.h ../common/bytebuf.h ../common/odf.h ../common/odfzip.h
	$(CC) $(CPPFLAGS) $(INCLUDES) $(CFLAGS) $(CSTD) -c -o $@ $<
filelist.o: ../oddtext/filelist.c ../oddtext/filelist.h ../common/odf.h
	$(CC) $(CPPFLAGS) $(INCLUDES) $(CFLAGS) $(CSTD) -c -o $@ $<
main.o: ../oddtext/filelist.h ../common/officeclip.h
officeclip.o: ../common/officeclip.h
printing.o: ../oddtext/psmetrics.h
test: oddsheet
	python3 tests/test_oddsheet.py
install: oddsheet
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 oddsheet $(DESTDIR)$(PREFIX)/bin/oddsheet
clean:
	rm -f $(OBJ) oddsheet
.PHONY: all test install clean
