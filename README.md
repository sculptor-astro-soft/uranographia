# Uranographia Desktop

**Uranographia** (*Epoch Atlas · Classic star charts*) para el escritorio Unix: mapas estelares en la tradición de
los atlas impresos, parte de [Sculptor Astro Soft](https://github.com/sculptor-astro-soft). Es la versión de escritorio
de [Uranographia para Android](https://github.com/sculptor-astro-soft/uranographia-android). Usa los mismos datos y
los mismos estilos.

No es un planetario. El mapa se mueve, se acerca y se gira como una carta de papel, y la información de cada objeto
aparece en la ficha del costado.

Está escrito en C con GTK2 y Cairo, sin otras dependencias. Compila tal cual en Slackware 15.0 (GTK 2.24, Cairo 1.16)
y en cualquier Linux o BSD que tenga GTK 2.24.

## Qué hace (versión 0.1)

- Estilos de ocho atlas clásicos, leídos de `data/styles/*.json`: SA2K, CSA, CDSA, U2K, NSA, SP, PSA y VSA. Cada uno tiene
  versión **Desk** (negro sobre blanco) y **Field** (blanco sobre negro), y **Color** cuando el atlas la tenía.
- Estrellas hasta V 11 incluidas: 15 600 con nombre y designación, y 860 000 débiles de AT-HYG. Con los paquetes de
  Gaia DR3 de Uranographia se llega a V 16. La magnitud límite crece al acercarse, según la densidad de cada atlas.
- Vía Láctea por niveles, contornos reales de nebulosas (OpenNGC), objetos de cielo profundo, variables, límites y
  figuras de las constelaciones, eclíptica y ecuador galáctico.
- **Espejo E-O** para diagonales (cantidad impar de espejos), inversión N-S, rotación libre, norte o sur arriba y rosa N/E.
- **Visión nocturna**: rojo sobre negro en toda la aplicación, menús y diálogos incluidos (F12).
- Ventana en tres paneles, como un lector de correo:
  - a la izquierda, los mapas guardados y los resultados de búsqueda;
  - en el centro, el mapa y la lista de objetos que hay en él;
  - a la derecha, la ficha del objeto elegido.
- Búsqueda por nombre (en inglés y en castellano), por Bayer o Flamsteed, por Messier, NGC, IC o Caldwell, y por coordenadas.
- Dos aspectos de ventana: el **tema del sistema** o un **clásico Unix** (Motif / NeXT / Window Maker).
- Exportación a **PDF** en A5, A4, A3 o Carta, con pie de página, y a PNG.
- Línea de comandos para generar mapas sin abrir la ventana.

## Compilar

Hace falta GTK 2.24 con sus encabezados. Slackware 15.0 ya lo trae instalado.

```
make
./uranographia
```

Para instalar en `/usr/local`, o en otra carpeta con `PREFIX=`:

```
make install                 # o: make install PREFIX=/usr
```

En Slackware, `slackware/uranographia.SlackBuild` arma un paquete `.txz` para `installpkg`.

## Uso

| Acción | Cómo |
|---|---|
| Mover el mapa | arrastrar, o las flechas del teclado |
| Acercar o alejar | rueda del ratón, `+` / `−` |
| Rotar | botón derecho o Mayús + arrastrar; `[` `]` giran 15° |
| Centrar | doble clic |
| Ficha de un objeto | clic sobre la estrella o el objeto |
| Espejo E-O / N-S | `M` / `Mayús+M` |
| Desk / Field / Color | `D` / `F` / `C` |
| Norte / Sur arriba | `N` / `S` |
| Buscar | `/` o `Ctrl+F` |
| Visión nocturna | `F12` |
| Guardar mapa / PDF | `Ctrl+S` / `Ctrl+P` |

Las teclas de una sola letra funcionan con el foco en el mapa, así no interfieren con la búsqueda.

### Línea de comandos

```
uranographia --goto "Cruz del Sur" --style u2k --pdf crux.pdf --page a4
uranographia --goto M8 --fov 6 --style sa2k --color --png laguna.png --size 1600x1100
uranographia --goto "12h53m -60 20" --fov 3 --field --mirror --pdf campo.pdf
uranographia --list-styles
```

Con `--pdf` o `--png` no se abre la ventana y no hace falta `DISPLAY`. Sirve para scripts y para generar un atlas por lotes.

## Datos y archivos

| Qué | Dónde |
|---|---|
| Datos del cielo y estilos | `data/` junto al programa, o `$PREFIX/share/uranographia` (o lo que indique `URANOGRAPHIA_DATA`) |
| Paquetes de estrellas débiles (`.uast`) | `~/.local/share/uranographia/packs/` |
| Mapas guardados | `~/.local/share/uranographia/maps/*.map` (texto, formato INI) |
| Configuración | `~/.config/uranographia/desktop.ini` |

Los paquetes de Gaia DR3 son los mismos de la app Android. Se bajan de la release `packs-v1` de
[uranographia-data](https://github.com/sculptor-astro-soft/uranographia-data) y se copian a la carpeta de paquetes.
El formato está descrito en `uranographia-catalogs/docs/FORMAT.md`.

## Licencias

El código es **GPL v3 o posterior** (ver `LICENSE`).

Los datos derivados mantienen sus licencias:

- AT-HYG v3.2 y HYG v4.1 (CC BY-SA 4.0), OpenNGC (CC BY-SA 4.0) y d3-celestial (BSD).
- Gaia DR3, ESA/Gaia/DPAC (CC BY-SA 3.0 IGO). *This work has made use of data from the European Space Agency (ESA)
  mission Gaia, processed by the Gaia Data Processing and Analysis Consortium (DPAC).*

Los estilos emulan las convenciones gráficas de los atlas clásicos, sin afiliación con sus autores ni editoriales ni
aval de ellos. Son emulaciones, no reproducciones: los datos y la implementación son otros. En los mapas y en los PDF
exportados, cada estilo se identifica solo por su sigla (SA2K, U2K, NSA…).
