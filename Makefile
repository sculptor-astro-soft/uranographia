# Uranographia — GTK2 + Cairo. Builds on Slackware 15.0 (gtk+2 2.24) and any Linux with GTK 2.24.
PREFIX  ?= /usr/local
DATADIR ?= $(PREFIX)/share/uranographia
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall -Wextra -Wno-misleading-indentation -Wno-format-truncation -DGLIB_DISABLE_DEPRECATION_WARNINGS $(shell pkg-config --cflags gtk+-2.0)
LIBS     = $(shell pkg-config --libs gtk+-2.0) -lm

CORE = src/json.o src/proj.o src/sky.o src/style.o src/render.o src/search.o src/maps.o src/sheet.o src/pdf.o
APP  = uranographia

all: $(APP)

$(APP): $(CORE) src/newmap.o src/starlib.o src/splash.o src/skyimg.o src/vizier.o src/main.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

src/main.o: src/main.c src/*.h
	$(CC) $(CFLAGS) -DDATADIR='"$(DATADIR)"' -c -o $@ $<

src/%.o: src/%.c src/*.h
	$(CC) $(CFLAGS) -c -o $@ $<

tests/render_png: tests/render_png.c $(CORE)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)

check: tests/render_png
	./tests/render_png data sa2k desk 83.8 -5.4 40 /tmp/ura-check.png

install: $(APP)
	install -d $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(DATADIR)/sky $(DESTDIR)$(DATADIR)/styles $(DESTDIR)$(DATADIR)/themes \
	  $(DESTDIR)$(DATADIR)/icons $(DESTDIR)$(PREFIX)/share/applications
	install -m 755 $(APP) $(DESTDIR)$(PREFIX)/bin/
	install -m 644 data/sky/* $(DESTDIR)$(DATADIR)/sky/
	install -m 644 data/styles/* $(DESTDIR)$(DATADIR)/styles/
	install -m 644 data/themes/* $(DESTDIR)$(DATADIR)/themes/
	-install -m 644 data/icons/* $(DESTDIR)$(DATADIR)/icons/
	install -m 644 uranographia.desktop $(DESTDIR)$(PREFIX)/share/applications/
	install -d $(DESTDIR)$(DATADIR)/fonts
	install -m 644 data/fonts/* $(DESTDIR)$(DATADIR)/fonts/

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(APP) $(DESTDIR)$(PREFIX)/share/applications/uranographia.desktop
	rm -rf $(DESTDIR)$(DATADIR)

clean:
	rm -f src/*.o $(APP) tests/render_png tests/pdf_test

.PHONY: all check install uninstall clean

tests/pdf_test: tests/pdf_test.c $(CORE)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)
