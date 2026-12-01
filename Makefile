# Uranographia — GTK2 + Cairo. Builds on Slackware 15.0 (gtk+2 2.24) and any Linux with GTK 2.24.
PREFIX  ?= /usr/local
DATADIR ?= $(PREFIX)/share/uranographia
LOCALEDIR ?= $(PREFIX)/share/locale
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall -Wextra -Wno-misleading-indentation -Wno-format-truncation -DGLIB_DISABLE_DEPRECATION_WARNINGS $(shell pkg-config --cflags gtk+-2.0)
CFLAGS  += -DGETTEXT_PACKAGE='"uranographia"' -DDATADIR='"$(DATADIR)"' -DLOCALEDIR='"$(LOCALEDIR)"'
LIBS     = $(shell pkg-config --libs gtk+-2.0) -lm

# Languages: the text in the sources is Spanish; po/<lang>.po translates it (see po/README)
LINGUAS = en fr pt
MO      = $(LINGUAS:%=locale/%/LC_MESSAGES/uranographia.mo)

CORE = src/json.o src/proj.o src/sky.o src/style.o src/render.o src/search.o src/maps.o src/sheet.o src/pdf.o
APP  = uranographia

all: $(APP) $(MO)

$(APP): $(CORE) src/newmap.o src/starlib.o src/splash.o src/i18n.o src/skyimg.o src/vizier.o src/main.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

src/%.o: src/%.c src/*.h
	$(CC) $(CFLAGS) -c -o $@ $<

locale/%/LC_MESSAGES/uranographia.mo: po/%.po
	@mkdir -p $(dir $@)
	msgfmt -c -o $@ $<

# po/uranographia.pot from the sources, and the translations brought up to date with it
pot:
	xgettext --from-code=UTF-8 -k_ -kN_ -kC_:1c,2 --add-comments=TRANSLATORS: --package-name=Uranographia \
	  --msgid-bugs-address=https://github.com/sculptor-astro-soft/uranographia/issues -o po/uranographia.pot src/*.c
update-po: pot
	for l in $(LINGUAS); do msgmerge -q --backup=none -U po/$$l.po po/uranographia.pot; msgattrib --no-obsolete -o po/$$l.po po/$$l.po; done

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
	for l in $(LINGUAS); do install -d $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES; \
	  install -m 644 locale/$$l/LC_MESSAGES/uranographia.mo $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES/; done
	install -d $(DESTDIR)$(DATADIR)/fonts
	install -m 644 data/fonts/* $(DESTDIR)$(DATADIR)/fonts/

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(APP) $(DESTDIR)$(PREFIX)/share/applications/uranographia.desktop
	for l in $(LINGUAS); do rm -f $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES/uranographia.mo; done
	rm -rf $(DESTDIR)$(DATADIR)

clean:
	rm -rf locale
	rm -f src/*.o $(APP) tests/render_png tests/pdf_test

.PHONY: pot update-po all check install uninstall clean

tests/pdf_test: tests/pdf_test.c $(CORE)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)
