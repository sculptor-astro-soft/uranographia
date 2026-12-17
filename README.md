# Uranographia

<img src="docs/banner.png" alt="Uranographia: la pantalla con la que arranca" width="600">

*Star charts and a sky viewer, with tools for observing*

**Uranographia** es un atlas de mapas estelares en la tradición de los atlas impresos (*Epoch Atlas · Classic star
charts*), para el escritorio (GNU/Linux, BSD y Windows). No es un planetario: el mapa se mueve, se acerca y se gira
como una carta de papel, y la información de cada objeto aparece en la ficha del costado.

Es parte de la suite [Sculptor Observatorium](https://github.com/sculptor-astro-soft/observatorium) de Sculptor Astro
Soft, que reúne los programas de escritorio. Es la versión de escritorio de [Uranographia para
Android](https://github.com/sculptor-astro-soft/uranographia-android), con los mismos datos y los mismos estilos.
Está escrita en C con GTK2 y Cairo, sin otras dependencias.

**Página oficial:** [sculptor-astro.net/escritorio/uranographia.html](https://sculptor-astro.net/escritorio/uranographia.html)

## Qué hace (versión 0.2)

Funciona como Uranographia para Android: cada mapa se **genera para una región** (una constelación, un objeto o unas
coordenadas) y queda guardado como **ficha**. El mapa se mira como una hoja sobre la mesa: se acerca, se mueve y se gira,
pero sin salir de la hoja.

- **Fichas** en el panel izquierdo, con miniatura, estilo, versión, campo, magnitud, constelación y fecha. Los submapas
  cuelgan de su mapa.
- **Nuevo mapa** (Ctrl+N, o escribir un objeto en «Nuevo mapa» y Enter):
  - centro;
  - hoja vertical, apaisada o cuadrada;
  - campo;
  - magnitud límite: automática según la densidad del atlas impreso, o elegida a mano;
  - estilo y versión;
  - capas;
  - solapamiento con los mapas vecinos;
  - observador.
- **Submapas**: botón derecho sobre el mapa → «Nuevo submapa aquí». Es un mapa más profundo de una parte del mapa.
  Aparece recuadrado sobre su mapa, y con doble clic se abre.
- Estilos de ocho atlas clásicos (SA2K, CSA, CDSA, U2K, NSA, SP, PSA y VSA). Cada uno tiene versión **Desk**, **Field**
  y, cuando el atlas la tenía, **Color**. El botón Field de la barra alterna entre Field y la versión anterior.
- Estrellas hasta V 11 incluidas. Con los paquetes de Gaia DR3 de Uranographia se llega a V 16. Al acercarse aparecen
  más estrellas débiles, hasta la magnitud límite del mapa.
- Mapa:
  - Vía Láctea por niveles;
  - contornos reales de nebulosas;
  - objetos de cielo profundo;
  - variables;
  - límites y figuras de las constelaciones;
  - eclíptica y ecuador galáctico;
  - coordenadas escritas en el borde de la hoja.
- **Espejo E-O** para diagonales, rotación, norte o sur arriba, rosa N/E.
- **Visión nocturna**: rojo sobre negro en toda la aplicación, menús y diálogos incluidos (F12).
- **PDF con referencias**, en A5, A4, A3 o Carta, vertical o apaisada. Las referencias van al costado en las páginas
  apaisadas y debajo del mapa en las verticales:
  - título;
  - centro, campo, escala, magnitud límite, proyección, época, constelación y observador;
  - leyenda de magnitudes y de símbolos;
  - tabla de objetos por brillo, que sigue en páginas extra si no entra.
- **Fichas compartibles**: Archivo → Exportar ficha guarda el mapa y sus submapas en el mismo formato
  `uranographia-maps` de la app Android. Se abren en las dos: los mapas de Android se importan con sus submapas
  (Ctrl+O, o `--import`).
- **SkyView** (pestaña de la barra izquierda, o F2): todo el cielo, libre, en la proyección **gnomónica** de una
  cámara CCD. Se va a un objeto o a coordenadas con un ancho de campo (en grados o `30'`), se arrastra, se acerca
  con la rueda, se gira, se espeja y se pone norte o sur arriba.
  - **Imágenes del cielo** con el botón derecho o B: DSS2 (color, rojo o azul), Pan-STARRS, 2MASS o SDSS, cortadas
    por [CDS hips2fits](https://alasky.cds.unistra.fr/hips-image-services/hips2fits) a la medida del campo y en la
    misma proyección, así que quedan justo debajo de las estrellas. Varias hacen un **mosaico**. Las estrellas del
    catálogo siempre van delante; en visión nocturna la imagen se ve roja y tenue. Se bajan con `curl` o `wget` y
    se guardan en `~/.local/share/uranographia/images/`; en memoria quedan solo las que se ven. Al acercarse sobre una
    imagen hasta que sus píxeles son el doble de los de la pantalla (unas tres vueltas de la rueda), se baja sola otra
    más nítida de la vista, encima.
  - **Panel derecho propio**: casillas para mostrar u ocultar estrellas, objetos, etiquetas, anotaciones, imágenes de
    fondo, grilla, límites y Vía Láctea; y **catálogos en línea** agrupados por tema: estrellas (Gaia DR3, UCAC4,
    Tycho-2), dobles y variables (WDS, VSX), galaxias (PGC/HyperLEDA), nebulosas y cúmulos (Sharpless, Barnard,
    planetarias, cúmulos abiertos). Salen de [VizieR](https://vizier.cds.unistra.fr): si el CDS no contesta se prueba
    con sus espejos (CfA, IDIA, NAOJ, China-VO); Gaia se pide primero al
    [archivo de la ESA](https://gea.esac.esa.int/archive/). Se piden para el campo que se ve cuando se acerca lo
    bastante (Gaia, menos de 1°), cada uno con su símbolo y color; un clic en un objeto muestra sus datos con nombres
    claros (en una doble: separación y ángulo de posición de la primera a la última medida) y de dónde vinieron.
    Los chicos (Sharpless, Barnard, planetarias, cúmulos abiertos) se guardan enteros solos la primera vez; WDS, VSX
    (hasta mag 15) y PGC (galaxias de más de 0,3′) se guardan enteros con la flecha a su derecha, y desde ahí no
    necesitan la red; Gaia y UCAC4 siempre por campo. Dobles y variables siguen la magnitud límite del mapa, y los
    nombres largos de relevamientos («ASASSN-V J…», «Gaia DR3 …») no se escriben en el mapa, solo al hacer clic.
    Las respuestas quedan en
    `~/.local/share/uranographia/catalogs/`.
  - **Campos de trabajo**: lo que se ve (centro, campo, giro, estilo, anotaciones e imágenes) se guarda con un
    nombre, para volver a él con la cámara.
  - **Exportar para imprimir** (Ctrl+P o PNG): fondo blanco, estrellas negras y la imagen en negativo gris claro,
    con los datos del campo y el crédito de la imagen.
- **Anotaciones** para otros observadores: texto, marca, círculo de ocular, **campo de CCD** (rectángulo de ancho ×
  alto con su ángulo de posición, calculado si se quiere desde el sensor y la focal), recta y camino con flecha
  (saltos de estrella). Se ponen con el botón derecho (cada acción con su ícono), con **Mapa → Agregar** (en el centro de la vista) o con A, X, O, K, J, W. Quedan en el cielo, así que siguen al mapa cuando se
  espeja o se gira, y los textos siempre se leen derechos. Salen en el PDF, con o sin ellas, y viajan en la ficha
  exportada (campo `notes`).
- **Repositorio de estrellas** (Ctrl+R): baja los paquetes de Gaia DR3 de la release `packs-v1` de uranographia-catalogs
  con `curl` o `wget` y verifica la suma SHA-256. Si un mapa importado llega más hondo que las estrellas instaladas,
  la ventana avisa y ofrece bajar lo que falta.
- **Mapas** agrupados por fecha, estilo, versión, magnitud, campo o constelación. Las miniaturas muestran el estilo
  como en Android. Los submapas quedan plegados bajo su mapa (❐ N).
- Deslizadores de **tamaño**, **densidad** y **magnitud límite** arriba del panel derecho (la marca de la magnitud
  es la del atlas para ese campo), **perilla** de rotación, **candado** para congelar el
  mapa (se puede mover y acercar, pero no rotar, espejar ni cambiar), **pantalla completa** con controles flotantes,
  y una tecla para cada control (F1 las muestra todas).
- Dos aspectos de ventana: el **tema del sistema** o un **clásico Unix** (Motif / NeXT / Window Maker).
- Una **presentación** breve al abrir, con el avance de la carga (se apaga en Preferencias o con `--no-splash`).
- Línea de comandos para generar mapas y PDF sin abrir la ventana.

## Instalar

| Sistema | Cómo |
|---|---|
| **Windows** 7, 8, 8.1, 10 y 11 | [**Bajar el instalador**](https://github.com/sculptor-astro-soft/uranographia/releases/download/windows/uranographia-win7-setup.exe) y abrirlo ([más abajo](#windows-7-8-81-10-y-11)) |
| **GNU/Linux**: Slackware, Debian, Ubuntu, Fedora… | [con la suite](#con-la-suite) (`./install.sh uranographia`) o [compilando](#gnulinux) |
| **BSD**: FreeBSD (y GhostBSD), NetBSD | [con la suite](#con-la-suite) o [compilando con `gmake`](#bsd) |

### Windows 7, 8, 8.1, 10 y 11

Para **Windows 7 en adelante** (7, 8, 8.1, 10 y 11, de 32 o 64 bits) hay un instalador, que se arma solo con cada
cambio que entra a `main`:

- **[Instalador](https://github.com/sculptor-astro-soft/uranographia/releases/download/windows/uranographia-win7-setup.exe)**
  (`uranographia-win7-setup.exe`): instala en `C:\Program Files\Sculptor Observatorium\Uranographia`, con un
  acceso en el menú Inicio (carpeta «Sculptor Observatorium») y en el escritorio. Pide permiso de administrador.
- **[Zip portable](https://github.com/sculptor-astro-soft/uranographia/releases/download/windows/uranographia-win7-i686.zip)**
  (`uranographia-win7-i686.zip`): se descomprime en cualquier lugar, también un pendrive, y se abre
  `bin\uranographia.exe`. No instala nada.

Los dos están en la release [`windows`](https://github.com/sculptor-astro-soft/uranographia/releases/tag/windows),
con el commit del que salieron. Traen todo lo que hace falta: GTK 2, las fuentes y `curl.exe` para las descargas.

Se desinstala desde **Agregar o quitar programas**. Pregunta si se borran también tus mapas, campos y paquetes de
estrellas (`%LOCALAPPDATA%\uranographia`); por omisión se conservan, como en Linux.

Para compilarlo desde Linux, con MinGW-w64: `make windows WINROOT=…`, con la pila de GTK 2 para Windows que arma
`observatorium/windows/build-deps.sh`; el zip lo arma `observatorium/windows/make-app.sh uranographia` (ver el
[README de Windows de la suite](https://github.com/sculptor-astro-soft/observatorium/tree/main/windows)). El
instalador sale de [`windows/uranographia.nsi`](windows/uranographia.nsi) con NSIS (`makensis`, que corre en Linux).

Para instalar varias apps de una vez, el instalador de toda la suite (se eligen cuáles):
[**SculptorObservatorium-win7-setup.exe**](https://github.com/sculptor-astro-soft/observatorium/releases/download/windows/SculptorObservatorium-win7-setup.exe).

### Con la suite

Uranographia se puede instalar sola o junto con las demás apps con el instalador de
[Sculptor Observatorium](https://github.com/sculptor-astro-soft/observatorium):

```sh
git clone https://github.com/sculptor-astro-soft/observatorium.git
cd observatorium
./install.sh uranographia          # solo Uranographia; sin nombres, todas las apps
```

### Compilar desde el código

```sh
make            # el programa
make test       # las pruebas (dibujan mapas de prueba; necesitan GTK)
make install    # en /usr/local; PREFIX=/usr para /usr, DESTDIR para armar paquetes
```

Hace falta GTK 2.24 (con Cairo y Pango), gettext (`msgfmt`) y un compilador de C99.
`curl` (o `wget`) se usa para bajar estrellas de VizieR, imágenes de SkyView y la biblioteca de
estrellas; sin él, el atlas anda igual con los catálogos que ya tenga.

**Si falta algo**, `make` lo avisa antes de compilar y dice qué paquete instalar. Para comprobarlo a mano:

```sh
pkg-config --modversion gtk+-2.0      # tiene que decir 2.24.x
msgfmt --version                      # viene con gettext
```

`make check` sigue andando: es lo mismo que `make test`.

#### GNU/Linux

**Slackware 15.0** (también de 32 bits): en una instalación completa está todo.

**Debian y Ubuntu:** GTK 2 sigue en los repositorios (Debian 12 y 13, Ubuntu 22.04 y 24.04).

```sh
sudo apt install build-essential pkg-config libgtk2.0-dev gettext git curl
git clone https://github.com/sculptor-astro-soft/uranographia.git
cd uranographia
make
make test
sudo make install          # o ./uranographia sin instalar
```

**Fedora:** `sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext git curl`

#### BSD

**FreeBSD** (y GhostBSD), con GNU make. `curl` hace falta para las descargas: FreeBSD no trae `curl` ni `wget`.

```sh
pkg install gtk2 pkgconf gettext-tools gmake git curl
git clone https://github.com/sculptor-astro-soft/uranographia.git
cd uranographia
gmake
gmake test
gmake install              # en /usr/local (como root, o con sudo o doas)
```

**NetBSD**, con los paquetes de pkgsrc (`pkgin`) y GNU make. GTK y gettext quedan en `/usr/pkg`, y el
Makefile los busca ahí solo:

```sh
pkgin install gtk2+ pkg-config gettext-tools gmake git curl
git clone https://github.com/sculptor-astro-soft/uranographia.git
cd uranographia
gmake
gmake test
gmake install              # en /usr/local, como root (su, sudo o doas)
```

**OpenBSD y DragonFly:** lo mismo, con GTK 2 de sus paquetes (en OpenBSD, `pkg_add gtk+2 gettext-tools gmake git`) y
`gmake`.

### Desinstalar

```sh
./uninstall.sh                                   # desde el código fuente
/usr/local/share/uranographia/uninstall.sh   # sin el código: make install deja una copia
```

Borra **solo Uranographia**: el programa, sus datos, las traducciones, la entrada del menú, el ícono y la documentación.
Después **pregunta si se borran también tus archivos de Uranographia** (`~/.local/share/uranographia`, `~/.config/uranographia`,
`~/.cache/uranographia`); por omisión se conservan. Si hace falta, pide `sudo` (o `doas`) solo; los archivos que borra son los del
usuario que lo llamó.

**Nunca toca lo que comparten todas las apps** (`~/.config/sculptor-astro-soft`: el idioma y el perfil del
observador). Eso se ofrece borrar solo al desinstalar la suite entera, con `observatorium/uninstall.sh`.

Busca solo dónde está instalada (si no, en `/usr/local`); para otro lugar, `--prefix`. Sin preguntas: `--purge` borra
también tus archivos y `--keep-data` los conserva; `--dry-run` muestra lo que borraría. `make uninstall` borra solo
lo instalado.

## Uso

| Acción | Cómo |
|---|---|
| Nuevo mapa | `Ctrl+N`, o escribir en «Nuevo mapa» y Enter |
| Nuevo submapa | botón derecho sobre el mapa, o `Ctrl+Mayús+N` |
| Propiedades del mapa | `Alt+Enter` (campo, magnitud, hoja, estilo, capas) |
| Mover la hoja | arrastrar, o las flechas del teclado |
| Acercar o alejar | rueda del ratón, `+` / `−`; `0` hoja completa |
| Rotar | Mayús + arrastrar; `[` `]` giran 15° |
| Abrir un submapa | doble clic dentro de su recuadro |
| Información de un objeto | clic sobre la estrella o el objeto |
| Espejo | `M` |
| Desk / Field / Color | `D` / `F` / `C` |
| Norte / Sur arriba | `N` / `S` |
| Visión nocturna | `F12` |
| PDF / exportar ficha | `Ctrl+P` / `Ctrl+S` |

Las teclas de una sola letra funcionan con el foco en el mapa, así no interfieren al escribir.

### Línea de comandos

```
uranographia --goto "Cruz del Sur" --style u2k --pdf crux.pdf
uranographia --goto M8 --fov 6 --aspect landscape --style sa2k --color --pdf laguna.pdf
uranographia --goto "12h53m -60 20" --fov 3 --field --mirror --page a5 --pdf campo.pdf --save
uranographia --list-maps
uranographia --map Crux --field --pdf crux-field.pdf
```

Con `--pdf` o `--png` no se abre la ventana y no hace falta `DISPLAY`. Sirve para scripts y para generar un atlas por
lotes. `--save` guarda el mapa generado entre las fichas.

## Datos y archivos

| Qué | Dónde |
|---|---|
| Datos del cielo y estilos | `data/` junto al programa, o `$PREFIX/share/uranographia` (o lo que indique `URANOGRAPHIA_DATA`) |
| Paquetes de estrellas débiles (`.uast`) | `~/.local/share/uranographia/packs/` |
| Fichas (mapas guardados) | `~/.local/share/uranographia/maps.json` (mismo formato que en Android) |
| Campos de trabajo de SkyView | `~/.local/share/uranographia/fields.json`, y lo último en pantalla en `skyview.json` |
| Imágenes del cielo | `~/.local/share/uranographia/images/` (JPEG de hips2fits, se pueden borrar) |
| Catálogos en línea de SkyView | `~/.local/share/uranographia/catalogs/` (los campos consultados y los catálogos guardados enteros) |
| Configuración | `~/.config/uranographia/desktop.ini` |

En **Windows**, todo eso queda en `%LOCALAPPDATA%\uranographia` (los datos del cielo, en `share\uranographia`
junto a la carpeta del programa).

Los paquetes de Gaia DR3 son los mismos de la app Android. Se bajan de la release `packs-v1` de
[uranographia-catalogs](https://github.com/sculptor-astro-soft/uranographia-catalogs) y se copian a la carpeta de paquetes.
El formato está descrito en `uranographia-catalogs/docs/FORMAT.md`.

El idioma se elige una vez para todas las apps de la suite y se guarda en `~/.config/sculptor-astro-soft/`.

## Créditos

- Fuentes de la presentación: Marcellus SC y EB Garamond (SIL Open Font License, en `data/fonts`).
- Módulos comunes de la familia (iguales en todas las apps): `splash` (la presentación), `i18n` (los idiomas),
  `app_icon` (el ícono) y `sculptor_icons` (la barra de herramientas).
- El lector JSON (`src/json`) nació acá y lo usan también otras apps de la familia.

## Autor

**MSc. Santiago Roland**, astrónomo, [Sculptor Astro Soft](https://sculptor-astro.net).

Para el desarrollo de esta aplicación se utilizó la asistencia de herramientas de inteligencia artificial.

## Licencia

GNU General Public License, versión 3 o posterior (ver [`LICENSE`](LICENSE)). © 2026 Santiago Roland, Sculptor Astro Soft.

Los datos derivados mantienen sus licencias:

- AT-HYG v3.2 y HYG v4.1 (CC BY-SA 4.0), OpenNGC (CC BY-SA 4.0) y d3-celestial (BSD).
- Gaia DR3, ESA/Gaia/DPAC (CC BY-SA 3.0 IGO). *This work has made use of data from the European Space Agency (ESA)
  mission Gaia, processed by the Gaia Data Processing and Analysis Consortium (DPAC).*

Los estilos emulan las convenciones gráficas de los atlas clásicos, sin afiliación con sus autores ni editoriales ni
aval de ellos. Son emulaciones, no reproducciones: los datos y la implementación son otros. En los mapas y en los PDF
exportados, cada estilo se identifica solo por su sigla (SA2K, U2K, NSA…).
