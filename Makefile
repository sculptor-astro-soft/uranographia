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
$(error Faltan pkg-config o los archivos de desarrollo de GTK 2 (gtk+-2.0). Debian/Ubuntu: sudo apt install build-essential pkg-config libgtk2.0-dev gettext ; Fedora: sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext ; FreeBSD: pkg install gtk2 pkgconf gettext-tools gmake ; Slackware 15: vienen con gtk+2)
endif
ifeq ($(shell command -v msgfmt 2>/dev/null),)
$(error Falta msgfmt para compilar las traducciones. Debian/Ubuntu: sudo apt install gettext ; Fedora: sudo dnf install gettext ; FreeBSD: pkg install gettext-tools ; Slackware 15: paquete gettext-tools)
endif
endif

CFLAGS  += -std=gnu99 -Wall -Wextra -Wno-misleading-indentation -Wno-format-truncation -DGLIB_DISABLE_DEPRECATION_WARNINGS $(shell pkg-config --cflags gtk+-2.0)
CFLAGS  += -DGETTEXT_PACKAGE='"uranographia"' -DDATADIR='"$(DATADIR)"' -DLOCALEDIR='"$(LOCALEDIR)"'
LIBS     = $(shell pkg-config --libs gtk+-2.0) -lm

# FreeBSD y los otros BSD: gettext está en los paquetes (LOCALBASE), no en el sistema
include tools/sas-bsd.mk
CFLAGS  += $(SAS_CPPFLAGS)
LIBS    += $(SAS_LIBS)

# Languages: the text in the sources is Spanish; po/<lang>.po translates it (see po/README)
LINGUAS = en fr pt
MO      = $(LINGUAS:%=locale/%/LC_MESSAGES/uranographia.mo)

CORE = core/sas_compat.o src/json.o src/proj.o src/sky.o src/style.o src/render.o src/search.o src/maps.o src/sheet.o src/pdf.o
APP  = uranographia

all: $(APP) $(MO)

GUI  = src/newmap.o src/starlib.o src/splash.o src/i18n.o src/app_icon.o src/about.o src/help.o src/sculptor_icons.o src/skyimg.o src/vizier.o src/main.o

$(APP): $(CORE) $(GUI)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LIBS)

# La guía de uso (docs/ayuda/*.txt) va dentro del programa: ver src/help.h.
src/help_text.h: docs/ayuda/*.txt tools/make_help.sh
	sh tools/make_help.sh src/help_text.h

src/main.o: src/help_text.h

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
	@echo "Pruebas: todo bien (sin fallas)"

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
	rm -rf locale $(WB)
	rm -f src/*.o core/*.o $(APP) tests/render_png tests/pdf_test

# ---------------------------------------------------------------- Windows
# Desde Linux, con MinGW-w64 y la pila de GTK2 para Windows 7 que arma observatorium/windows/build-deps.sh:
#   make windows WINROOT=…/observatorium/windows/build/i686/root
# Deja en build-win/ uranographia.exe, la prueba (build-win/tests/render_png.exe) y las traducciones. El zip con
# lo que hace falta para abrirlo (DLL, tema, curl.exe) lo arma observatorium/windows/make-app.sh.
# core/sas_compat.h entra en todos los archivos con -include: lo de Windows no ensucia el código común.
# -Wno-format: GCC revisa los formatos con las reglas de msvcrt, pero GLib y libintl usan su propio printf.
WINHOST ?= i686-w64-mingw32
WINROOT ?=
WB      := build-win
WPKG     = PKG_CONFIG_LIBDIR=$(WINROOT)/lib/pkgconfig PKG_CONFIG_PATH= PKG_CONFIG_SYSROOT_DIR= pkg-config
WCC      = $(WINHOST)-gcc
WCFLAGS  = -O2 -g -fno-omit-frame-pointer -std=gnu99 -D_FILE_OFFSET_BITS=64 -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
           -D__USE_MINGW_ANSI_STDIO=1 -mms-bitfields $(if $(filter i686%,$(WINHOST)),-march=i686 -msse2 -mfpmath=sse) \
           -Wall -Wextra -Wno-unused-parameter -Wno-format -Wno-misleading-indentation -Wno-format-truncation \
           -DGLIB_DISABLE_DEPRECATION_WARNINGS -DGETTEXT_PACKAGE='"uranographia"' -DLOCALEDIR='"share/locale"' \
           -Icore/winstub -I$(WINROOT)/include -include core/sas_compat.h
WLIBS    = -L$(WINROOT)/lib -lintl -lz -lgdi32 -lshell32 -lm
WCORE    = $(CORE:%.o=$(WB)/%.o)
WGUI     = $(GUI:%.o=$(WB)/%.o) $(WB)/src/uranographia-rc.o

windows:
	@[ -n "$(WINROOT)" ] && [ -f "$(WINROOT)/lib/pkgconfig/gtk+-2.0.pc" ] || { echo "Falta WINROOT: la pila de \
	observatorium/windows (sh windows/build-deps.sh), por ejemplo WINROOT=…/windows/build/i686/root"; exit 1; }
	@command -v $(WCC) >/dev/null || { echo "Falta $(WCC) (Debian/Ubuntu: apt install gcc-mingw-w64-i686)"; exit 1; }
	$(MAKE) $(WB)/$(APP).exe $(WB)/tests/render_png.exe $(LINGUAS:%=$(WB)/locale/%/LC_MESSAGES/uranographia.mo)

$(WB)/$(APP).exe: $(WCORE) $(WGUI)
	$(WCC) -mwindows -static-libgcc -o $@ $^ $$($(WPKG) --libs gtk+-2.0) $(WLIBS)

$(WB)/tests/render_png.exe: tests/render_png.c $(WCORE)
	@mkdir -p $(dir $@)
	$(WCC) $(WCFLAGS) $$($(WPKG) --cflags gtk+-2.0) -static-libgcc -o $@ $^ $$($(WPKG) --libs gtk+-2.0) $(WLIBS)

$(WB)/core/%.o: core/%.c core/*.h
	@mkdir -p $(dir $@)
	$(WCC) $(WCFLAGS) -c -o $@ $<

$(WB)/src/main.o: src/help_text.h

$(WB)/src/%.o: src/%.c src/*.h core/*.h
	@mkdir -p $(dir $@)
	$(WCC) $(WCFLAGS) -Wno-deprecated-declarations $$($(WPKG) --cflags gtk+-2.0) -c -o $@ $<

$(WB)/src/uranographia-rc.o: src/uranographia.rc art/icon/uranographia.ico
	@mkdir -p $(dir $@)
	$(WINHOST)-windres -I. -o $@ $<

$(WB)/locale/%/LC_MESSAGES/uranographia.mo: po/%.po
	@mkdir -p $(dir $@)
	msgfmt -c -o $@ $<

.PHONY: icon install-icon pot update-po all check test install uninstall clean windows

tests/pdf_test: tests/pdf_test.c $(CORE)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)
