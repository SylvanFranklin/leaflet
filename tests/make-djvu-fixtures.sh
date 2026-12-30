#!/bin/sh
# Rebuild the two small, original test documents with Typst, MuPDF tools and
# DjVuLibre. The integration suite uses the checked-in files directly.
set -eu
out=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
cat > field.typ <<'TYPST'
#set page(width: 240pt,height: 320pt,margin:0pt)
#set text(size:20pt,font:"Libertinus Serif")
#place(top+left,dx:20pt,dy:20pt)[Maple leaves]
#place(top+left,dx:20pt,dy:80pt)[Next page]
#pagebreak()
#place(top+left,dx:20pt,dy:20pt)[Silver birch]
TYPST
typst compile field.typ field.pdf
mutool draw -q -r 72 -F pbm -o 'page%d.pbm' field.pdf
cjb2 -dpi 100 page1.pbm maple.djvu
cjb2 -dpi 100 page2.pbm birch.djvu
djvm -c field.djvu maple.djvu birch.djvu
djvused -s field.djvu <<'ZONES'
set-outline
(bookmarks
  ("Leaves" "#1"
     ("Silver birch" "#birch.djvu")))
.
select 1
set-txt
(page 0 0 240 320
 (line 20 277 134 303 (word 20 277 75 303 "Maple") (word 78 277 134 303 "leaves"))
 (line 20 217 115 243 (word 20 217 66 243 "Next") (word 68 217 115 243 "page")))
.
set-ant
(maparea "#2" "Next" (rect 20 217 95 26) (border #FF0000))
.
select 2
set-txt
(page 0 0 240 320 (line 20 277 121 303 (word 20 277 64 303 "Silver") (word 68 277 121 303 "birch")))
.
set-rotation 1
ZONES
cat > scan.typ <<'TYPST'
#set page(width: 320pt, height: 480pt, margin: 0pt)
#rect(width: 320pt, height: 240pt, fill: rgb("#b70735"))
#place(top + left, dy: 240pt, rect(width: 320pt, height: 240pt, fill: rgb("#005baa")))
TYPST
typst compile scan.typ scan.pdf
mutool draw -q -r 72 -F ppm -o scan.ppm scan.pdf 1
c44 -dpi 100 scan.ppm scan.djv
# Keep the test documents out of the library when developing under a scan root.
cp field.djvu "$out/field.djvu.fixture"
cp scan.djv "$out/scan.djv.fixture"
