#set page(margin: 2cm)
#set text(size: 10pt)
= Leaflet / renderer decision
The interaction budget at 60 Hz is 16.67 ms, or 8.33 ms at 120 Hz.
A rasterizer alone cannot guarantee either budget. The viewer must paint from
memory during navigation and stop queuing obsolete work.

#link("https://mupdf.readthedocs.io/en/latest/reference/c/overview.html")[MuPDF]
records interpreted drawing operations for replay with different transforms
and clipping rectangles. The same list supports text extraction. A document
needs serialized access. Parallel replay requires a locked parent context
and per-thread clones. Display lists retain resources, so keep a small
working set and budget raster memory separately. Its
#link("https://mupdf.com/releases")[AGPL or commercial licensing] needs
consideration before distribution.

#link("https://pdfium.googlesource.com/pdfium/+/main/public/fpdfview.h")[PDFium]
has a permissively licensed public C API, bitmap targets and
#link("https://pdfium.googlesource.com/pdfium/+/main/public/fpdf_progressive.h")[progressive rendering].
Its API requires external serialization. #link("https://doc.qt.io/qt-6/qpdfpagerenderer.html")[Qt PDF]
wraps it with a convenient request queue and optional worker thread.
The comparison below calls QPdfDocument directly to avoid measuring queue delay.

#link("https://poppler.freedesktop.org/api/qt6/classPoppler_1_1Page.html")[Poppler Qt]
offers partial render callbacks, cancellation and subregions, making it
a credible third option. The public Page interface lacks the explicit reusable
display-list boundary useful for zoom and selection. Apple's
#link("https://developer.apple.com/documentation/pdfkit/pdfview")[PDFKit]
provides excellent platform integration but would require a separate engine
and behavioral tests on Linux. These two candidates were assessed by API only.

== Local measurements
Apple silicon, macOS arm64, Qt 6.12.1 and MuPDF 1.28.7. Milliseconds per
1600-pixel-wide page. First sample discarded, median of 20 repeats.
A is a typeset document, B a research paper, C a book. Same page in each row.
#table(columns: 4, align: (left,right,right,right), inset: 4pt,
[Page], [Qt PDF], [MuPDF direct], [MuPDF replay],
[A 2],[13.23],[13.14],[12.66],
[B 1],[8.03],[3.49],[3.09],
[B 2],[6.22],[8.64],[8.20],
[B 5],[2.80],[3.92],[3.50],
[B 10],[60.78],[13.62],[13.37],
[C 1],[0.18],[0.07],[0.06],
[C 2],[1.18],[0.40],[0.34],
[C 5],[0.32],[0.12],[0.10],
[C 10],[1.88],[0.81],[0.49])
Replay won seven rows. Qt PDF led on two paper pages and could be much faster
on a first render (book page 2 took 3.99 ms versus 17.34 ms direct).
This is a small warm-cache sample. Libraries differ in antialiasing and
pixel preparation. List timing follows direct rendering, benefiting from its
cache. Results exclude document opening, compositor and input latency.
Use the optional comparison target on representative documents before
changing backends. Measure first-load latency separately from repeats.

== Viewer measurements
Three final runs on paper B with the release build at 1100 by 900 logical
pixels reached a first raster in 92.72, 97.72 and 87.08 ms. The timer
starts at the file-open request and ends once the image is available to
the widget. The two-page image cache used 15.4 MiB. Alternating between
two cached pages took 0.002 ms at p95 for the in-memory switch alone.
This measures a state change and scheduling a repaint. It does not measure
painting the window or the hardware refresh. The synthetic filename test
ran 100 queries over 10,000 prepacked names, including scoring, filtering
and ordering. Mean query times were 0.403, 0.396 and 0.391 ms across runs.
The benchmark source is in `bench/viewer.cpp`.
