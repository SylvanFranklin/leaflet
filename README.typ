#set page(margin: (x: 22mm, y: 20mm))
#set text(size: 10pt)
#set par(leading: 0.65em)
#let wine = rgb("#991638")
#show heading: it => text(fill: wine, it)
#grid(columns: (1.9cm,1fr), gutter: 8pt, align: horizon,
  image("assets/leaflet.png",width: 1.9cm),
  [#text(size: 26pt, weight: "bold")[Leaflet] #linebreak() A keyboard-driven desktop PDF reader])
#v(4pt)
Launch Leaflet to search your library, drop a PDF into its window or pass a file path on the command line.
On a Mac, use `open -a Leaflet "My Book.pdf"`. The library reads Raymarch’s
`[extensions.pdf]` paths and exclusions, then adds your Leaflet folders. It
never scans `node_modules`. A blank query shows the newest modifications first.
Type parts of the filename in any order. Use arrows or Ctrl-n/p and Return.
Escape from a PDF returns to the picker. In the picker it clears the filter or resumes your document.

== Commands and reference papers
Press `⌘K` (`Ctrl-K` on Linux) in the library or reader. Type fragments of
a command, select with arrows or `Ctrl-N` and `Ctrl-P`, then press Return. Escape dismisses the palette.
Commands that require a PDF are dimmed until one is open.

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
  columns: (35%,65%), stroke: none, inset: 5pt,
  fill: (_,y) => if calc.even(y) { rgb("#f7edef") },
  [`j k h l` · `Ctrl-d/u`], [Scroll down, up, left, right or move half a screen.],
  [`J K` · Space · `Ctrl-f/b`], [Move by page. Counts work, for example `3J`.],
  [`gg` · `G` · `42G`], [Go to the first, last or specified page.],
  [`s` · `S` · `+` · `-`], [Fit the window width for reading, show the whole page, or adjust zoom. The `w` key also fits width.],
  [`o` · `t` · `M` · `[ ]`], [Open the library, float chapters or marks over the page, or step between chapters. Type to filter. Return jumps and Escape dismisses the panel.],
  [`Ctrl-g`], [Briefly show the filename, page and zoom. Reading has no permanent status bar.],
  [`ma` · `'a` · `Ctrl-o/i`], [Set or recall mark a. Jump back or forward.],
  [`/` · `n N` · Escape], [Search document text, visit hits or return to the picker.],
  [`f` · `p`], [Type a link label to follow or preview. Press Return to jump from a preview or Escape to dismiss. Right-click an internal link to preview it.],
  [`y` · `d` / `D`], [Drag or double-click to select. Copy with `y`. Press `D` to look up the selection or type a word. Press Return to edit a lookup, `D` or Escape to dismiss it.],
  [`i` / `I` · `F`], [Switch theme, toggle fullscreen or show the three macOS window buttons. The native window stays resizable with its title hidden.],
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
Use `XDG_CONFIG_HOME` to select another config directory for Leaflet and Raymarch.
The checker verifies TOML, names, types and ranges. It does not test whether paths
exist or run key bindings. Window dimensions apply at startup and when changed.
Set `reader.resume = false` to start each PDF on page one. Positions and marks stay
in the application data directory. Runtime toggles leave TOML untouched.

#pagebreak()
= Extending the dashboard

```toml
[window]
width = 1100
height = 800
fullscreen = false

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
Search `@papers fluids` to limit matches to the named root. A list is a
UTF-8 text file with one PDF path per line. Relative paths resolve beside
the list. Blank lines and lines starting with a hash are ignored.
Another program can maintain these lists without running inside Leaflet.
Use *Rescan library* or Ctrl-r in the dashboard to refresh. The idle dashboard checks every two minutes by default.
Set `refresh_seconds = 0` to disable polling. The initial query applies when
entering the library. A reload preserves a search you have typed. Use `--list` for paths or `--list-tags` for tags and paths.

Click the filters or combine tags with a filename or collection.
Try `@papers #typst #paper #outline sky`. *Outline* counts jump targets,
including nested sections. Press Ctrl-t to open the selected PDF with its chapters
visible. *Locked* means the file needs a password. Type `#locked` to find those files.
Ctrl-i switches theme and Ctrl-d opens the dictionary while you’re in the picker.
*Typst* requires an explicit creator or producer field in PDF properties or XMP.
*Paper* is an estimate based on scholarly identifiers, publication metadata,
the saved download source or a research outline. A multi-page file of up to 100
pages filed as `papers/YYYY-title.pdf` also qualifies. Sparse metadata can
leave a paper untagged. Leaflet reads metadata locally in the background and
caches tags, page and outline counts, and a fingerprint of the path, size and
modification time. PDFs stay untouched.

Dictionary lookup checks the optional `reader.dictionary` glossary first
(one word, a tab, then the definition per line). It then uses macOS Dictionary
Services or local WordNet files. On Debian install `wordnet-base`.
Search and selection require a text layer. The viewer reads one page at a
time, including PDF outlines and embedded links. It has no OCR or PDF editing.

== Build and verify
Install Blood 0.0.22 with its matching standard store, Clang 16 or later,
CMake, Qt 6 Widgets and Test, and MuPDF. On Apple silicon use
`brew install cmake qtbase mupdf`. On Debian 13 install `build-essential`,
`clang`, `git`, `cmake`, `pkg-config`, `qt6-base-dev`, `libmupdf-dev` and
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
For a headless test use `QT_QPA_PLATFORM=offscreen`. Set
`LEAFLET_TEST_DICTIONARY=1` to include live local dictionary checks.
On macOS run `tools/bundle.sh` for an ad hoc signed application with bundled
dependencies. On Debian run `cpack -G DEB` from the build directory.

Blood owns normal-mode commands, counts, key sequences, layout, raster bounds,
link labels, TOML preferences and fuzzy scores. The Qt C++ host manages native
events, workers, drawing, storage and MuPDF. The Objective-C++ adapter handles
Apple file enumeration, dictionary access and window controls.
See `bench/engines.typ` for the engine comparison. Build target `viewer-bench`
and pass a PDF to measure the reader. Enable `-DCOMPARE=ON` with Qt PDF
installed for `leaflet-bench FILE PAGE`.
Review #link("https://mupdf.com/releases")[MuPDF licensing] and the bundled
dependencies before distributing binaries. Local macOS builds are not notarized.
