CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
CSTD ?= -std=gnu89
PREFIX ?= /usr/local
COMMON = ../common
all: oddperson
oddperson: main.c card.c card.h $(COMMON)/appearance.c $(COMMON)/appearance.h $(COMMON)/keys.h $(COMMON)/suite.c $(COMMON)/suite.h $(COMMON)/officeclip.c $(COMMON)/officeclip.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CSTD) $(LDFLAGS) -DOFFCLIP_STANDALONE -o $@ main.c card.c $(COMMON)/appearance.c $(COMMON)/suite.c $(COMMON)/officeclip.c $(LDLIBS)
test: oddperson
	python3 test_oddperson.py
install: oddperson
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 oddperson $(DESTDIR)$(PREFIX)/bin/oddperson
clean:
	rm -f oddperson
.PHONY: all test install clean
