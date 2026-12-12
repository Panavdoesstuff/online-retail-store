CC      = gcc
CFLAGS  = -std=gnu17 -O2 -g -Wall -Wextra -Wformat=2 -Wno-format-nonliteral \
          -D_FORTIFY_SOURCE=2 -fstack-protector-strong $(shell pkg-config --cflags mysqlclient)
LDLIBS  = $(shell pkg-config --libs mysqlclient) -lcrypt

COMMON  = build/db.o build/util.o build/activity.o build/password.o
WEB     = build/main.o build/http.o build/session.o build/page.o build/shop.o build/account.o build/admin.o

all: build/store.cgi build/orderd build/mkadmin

build/store.cgi: $(WEB) $(COMMON)
build/orderd:    build/orderd.o  $(COMMON)
build/mkadmin:   build/mkadmin.o $(COMMON)

build/store.cgi build/orderd build/mkadmin:
	$(CC) -o $@ $^ $(LDLIBS)

build/%.o: src/%.c $(wildcard src/*.h) | build
	$(CC) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p build

install: all
	install -d $(DESTDIR)/usr/lib/store/static $(DESTDIR)/usr/local/bin
	install -m 755 build/store.cgi $(DESTDIR)/usr/lib/store/
	install -m 644 static/* $(DESTDIR)/usr/lib/store/static/
	install -m 755 build/orderd build/mkadmin $(DESTDIR)/usr/local/bin/

clean:
	rm -rf build

.PHONY: all install clean
