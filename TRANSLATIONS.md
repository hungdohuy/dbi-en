# DBI in English and other languages / Traducciones comunitarias

## English

The official `DBI.nro` is only in Russian and its source code is not public. The
tool in this repository takes that official file and adds a loader that shows the
texts from an external file, `translation.bin`. Everything else in DBI works as
in the official release. These are community translations, not official ones.

If you do not want to build anything, the
[DBIPatcher releases](https://github.com/rashevskyv/DBIPatcher/releases) have a
ready-made `DBI.nro` and `translation_en.bin` made with the same engine (rename
the second one to `translation.bin`). Use both files from the same release.

### Build DBI in English

You need [Python](https://www.python.org/downloads/) 3.10 or newer.

1. Download the official `DBI.nro` from the
   [DBI releases](https://github.com/rashevskyv/dbi/releases) (it is inside
   `latest.zip`). The tool accepts only the untouched files of versions 905, 912,
   920 and 921. The newest one published there is 912; DBIPatcher releases 921
   already patched, so for 921 use its `DBI.nro` and build only `translation.bin`
   by leaving out `--nro`.
2. In the folder of this repository run:

   ```
   python -m pip install -r requirements.txt
   python tools/build_language.py --nro path/to/DBI.nro
   ```

3. Copy the contents of `dist/en/` to the root of the SD card. This puts
   `DBI.nro` and `translation.bin` in `/switch/DBI/`. Your `dbi.config` is not
   touched.
4. Close DBI completely and open it again. The version line shows the language,
   for example `921-en`. If it shows `921-ru`, `translation.bin` was not found or
   another copy of DBI was started.

To go back to Russian, delete `translation.bin`.

### New look (DBI 921)

`--theme` makes **Crate**, an app beside DBI with the same functions and buttons and
another user interface: large rows with icons, floating menus, switches, a clean font
and its own home menu tile. Start from the `DBI.nro` of the DBIPatcher 921 release:

```
python tools/build_language.py --nro path/to/DBI.nro --theme midnight
```

| `midnight` | `daylight` |
| --- | --- |
| ![Main menu](themes/midnight-menu.png) | ![Main menu](themes/daylight-menu.png) |
| ![File actions](themes/midnight-files.png) | ![File actions](themes/daylight-files.png) |

- The result is `/switch/Crate/Crate.nro` with its own `translation.bin`. Settings,
  save backups, dumps and logs are in `/switch/Crate` too; DBI and its folder are not
  used. To see DBI's save backups in Crate, set `SavesFolder=sdmc:/switch/DBI/saves/`
  in `/switch/Crate/dbi.config`.
- Install over Wi-Fi: open "Start FTP server..." > "Install games (SD Card)". The page shows
  the address of the console and the command for a computer in the same network:
  `curl -g -T game.nsp ftp://192.168.1.50:5000/` (`-g` because of the `[]` in many file names).
  This is DBI's own server; the command works with DBI too.
- "Update DBI" in Crate brings the original DBI, not a new Crate. Do not use it there.
- `--name "My name"` gives the app another name and folder. The tile is `ui/icon.jpg` (256 x 256,
  baseline JPEG; its drawing is `ui/icon.svg`).
- "applet" beside the name means that DBI was started with little memory. DBI
  itself shows that with a blue background instead of a black one.
- Lists have fewer rows than before because the text is larger.
- Chinese, Japanese, Korean and the button icons keep DBI's own pixel font.
- To make a theme, copy a file in `themes/` and change its colours.
- The icon of a menu entry is in `ui/icons.csv`, by its English text. After adding a
  language, build `DBI.nro` again so that its menus have icons too.
- To remove it, delete `/switch/Crate`.

How it works: DBI draws every screen as a grid of text. `ui/ui.c` reads that grid
and draws the new page. `tools/new_look.py` puts it into the file and lists every
place that it changes. After a change in `ui.c` run `ui/build.sh` (needs clang and
lld). The letters are [Inter](ui/LICENSE-Inter.txt) (OFL), the icons are
[Lucide](ui/LICENSE-Lucide.txt) (ISC); `tools/make_glyphs.py` draws both into
`ui/glyphs.dat`.

### Add or change a language

Each `translations/<code>.csv` is one language. English (`en`) is the first.
DBIPatcher has [CSV files for more languages](https://github.com/rashevskyv/DBIPatcher/tree/master/translations)
in the same format. (Its Thai also needs special glyphs, which this tool does not
build.)

1. Copy `translations/en.csv` to `translations/<code>.csv` and translate the
   `translation` column. Leave the `original` column as it is.
2. Keep every `{}` field, in the same order; the tool checks this. Keep the `\n`
   line breaks too.
3. In the row `{}-{} FW:{}{} SDK:{}` replace `en` with the code of your language.
4. Build it: `python tools/build_language.py --nro path/to/DBI.nro --lang <code>`

Texts that you leave empty are shown in English. `DBI.nro` is the same for all
languages, so to switch language on the console replace only `translation.bin`;
without `--nro` the tool builds just that file.

`translations/server-categories/<code>.csv` has the names of remote directory
categories, with and without their number. They are added to the language of the
same code. New names that a server sends later stay in Russian until they are
added, and so does any text inside images.

Tests: `python -m unittest discover -s tests` (set `DBI_921_NRO` to the
DBIPatcher `DBI.nro` to also check the theme patch on the real file)

### Where this comes from

- `themes/glyphs.dat` has the letters of [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono)
  (SIL Open Font License, `themes/OFL.txt`), widened to DBI's square cells by
  `tools/make_glyphs.py`.
- `vendor/dbi_translate/` is [0xroast/dbi-translate](https://github.com/0xroast/dbi-translate)
  (MIT) with the changes made in [DBIPatcher](https://github.com/rashevskyv/DBIPatcher).
  See its `LICENSE` and `NOTICE`.
- `vendor/dbi_translate/`, `tools/patch_dbi.py` and `translations/en.csv` are
  unmodified copies from DBIPatcher commit
  `5177fa4f24a2c9c1a22240a53c0e7d157c9ab88d`. To support a new DBI version, copy
  them again from a newer commit.

## Español latinoamericano

[DBIPatcher](https://github.com/rashevskyv/DBIPatcher) permite usar traducciones
comunitarias mediante el archivo externo `translation.bin`. Incluye inglés
(`en`) y español latinoamericano (`es419`).

El ejecutable ruso original de DBI no carga este archivo. Necesitas un
ejecutable compatible adaptado con DBIPatcher. Esto no equivale a una
versión oficial de DBI en inglés o español.

1. Obtén un ejecutable adaptado compatible con tu versión de DBI y el formato
   de traducción. No mezcles archivos de versiones diferentes.
2. Coloca el ejecutable adaptado en `sdmc:/switch/DBI/DBI.nro`.
3. Coloca la traducción elegida en `sdmc:/switch/DBI/translation.bin`.
   Conserva esa ruta y ese nombre exactos: el parche utiliza una ruta fija.
4. Cierra DBI por completo y vuelve a abrirlo para cargar la traducción.

Para cambiar la traducción, cierra DBI, reemplaza únicamente `translation.bin`
y vuelve a abrir DBI. No necesitas un selector de idioma ni otro lanzador.
Para volver a la versión rusa original, restaura el `DBI.nro` original.

Conserva tu configuración existente de `dbi.config` al reemplazar el
ejecutable. Evita dejar accesos duplicados que puedan abrir una versión
anterior de DBI. Las mejoras a los textos de la interfaz se pueden aportar
a los [archivos CSV de DBIPatcher](https://github.com/rashevskyv/DBIPatcher/tree/master/translations).

También puedes generarlo con la herramienta de este repositorio: copia
[`es419.csv`](https://github.com/rashevskyv/DBIPatcher/blob/master/translations/es419.csv)
en `translations/` y ejecuta
`python tools/build_language.py --nro DBI.nro --lang es419`. Las categorías
remotas de abajo se agregan automáticamente.

### Categorías remotas adicionales

Los CSV complementarios en [inglés](translations/server-categories/en.csv)
y [español latinoamericano](translations/server-categories/es419.csv) agregan
siete categorías observadas con DBI 912. Cada uno contiene 14 entradas:
las etiquetas con y sin numeración, respetando sus mayúsculas originales.

Son **entradas adicionales, no traducciones completas**. Integra las filas
`original,translation` en el CSV del idioma correspondiente de DBIPatcher,
comprueba que no haya originales duplicados y genera el archivo completo
con `scripts/build_translation_bin.py`. Colócalo en
`sdmc:/switch/DBI/translation.bin` y reinicia DBI. Puedes conservar el mismo
ejecutable adaptado compatible.

La prueba en español llegó desde las categorías traducidas y el listado
esperado hasta la descarga e instalación completa de un elemento. El inglés
pasó las comprobaciones automáticas, pero todavía no se probó en consola.
Esto no implica que se hayan probado todas las funciones de DBI. Las
imágenes y los textos nuevos que envíe un servidor no se traducen
automáticamente.
