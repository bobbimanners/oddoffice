CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
CSTD ?= -std=gnu89
PREFIX ?= /usr/local
all: oddcal
oddcal: main.o cal.o zones.o layout.o query.o appearance.o suite.o officeclip.o
	$(CC) $(LDFLAGS) -o $@ main.o cal.o zones.o layout.o query.o appearance.o suite.o officeclip.o
main.o: main.c ../common/officeclip.h ../common/suite.h cal.h ../common/appearance.h ../common/keys.h ../common/bytebuf.h zones.h layout.h editor.inc location.inc contactpicker.inc repeat.inc cli.inc actions.inc screen.inc templates.inc
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) -c main.c
query.o: query.c cal.h ../common/bytebuf.h
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) -c query.c
zones.o: zones.c zones.h cal.h ../common/bytebuf.h
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) -c zones.c
layout.o: layout.c layout.h
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) -c layout.c
cal.o: cal.c cal.h mutate.inc journal.inc vtimezone.inc ../common/bytebuf.h
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) -c cal.c
appearance.o: ../common/appearance.c ../common/appearance.h ../common/keys.h ../common/bytebuf.h
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) -c ../common/appearance.c -o $@
suite.o: ../common/suite.c ../common/suite.h ../common/keys.h
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) -c ../common/suite.c -o $@
officeclip.o: ../common/officeclip.c ../common/officeclip.h
	$(CC) $(CPPFLAGS) $(CSTD) $(CFLAGS) -DOFFCLIP_STANDALONE -c ../common/officeclip.c -o $@
test: oddcal
	sh tests/test.sh
	set -e; for t in tests/test_*.py; do python3 "$$t"; done
install: oddcal
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 oddcal $(DESTDIR)$(PREFIX)/bin/oddcal
clean:
	rm -f oddcal main.o cal.o zones.o layout.o query.o appearance.o suite.o officeclip.o
.PHONY: all test install clean
