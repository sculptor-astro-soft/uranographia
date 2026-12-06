# Uranographia — GTK2 + Cairo. Builds on Slackware 15.0 (gtk+2 2.24) and any Linux with GTK 2.24.
PREFIX  ?= /usr/local
DATADIR ?= $(PREFIX)/share/uranographia
LOCALEDIR ?= $(PREFIX)/share/locale
CC      ?= cc
CFLAGS  ?= -O2 -g
# Sin los archivos de desarrollo de GTK 2, pkg-config no devuelve nada y el compilador se detiene en
# «glib.h: No such file or directory». Se avisa antes, solo si se compila el programa.
ifneq ($(if $(MAKECMDGOALS),$(filter all uranographia install install-icon check,$(MAKECMDGOALS)),si),)
ifneq ($(shell pkg-config --exists gtk+-2.0 2>/dev/null && echo si),si)
$(error Faltan pkg-config o los archivos de desarrollo de GTK 2 (gtk+-2.0). Debian/Ubuntu: sudo apt install build-essential pkg-config libgtk2.0-dev gettext ; Fedora: sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext ; Slackware 15: vienen con gtk+2)
endif
ifeq ($(shell command -v msgfmt 2>/dev/null),)
$(error Falta msgfmt para compilar las traducciones. Debian/Ubuntu: sudo apt install gettext ; Fedora: sudo dnf install gettext ; Slackware 15: paquete gettext-tools)
endif
endif

CFLAGS  += -std=gnu99 -Wall -Wextra -Wno-misleading-indentation -Wno-format-truncation -DGLIB_DISABLE_DEPRECATION_WARNINGS $(shell pkg-config --cflags gtk+-2.0)
CFLAGS  += -DGETTEXT_PACKAGE='"uranographia"' -DDATADIR='"$(DATADIR)"' -DLOCALEDIR='"$(LOCALEDIR)"'
LIBS     = $(shell pkg-config --libs gtk+-2.0) -lm

# Languages: the text in the sources is Spanish; po/<lang>.po translates it (see po/README)
LINGUAS = en fr pt
MO      = $(LINGUAS:%=locale/%/LC_MESSAGES/uranographia.mo)

CORE = src/json.o src/proj.o src/sky.o src/style.o src/render.o src/search.o src/maps.o src/sheet.o src/pdf.o
APP  = uranographia

all: $(APP) $(MO)

$(APP): $(CORE) src/newmap.o src/starlib.o src/splash.o src/i18n.o src/app_icon.o src/about.o src/sculptor_icons.o src/skyimg.o src/vizier.o src/main.o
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

# El mismo nombre que en las demás apps de la familia
test: check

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
	$(MAKE) install-icon
	install -m 755 uninstall.sh $(DESTDIR)$(DATADIR)/uninstall.sh

# The icon of Uranographia: the drawing of its splash medallion (art/icon, made by `make icon`)
ICON_SIZES = 16 22 24 32 48 64 128 256
install-icon:
	for s in $(ICON_SIZES); do install -d $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${s}x$${s}/apps; \
	  install -m 644 art/icon/uranographia-$$s.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${s}x$${s}/apps/uranographia.png; done
	install -d $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps
	install -m 644 art/icon/uranographia.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/
# si ya hay una caché de íconos en este PREFIX, se rehace: con una caché vieja el menú no ve el ícono nuevo
	if [ -z "$(DESTDIR)" ] && { [ -f $(PREFIX)/share/icons/hicolor/index.theme ] || \
	     [ -f $(PREFIX)/share/icons/hicolor/icon-theme.cache ]; }; then \
	  gtk-update-icon-cache -q -f -t $(PREFIX)/share/icons/hicolor || true; fi

# Redraws art/icon and src/app_icon_img.h (needs rsvg-convert)
icon:
	python3 tools/app_icon.py art/splash/uranographia.svg uranographia art/icon && mv art/icon/app_icon_img.h src/

# Lo instalado, sin preguntar y sin tocar los archivos del usuario (para eso, ./uninstall.sh).
# Con un PREFIX en la carpeta personal, deja la carpeta de datos si también tiene archivos del usuario.
uninstall:
	sh uninstall.sh --prefix $(DESTDIR)$(PREFIX) --keep-data --yes

clean:
	rm -rf locale
	rm -f src/*.o $(APP) tests/render_png tests/pdf_test

.PHONY: icon install-icon pot update-po all check test install uninstall clean

tests/pdf_test: tests/pdf_test.c $(CORE)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)
