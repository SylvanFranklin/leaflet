#set page(margin: (x: 19mm, y: 16mm))
#set text(size: 9.75pt)
#set par(leading: 0.55em)
#let wine = rgb("#991638")
#show heading: it => text(fill: wine, it)
#grid(columns: (1.9cm,1fr,auto), gutter: 8pt, align: horizon,
  image("assets/leaflet.png",width: 1.9cm),
  [#text(size: 26pt, weight: "bold")[Leaflet] #linebreak() A keyboard-driven PDF and DjVu reader],
  align(right, text(fill: wine)[
    #link("https://cdn.jsdelivr.net/gh/SylvanFranklin/leaflet@c2d809ecb265bde48a869c4915374606b75142a5/assets/leaflet.mp4")[Watch the 15-second trailer] #linebreak()
    #link("https://github.com/SylvanFranklin/leaflet")[GitHub] · #link("https://tangled.org/sylvan.tngl.sh/leaflet")[Tangled]
  ]))
#v(4pt)
Open a PDF or DjVu file (`.djvu`, `.djv`) from the picker, by dropping it into Leaflet or from the command line.
On a Mac, use `open -a Leaflet "My Book.pdf"`. The library reads Raymarch’s
`[extensions.pdf]` paths and exclusions, then adds your Leaflet folders. It
never scans `node_modules`. Papers come first, including papers made with Typst.
An exact filename match wins. Within each group, a blank query shows the newest files first.
Type parts of the filename in any order. Use arrows or Ctrl-n/p and Return.
Escape returns to the picker. There it clears the filter or resumes your document.

== Tabs
`⌘T` opens a *Search* tab. Press Return to open a result in place or switch
to its existing tab. Switch with `⌘1`–`⌘9` and close with `⌘W` or middle-click.
On Linux use Ctrl for Command. Scroll the strip or cycle with `gt`, `gT`,
`Ctrl-Tab` or `Ctrl-Shift-Tab`. Use `12gt` for tab 12. On restart, Leaflet restores
document tabs in order, including the active document, page, zoom and scroll position.
Search tabs are temporary. Set `window.restore_tabs = false` to start at the picker.

== Commands and reference papers
Press `⌘K` (`Ctrl-K` on Linux) in the library or reader. Type fragments of a command,
select with arrows or `Ctrl-N` and `Ctrl-P`, then press Return. Escape or the
same shortcut dismisses the palette and preserves the search underneath.
Commands that require a document are dimmed until one is open.

Select a citation or point to a PDF link, then press `⌘⇧D` or choose
*Download reference paper* in the palette. Check the suggested text and
press Return. You can also enter an arXiv ID, DOI, title or direct HTTPS
PDF URL. Title searches and DOIs go to OpenAlex. Choose an open PDF from
the title matches. Direct links and arXiv IDs go to the document host.
Leaflet checks the downloaded PDF before saving it in `~/papers` and opening
it. The limit is 128 MiB. A different file with the same name gets a number.
Find either collection with `@papers` or `@textbooks` in the library.

== Reading
#table(
  columns: (35%,65%), stroke: none, inset: 4pt,
  fill: (_,y) => if calc.even(y) { rgb("#f7edef") },
  [`j k h l` · `Ctrl-d/u`], [Scroll down, up, left, right or move half a screen. Trackpad momentum carries across pages.],
  [`← →` · Space · `Ctrl-f/b`], [Move by page. Press `3` then Right to advance three pages.],
  [`gg` · `G` · `42G`], [Go to the first, last or specified page.],
  [`s` · `S` · `K J` · `+ -`], [Fit width (`s` or `w`) or page (`S`). Zoom in (`K` or `+`) or out (`J` or `-`), or pinch on the trackpad to zoom around the pointer.],
  [`o` · `t` · `M` · `[ ]`], [Open the library, float chapters or marks over the page, or step between chapters. Type to filter. Return jumps and Escape dismisses the panel.],
  [`Ctrl-g`], [Briefly show the filename, page and zoom.],
  [`ma` · `'a` · `Ctrl-o/i`], [Set or recall mark a. Jump back or forward.],
  [`/` · `n N` · Escape], [Search document text, visit hits or return to the picker.],
  [`f` · `p`], [Type a link label to follow or preview. Press Return to jump from a preview or Escape to dismiss. Right-click an internal link to preview it.],
  [`y` · `d` / `D`], [Drag or double-click to select. Copy with `y`. With no selection, `d` toggles two pages side by side. Each view remembers its own zoom and fit. With text selected, `d` looks it up and `D` opens Lung Collapse.],
  [`i` / `I` · `F`], [Invert page and preview colors or toggle fullscreen. Leaflet remembers page colors across restarts. The picker, panels and page margins stay black.],
  [`?` · `⌘O` · `q`], [Show shortcuts, open a path or quit.],
)

== Preferences
Edit `~/.config/leaflet/config.toml` with any text editor. Leaflet watches saves,
including file replacements. Invalid edits leave the running settings intact.
The following commands work without a display.

```sh
leaflet --init-config     # create the file if missing
leaflet --default-config  # print every option with examples
leaflet --check-config    # validate the file, exit 1 on errors
leaflet --dump-config     # parsed settings as JSON, including inherited roots
```
Use `XDG_CONFIG_HOME` for a different Leaflet and Raymarch config directory.
The checker validates TOML, names, types and ranges. Window dimensions apply
at startup and when changed. Set `reader.dark = false` for original page colors or
`reader.resume = false` to start on page one. Tabs load when selected. Leaflet skips
missing files and asks again for passwords. Tabs, positions and marks live in the app
data directory or `$XDG_STATE_HOME/leaflet/state.ini` when set.

#pagebreak()
= Extending the dashboard

```toml
[window]
width = 1100
height = 800
fullscreen = false
show_single_tab = false # hide the strip for one document
restore_tabs = true

[library]
query = "@papers #outline"
refresh_seconds = 120
raymarch = true
paths = ["~/Books"]
exclude = ["build"]
lists = ["~/reading-list.txt"]

[collections]
papers = "~/Research"

[keys]
"H" = "C-o"
"L" = "C-i"
"r" = ":reload"
```
Search `@papers fluids` within a named root. External programs can maintain UTF-8
lists with one document path per line, relative to the list or absolute.
Leaflet skips blank lines and lines starting with a hash. Use *Rescan library*
or Ctrl-r to refresh. The idle picker checks every two minutes unless
`refresh_seconds = 0`. Reloading preserves your query. Use `--list` for paths
or `--list-tags` for tags and paths.

Click the filters or combine tags with a filename or collection.
Try `@papers #typst #paper #outline sky`. *Outline* counts jump targets,
including nested sections. Ctrl-Return opens the selected document with its chapters
visible. On macOS, Ctrl-t also works. Use `#djvu` for DjVu books or `#locked` for password-protected PDFs.
In the picker, Ctrl-i changes page colors and Ctrl-d opens the dictionary.
*Typst* requires an explicit creator or producer field in PDF properties or XMP.
*Paper* is an estimate based on scholarly identifiers, publication metadata,
the saved download source or a research outline. A multi-page file of up to 100
pages filed as `papers/YYYY-title.pdf` also qualifies. Sparse metadata can
leave a paper untagged. Leaflet reads metadata locally in the background and
caches tags, page and outline counts, and a fingerprint of the path, size and
modification time. Documents stay untouched.

Dictionary lookup checks the optional `reader.dictionary` glossary first
(one word, a tab, then the definition per line). On macOS it then asks
Lung Collapse, if installed in `~/Applications` or `/Applications`, through
`LungCollapse --define WORD`. The fallbacks are macOS Dictionary Services and
local WordNet files. Use `d` on selected text or choose Define selection or word in the command palette. Use `D` to open the selected word,
or the word in the panel, in the Lung Collapse app. On Debian install `wordnet-base`.
PDF and DjVu support outlines and embedded links. Search, selection and
lookup from the page require embedded text. Leaflet does not perform OCR.

== Build and verify
Install Blood 0.0.22 with its matching standard store, Clang 16 or later,
CMake, Qt 6 Widgets, Network and Test, MuPDF and DjVuLibre. On Apple silicon use
`brew install cmake qtbase mupdf djvulibre`. On Debian 13 install `build-essential`,
`clang`, `git`, `cmake`, `pkg-config`, `qt6-base-dev`, `libmupdf-dev`, `libdjvulibre-dev` and
`fonts-dejavu-core`. The Linux package step also uses `file` and `dpkg-dev`.

```sh
blood pkg fetch
blood test
blood check
blood lint
cmake -S . -B .build/release -DCMAKE_BUILD_TYPE=Release
cmake --build .build/release -j 4
ctest --test-dir .build/release --output-on-failure
```
The integration test and viewer benchmark run offscreen by default. On macOS,
set `QT_QPA_PLATFORM=cocoa` to show windows and test native window controls. Set
`LEAFLET_TEST_DICTIONARY=1` to include live local dictionary checks.
On macOS run `tools/bundle.sh` to bundle dependencies. To keep the same signing
identity across local builds, run `git config --local leaflet.signingIdentity "Apple Development: …"`
with a name from `security find-identity -v -p codesigning`. The environment
variable `LEAFLET_SIGNING_IDENTITY` overrides this setting. Without either
setting, the script signs ad hoc. On Debian run `cpack -G DEB` from the build directory.

Blood owns normal-mode commands, counts, key sequences, layout, raster bounds,
link labels, TOML preferences and fuzzy scores. The Qt C++ host manages native
events, workers, drawing, storage, MuPDF and DjVuLibre. The Objective-C++ adapter handles
Apple file enumeration, dictionary access and window controls.
See `bench/engines.typ` for the engine comparison. Build target `viewer-bench`
and pass one document to measure the reader or two to include tab switching.
Enable `-DCOMPARE=ON` with Qt PDF
installed for `leaflet-bench FILE PAGE`.
Review #link("https://mupdf.com/releases")[MuPDF licensing] and the bundled
dependencies before distributing binaries. Local macOS builds are not notarized.
