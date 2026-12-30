<img src="assets/leaflet.png" alt="Leaflet logo" width="112" height="112">

# Leaflet

A keyboard-driven PDF and DjVu reader for macOS and Linux. Search your library by filename, open papers in tabs, and preview a citation without losing your place. Each tab remembers its page, zoom, marks, and search results.

## Reading

Drop a document into Leaflet or press `o` to search your library. Type parts of the filename in any order and press Return to open a match.

Press `⌘T` to open a **Search** tab. Return opens the selected document in that tab. Switch with `⌘1` through `⌘9` and close with `⌘W`. On Linux, use Ctrl in place of Command.

Leaflet reopens your PDF and DjVu tabs in order and returns to the last active document. Search tabs are temporary. Set `restore_tabs = false` under `[window]` to start at the picker.

| Keys | Action |
| --- | --- |
| `j` / `k` | Scroll down or up |
| `K` / `J` | Zoom in or out by 10 percentage points |
| `s` / `S` | Fit the width or the whole page |
| `←` / `→` | Turn pages |
| `42G` | Jump to page 42 |
| `/` then `n` / `N` | Search and step through matches |
| `t` | Search the table of contents |
| `p` then a link label | Preview a destination. Return follows it and Escape closes it |
| `?` | Show shortcuts |

Use a count to repeat a movement. For example, `3K` takes zoom from 100% to 130%.

## Build from source

Install Blood 0.0.22 with its matching standard store, Clang 16 or later, CMake, Qt 6, MuPDF, and DjVuLibre. On Apple silicon, run `brew install cmake qtbase mupdf djvulibre` for the native dependencies.

```sh
blood pkg fetch
cmake -S . -B .build/release -DCMAKE_BUILD_TYPE=Release
cmake --build .build/release -j 4
ctest --test-dir .build/release --output-on-failure
```

On macOS, run `tools/bundle.sh` to produce a standalone app. On Linux, launch `.build/release/leaflet`.

See the [Typst guide](README.typ) for Debian packages, tabs, reference downloads, and preferences. Compile it with `typst compile README.typ Leaflet.pdf`. Copy settings from [config.toml](config.toml) into `~/.config/leaflet/config.toml` to customize the reader.
