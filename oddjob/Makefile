CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
CSTD ?= -std=gnu89
PREFIX ?= /usr/local
all: oddjob
oddjob: main.c ../common/officeclip.c ../common/officeclip.h ../common/appearance.c ../common/appearance.h ../common/bytebuf.h ../common/keys.h ../common/suite.c ../common/suite.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CSTD) $(LDFLAGS) -DOFFCLIP_STANDALONE -o $@ main.c ../common/officeclip.c ../common/appearance.c ../common/suite.c $(LDLIBS)
test: oddjob
	./oddjob --keybindings >/dev/null
install: oddjob
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 oddjob $(DESTDIR)$(PREFIX)/bin/oddjob
clean:
	rm -f oddjob
.PHONY: all test install clean
