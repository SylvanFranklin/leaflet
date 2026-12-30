#include "window.h"
#include "pdf.h"
#include "papers.h"
#include "metadata.h"
#include <QTest>
#include <QPdfWriter>
#include <mupdf/pdf.h>
#include <stdexcept>
#ifdef Q_OS_MACOS
bool checkLights(QWidget *widget, bool visible);
#endif
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) qFatal("Failed at line %d: %s", __LINE__, #x);                                             \
    } while (0)
#define WAIT(x) CHECK(QTest::qWaitFor([&] { return (x); }, 10000))

static void put(QString path, QByteArray text) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly));
    CHECK(f.write(text) == text.size());
}
static void makePdf(QString path) {
    QPdfWriter out(path);
    out.setResolution(72);
    QPainter p(&out);
    p.setFont(QFont("Arial", 18));
    for (int i = 1; i <= 5; i++) {
        if (i > 1) CHECK(out.newPage());
        p.drawText(65, 90, QString("A field guide to trees · %1").arg(i));
        if (i == 1) {
            p.save();
            p.setFont(QFont("Times New Roman", 14));
            p.drawText(QRect(65, 125, 400, 520), Qt::TextWordWrap,
                       "Look first at how the leaves meet the twig. A pair at the same height on opposite "
                       "sides of a stem suggests an ash or a dogwood. A single leaf at each node points "
                       "to a different group of trees.\n\n"
                       "In winter, the same pattern is visible in the buds and the scars left by fallen "
                       "leaves. Choose a twig from the edge of the crown, where the last season’s growth "
                       "can still be traced back to a ring of small scales.\n\n"
                       "Bark changes as a tree grows. The smooth silver surface of a young trunk may be "
                       "deeply furrowed by the time the first branches reach the canopy.");
            p.restore();
        }
        if (i == 3) p.drawText(80, 705, "maple");
    }
}

static void writePdf(const QString &file, const QList<QByteArray> &objects, const QByteArray &info = {}) {
    QByteArray pdf = "%PDF-1.7\n",
               xref = "xref\n0 " + QByteArray::number(objects.size() + 1) + "\n0000000000 65535 f \n";
    int id = 1;
    for (const auto &object : objects) {
        xref += QByteArray::number(pdf.size()).rightJustified(10, '0') + " 00000 n \n";
        pdf += QByteArray::number(id++) + " 0 obj\n" + object + "\nendobj\n";
    }
    pdf += xref + "trailer\n<< /Root 1 0 R /Size " + QByteArray::number(id) + info + " >>\nstartxref\n" +
           QByteArray::number(pdf.size()) + "\n%%EOF\n";
    put(file, pdf);
}

// A real PDF destination and outline item keep the preview test independent
// of optional system tools and of any personal documents.
static void linkedPdf(const QString &file) {
    QList<QByteArray> objects = {
        "<< /Type /Catalog /Pages 2 0 R /Outlines 6 0 R >>",
        "<< /Type /Pages /Count 2 /Kids [3 0 R 4 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 540 720] /Annots [5 0 R] /Resources << >> >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 720 540] /Resources << >> >>",
        "<< /Type /Annot /Subtype /Link /Rect [60 500 180 560] /Dest [4 0 R /Fit] >>",
        "<< /Type /Outlines /First 7 0 R /Last 7 0 R /Count 2 >>",
        "<< /Title (Field notes) /Parent 6 0 R /Dest [3 0 R /Fit] /First 8 0 R /Last 8 0 R /Count 1 >>",
        "<< /Title (References) /Parent 7 0 R /Dest [4 0 R /Fit] >>",
        "<< /Creator (Typst 0.15.1) /arXivID (2301.01234v2) >>"};
    writePdf(file, objects, " /Info 9 0 R");
}

// Create a password-protected copy with an outline for the picker and unlock flow.
static void lockedPdf(const QString &source, const QString &target) {
    auto *ctx = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
    CHECK(ctx);
    auto options = pdf_default_write_options;
    options.do_encrypt = PDF_ENCRYPT_AES_256;
    qstrncpy(options.upwd_utf8, "trees", sizeof(options.upwd_utf8));
    qstrncpy(options.opwd_utf8, "woods", sizeof(options.opwd_utf8));
    auto input = source.toUtf8(), output = target.toUtf8();
    pdf_document *doc = nullptr;
    fz_var(doc);
    fz_try(ctx) {
        doc = pdf_open_document(ctx, input.constData());
        pdf_save_document(ctx, doc, output.constData(), &options);
    }
    fz_always(ctx) {
        pdf_drop_document(ctx, doc);
    }
    fz_catch(ctx) {
        qFatal("Cannot create test PDF: %s", fz_caught_message(ctx));
    }
    fz_drop_context(ctx);
}

static void taggedPdf(const QString &file, const QByteArray &info, const QByteArray &properties = {}) {
    QByteArray xmp =
        R"(<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#" xmlns:xmp="http://ns.adobe.com/xap/1.0/" xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:prism="http://prismstandard.org/namespaces/basic/2.0/">)" +
        properties + "</rdf:RDF>";
    writePdf(file,
             {"<< /Type /Catalog /Pages 2 0 R /Metadata 6 0 R >>",
              "<< /Type /Pages /Count 2 /Kids [3 0 R 4 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 540 720] /Resources << >> >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 540 720] /Resources << >> >>",
              "<< " + info + " >>",
              "<< /Type /Metadata /Subtype /XML /Length " + QByteArray::number(xmp.size()) + " >>\nstream\n" +
                  xmp + "\nendstream"},
             " /Info 5 0 R");
}

class Smoke {
    static void prepareWindow(Window &w) {
        w.setAttribute(Qt::WA_ShowWithoutActivating);
        // Keep live mouse and trackpad events out of the native test window.
        // QtTest sends its simulated events directly to each target control.
        w.setWindowFlag(Qt::WindowTransparentForInput);
    }

    // The field fixture is a tiny, self-contained two-page book. The second page has
    // a 90 degree rotation and is referenced by file ID from a nested bookmark.
    static void djvu(const QString &root) {
        const QString dir = root + "/Mixed";
        const QString path = dir + "/Maple.dJvU";
        CHECK(QDir().mkpath(dir + "/node_modules/pkg"));
        CHECK(QFile::copy(":/tests/field.djvu.fixture", path));
        CHECK(QFile::copy(path, dir + "/node_modules/pkg/hidden.djvu"));
        CHECK(QFile::copy(":/tests/scan.djv.fixture", root + "/Silver.DJV"));
        put(root + "/books.txt", "Silver.DJV\nMixed/Maple.dJvU\nMixed/node_modules/pkg/hidden.djvu\n");
        linkedPdf(dir + "/Field guide.pdf");
        put(dir + "/skip.djvutxt", "not a book");
        put(root + "/leaflet/config.toml",
            ("[reader]\ndark=false\ntraffic_lights=false\n[library]\nraymarch=false\npaths=['" + dir +
             "']\nlists=['" + root + "/books.txt']\n")
                .toUtf8());
        auto book = Document::open(path);
        CHECK(book->error.isEmpty() && book->count == 2 && !book->locked);
        auto chapters = book->chapters();
        CHECK(chapters.size() == 2 && chapters[1].depth == 1 && chapters[1].page == 2);
        const auto info = book->info(1);
        CHECK(info.size == QSize(240, 320) && book->info(2).size == QSize(320, 240));
        CHECK(info.links.size() == 1 && info.links[0].page == 2);
        CHECK(info.links[0].box == QRectF(20, 77, 95, 26));
        const auto size = info.size.toSize() * 3;
        auto full = book->render(1, size, QRect({}, size), false);
        CHECK(full.size() == size && full.pixelColor(0, 0) == Qt::white);
        const QRect region(27, 50, 479, 197);
        auto snippet = book->render(1, size, region, false);
        CHECK(snippet == full.copy(region));
        snippet.invertPixels();
        CHECK(snippet == book->render(1, size, region, true));
        const auto hits = book->find(1, "MAPLE");
        CHECK(hits.size() == 1 && hits[0] == QRectF(20, 17, 55, 26));
        CHECK(book->find(1, "maple leaves").size() == 1 && book->find(2, "maple").isEmpty());
        CHECK(book->select(1, hits[0].center(), {}, true).text == "Maple");
        CHECK(book->select(1, {100, 28}, {28, 28}, false).text == "Maple leaves");
        CHECK(book->select(1, {2, 2}, {}, true).text.isEmpty());
        auto rotated = book->find(2, "birch");
        CHECK(rotated.size() == 1 && rotated.first() == QRectF(17, 119, 26, 53));
        auto second = book->render(2, {320, 240}, {0, 0, 320, 240}, false);
        CHECK(!second.isNull());
        auto patch = second.copy(rotated[0].toRect());
        auto white = patch;
        white.fill(Qt::white);
        CHECK(patch != white);
        // Image-only documents still render in color without a text layer.
        auto scan = Document::open(root + "/Silver.DJV");
        CHECK(scan->count == 1 && scan->chapters().isEmpty() && scan->info(1).links.isEmpty());
        CHECK(scan->find(1, "tree").isEmpty() && scan->select(1, {25, 30}, {}, true).text.isEmpty());
        const QSize small(160, 240);
        auto color = scan->render(1, small, QRect({}, small), false);
        CHECK(color.size() == small && color.pixelColor(20, 20).red() > 150);
        CHECK(color.pixelColor(20, 200).blue() > 130);
        const QRect crop(21, 35, 113, 146);
        color.invertPixels();
        CHECK(scan->render(1, small, crop, true) == color.copy(crop));
        put(root + "/broken.djvu", "not a DjVu file");
        CHECK(!Document::open(root + "/broken.djvu")->error.isEmpty());
        Window w;
        prepareWindow(w);
        w.show();
        WAIT(!w.scanning && !w.tagging);
        CHECK(w.matches.size() == 3 && w.palette().window().color() == Qt::black);
        w.grab().save("mixed-picker.png");
        w.input.setText("#DJVU");
        CHECK(w.matches.size() == 2);
        w.input.setText("#djvu #outline");
        CHECK(w.matches.size() == 1 && w.books[w.matches.first()].name == "Maple");
        w.input.setText("#djvu maple");
        CHECK(w.matches.size() == 1);
        auto details = w.books[w.matches.first()].details;
        CHECK(details.tags == (Book::DjVu | Book::Outline) && details.pages == 2 && details.chapters == 2);
        QTest::keyClick(&w.input, Qt::Key_Return);
        WAIT(w.framePage == 1 && w.chaptersReady);
        CHECK(!w.frameDark && w.frame.pixelColor(0, 0) == Qt::white);
        CHECK(w.grab().toImage().pixelColor(0, 0) == Qt::black);
        w.grab().save("djvu-light.png");
        QTest::keyClicks(&w, "t");
        CHECK(w.matches.size() == 2 && w.input.palette().text().color() == Qt::white);
        w.grab().save("djvu-outline.png");
        QTest::keyClick(&w.input, Qt::Key_Escape);
        QTest::keyClicks(&w, "fa");
        WAIT(w.framePage == 2);
        w.action("I");
        WAIT(w.frameDark);
        CHECK(w.frame.pixelColor(0, 0) == Qt::black);
        w.search("maple");
        WAIT(!w.searching && w.hit == 0 && w.framePage == 1);
        CHECK(w.hits.size() == 1 && w.hits.first().box == hits.first());
        w.grab().save("djvu-hit.png");
        w.action("Escape");
        CHECK(w.mode == Window::Library && w.palette().window().color() == Qt::black);
        w.input.setText("field");
        w.runPaletteCommand(":set light");
        CHECK(w.mode == Window::Library && !w.prefs.darkPages && w.input.text() == "field");
        CHECK(w.palette().window().color() == Qt::black && w.matches.size() == 1);
        w.runPaletteCommand(":dark");
        CHECK(w.mode == Window::Library && w.prefs.darkPages && w.input.text() == "field");
        QTest::keyClick(&w.input, Qt::Key_Return);
        WAIT(w.mode == Window::Reading && !w.opening && w.framePage == 1);
        CHECK(w.path.endsWith(".pdf") && w.frameDark);
    }
    static void libraryTags(const QString &root) {
        const auto base = QDir(root).canonicalPath() + "/Shelf";
        const auto cache = root + "/tag-cache";
        const auto field = base + "/Journal/Field study of ancient oaks.pdf";
        taggedPdf(field, "/Creator (Typst 0.15.1)",
                  R"(<rdf:Description prism:doi="10.1234/abc" prism:publicationName="Ecology"/>)");
        taggedPdf(base + "/Notes on leaf shape.pdf", "",
                  R"(<rdf:Description><xmp:CreatorTool>Typst 0.14</xmp:CreatorTool></rdf:Description>)");
        taggedPdf(base + "/Winter survival.pdf", "/arXivID (2301.01234v2)");
        taggedPdf(
            base + "/A manual for Typst.pdf", "/Title (Typst) /DOI (10.1234/manual)",
            R"(<rdf:Description><dc:creator><rdf:Seq><rdf:li>Typst 0.15.1</rdf:li></rdf:Seq></dc:creator></rdf:Description>)");
        taggedPdf(
            base + "/Forest dynamics.pdf", "/Producer (Typst)",
            R"(<rdf:Description><dc:type><rdf:Bag><rdf:li>journal-article</rdf:li></rdf:Bag></dc:type></rdf:Description>)");
        taggedPdf(base + "/papers/1997-canopy.pdf", "/Creator (TeX)");
        taggedPdf(base + "/papers/Reading list.pdf", "/Creator (TeX)");
        taggedPdf(base + "/node_modules/Skipped.pdf", "/Creator (Typst)");
        const auto nested = base + "/Nested field notes.pdf";
        linkedPdf(nested);
        lockedPdf(nested, base + "/Private field notes.pdf");
        writePdf(
            base + "/Website.pdf",
            {"<< /Type /Catalog /Pages 2 0 R /Outlines 4 0 R >>", "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
             "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 540 720] /Resources << >> >>",
             "<< /Type /Outlines /First 5 0 R /Last 6 0 R /Count 2 >>",
             "<< /Title (Website) /Parent 4 0 R /Next 6 0 R /A << /S /URI /URI (https://example.org) >> >>",
             "<< /Title ( ) /Parent 4 0 R /Prev 5 0 R /Dest [3 0 R /Fit] >>"});
        put(root + "/leaflet/config.toml", ("[library]\nraymarch=false\npaths=['" + base +
                                            "']\n[collections]\njournal='" + base + "/Journal'")
                                               .toUtf8());
        auto settings = Settings::load(root);
        auto books = scan(settings);
        CHECK(books.size() == 10);
        auto lookupTags = [&](QString name) {
            for (const auto &book : std::as_const(books))
                if (book.name == name) return book.details.tags;
            return -1;
        };
        auto apply = [&](const TagIndex::Batch &changes, bool) {
            for (auto [index, tags] : changes)
                books[index].details = tags;
        };
        TagIndex index(books, cache);
        CHECK(index.pending());
        index.run([] { return true; }, [](const TagIndex::Batch &, bool) { CHECK(false); });
        index.run([] { return false; }, apply);
        CHECK(lookupTags("Field study of ancient oaks") == (Book::Paper | Book::Typst));
        CHECK(lookupTags("Notes on leaf shape") == Book::Typst);
        CHECK(lookupTags("Winter survival") == Book::Paper);
        CHECK(lookupTags("A manual for Typst") == 0);
        CHECK(lookupTags("Forest dynamics") == (Book::Paper | Book::Typst));
        CHECK(lookupTags("1997-canopy") == Book::Paper && lookupTags("Reading list") == 0);
        CHECK(lookupTags("Nested field notes") == (Book::Paper | Book::Typst | Book::Outline));
        CHECK(lookupTags("Private field notes") == Book::Locked);
        CHECK(lookupTags("Website") == 0);
        books = scan(settings);
        TagIndex warm(books, cache);
        CHECK(!warm.pending() && lookupTags("Notes on leaf shape") == Book::Typst);
        for (const auto &book : std::as_const(books)) {
            if (book.path == nested) CHECK(book.details.chapters == 2 && book.details.pages == 2);
            if (book.details.tags & Book::Locked) CHECK(!book.details.pages && !book.details.chapters);
            if (book.name == "Website") CHECK(!book.details.chapters && book.details.pages == 1);
        }
        Window w;
        prepareWindow(w);
        w.resize(1050, 820);
        w.show();
        WAIT(!w.scanning && !w.tagging && w.matches.size() == 10);
        CHECK(w.onlyPapers.isVisible() && w.onlyTypst.isVisible() && w.onlyOutline.isVisible());
        CHECK(w.indexAt({100, Window::pickerTop - 1}) == -1);
        CHECK(w.indexAt({100, Window::pickerTop}) == 0);
        CHECK(w.indexAt({100, Window::pickerTop + Window::pickerRow}) == 1);
        CHECK(w.indexAt({100, w.height() - 2}) == -1);
        w.grab().save("library-tags.png");
        QTest::mouseClick(&w.onlyPapers, Qt::LeftButton);
        CHECK(w.matches.size() == 5 && w.onlyPapers.isChecked());
        QTest::mouseClick(&w.onlyTypst, Qt::LeftButton);
        CHECK(w.matches.size() == 3 && w.onlyTypst.isChecked());
        QTest::mouseClick(&w.onlyOutline, Qt::LeftButton);
        CHECK(w.matches.size() == 1 && w.onlyOutline.isChecked() && w.books[w.matches[0]].path == nested);
        QTest::mouseClick(&w.onlyOutline, Qt::LeftButton);
        CHECK(w.matches.size() == 3 && !w.onlyOutline.isChecked());
        QTest::keyClicks(&w.input, "oak");
        CHECK(w.matches.size() == 1 && w.books[w.matches[0]].name.contains("oaks"));
        w.input.setText("#PAPER @journal #Typst fld");
        CHECK(w.matches.size() == 1 && w.onlyPapers.isChecked() && w.onlyTypst.isChecked());
        QTest::mouseClick(&w.onlyPapers, Qt::LeftButton);
        CHECK(!w.onlyPapers.isChecked() && !w.input.text().contains("#paper", Qt::CaseInsensitive));
        w.input.setText("#typst");
        CHECK(w.matches.size() == 4);
        QTest::keyClick(&w.input, Qt::Key_Down);
        const auto choice = w.books[w.matches[w.selected]].path;
        w.input.setCursorPosition(2);
        w.load();
        WAIT(!w.scanning && !w.tagging);
        CHECK(w.input.cursorPosition() == 2 && w.input.text() == "#typst");
        CHECK(w.books[w.matches[w.selected]].path == choice);
        w.resize(490, 520);
        CHECK(w.capacity() >= 10);
        CHECK(w.input.width() >= 200 && w.input.geometry().right() < w.onlyPapers.x());
        w.grab().save("small-tags.png");
        QTest::keyClick(&w.input, Qt::Key_Escape);
        CHECK(!w.onlyTypst.isChecked() && w.matches.size() == 10);
        w.input.setText("#OutLine #typst notes");
        CHECK(w.matches.size() == 1 && w.onlyOutline.isChecked());
        w.grab().save("outline-picker.png");
        QTest::keyClick(&w.input, Qt::Key_T, Qt::ControlModifier);
        WAIT(w.mode == Window::Contents && w.chapters.size() == 2 && w.framePage == 1);
        CHECK(w.path == nested && !w.onlyOutline.isVisible() && w.chapters.last().depth == 1);
        QTest::keyClicks(&w.input, "ref");
        QTest::keyClick(&w.input, Qt::Key_Return);
        WAIT(w.mode == Window::Reading && w.framePage == 2);
        QTest::keyClick(&w, Qt::Key_Escape);
        w.input.setText("#locked");
        CHECK(w.matches.size() == 1 && w.books[w.matches[0]].details.tags == Book::Locked);
        QTest::keyClick(&w.input, Qt::Key_T, Qt::ControlModifier);
        WAIT(w.mode == Window::Password && w.input.echoMode() == QLineEdit::Password);
        QTest::keyClicks(&w.input, "trees");
        QTest::keyClick(&w.input, Qt::Key_Return);
        WAIT(w.mode == Window::Contents && w.chapters.size() == 2 && w.framePage == 1);
        CHECK(w.input.echoMode() == QLineEdit::Normal && w.input.text().isEmpty());
        QTest::keyClick(&w.input, Qt::Key_Escape);
        QTest::keyClick(&w, Qt::Key_Escape);
        CHECK(w.mode == Window::Library);
        taggedPdf(field, "/Producer (Another editor)");
        books = scan(settings);
        TagIndex changed(books, cache);
        CHECK(changed.pending());
        changed.run([] { return false; }, apply);
        CHECK(lookupTags("Field study of ancient oaks") == 0);
        w.input.setText("#typst #paper forest");
        w.load();
        WAIT(!w.scanning && !w.tagging);
        CHECK(w.input.text() == "#typst #paper forest" && w.matches.size() == 1);
        QTest::keyClick(&w.input, Qt::Key_Return);
        WAIT(w.mode == Window::Reading && w.framePage == 1);
        CHECK(!w.onlyPapers.isVisible() && !w.onlyTypst.isVisible() && !w.onlyOutline.isVisible());
    }
    static void dictionary(Window &w, const QString &glossary) {
        auto &panel = w.dictionary;
        const auto page = w.grab().toImage();
        const auto frame = w.frame.cacheKey();
        w.prefs.dictionary = glossary;
        w.selection.text = "maple";
        QTest::keyClicks(&w, "D");
        WAIT(panel.isVisible() && panel.result.toPlainText() == "a tree");
        CHECK(w.focusWidget() == &panel.result);
        CHECK(panel.word.text() == "maple" && panel.box.contains(panel.result.geometry()));
        CHECK(w.mode == Window::Reading && w.frame.cacheKey() == frame);
        QTest::keyClicks(w.focusWidget(), "d");
        CHECK(panel.isHidden() && w.grab().toImage() == page && w.focusWidget() == &w);
        // Closing a pending lookup must also discard its queued result.
        w.action("D");
        w.action("D");
        w.files.waitForDone();
        QCoreApplication::processEvents();
        CHECK(panel.isHidden() && panel.result.toPlainText().isEmpty());
        w.selection = {};
        QTest::keyClicks(&w, "d");
        CHECK(panel.isVisible() && panel.word.isVisible() && panel.result.isHidden());
        CHECK(w.focusWidget() == &panel.word);
        QTest::keyClicks(w.focusWidget(), "dogwood");
        QTest::keyClick(w.focusWidget(), Qt::Key_Return);
        WAIT(panel.result.toPlainText().startsWith("A tree or shrub"));
        CHECK(w.focusWidget() == &panel.result);
        CHECK(panel.box.contains(panel.result.geometry()) && w.rect().contains(panel.box));
        w.grab().save("dictionary.png");
        QTest::keyClick(w.focusWidget(), Qt::Key_Return);
        CHECK(w.focusWidget() == &panel.word);
        CHECK(panel.word.selectedText() == "dogwood");
        QTest::keyClicks(&panel.word, "maple");
        QTest::keyClick(&panel.word, Qt::Key_Return);
        WAIT(panel.result.toPlainText() == "a tree");
        QTest::keyClick(&panel.result, Qt::Key_Escape);
        CHECK(panel.isHidden() && w.mode == Window::Reading && w.grab().toImage() == page);
        QTest::keyClicks(&w, "D");
        QTest::keyClicks(&panel.word, "D");
        CHECK(panel.isHidden());
        w.action(":define maple");
        WAIT(panel.result.toPlainText() == "a tree");
        QTest::mouseClick(&panel, Qt::LeftButton, Qt::NoModifier, QPoint(8, 12));
        CHECK(panel.isHidden() && w.mode == Window::Reading && w.grab().toImage() == page);
        w.action(":define forest");
        WAIT(panel.result.verticalScrollBar()->maximum() > 0);
        auto size = w.size();
        w.resize(w.minimumSize());
        CHECK(w.rect().contains(panel.box) && panel.box.contains(panel.result.geometry()));
        const auto y = w.r.y;
        QTest::keyClicks(w.focusWidget(), "j");
        CHECK(panel.result.verticalScrollBar()->value() > 0 && w.r.y == y);
        QTest::keyClicks(w.focusWidget(), "k");
        CHECK(panel.result.verticalScrollBar()->value() == 0);
        QTest::keyClicks(w.focusWidget(), "D");
        CHECK(panel.isHidden() && w.mode == Window::Reading);
        w.resize(size);
    }
    static void panels(Window &w) {
        WAIT(w.chaptersReady);
        const auto page = w.grab().toImage();
        CHECK(w.r.width == w.width() && w.r.height == w.height() && w.paper().left() == 0);
        CHECK(w.r.fit_width && w.r.y == 80);
        const auto pageID = w.frame.cacheKey();
        const auto title = w.windowTitle();
        QTest::keyClicks(&w, "t");
        CHECK(w.mode == Window::Contents && w.windowTitle() == title && w.matches.isEmpty());
        QTest::keyClicks(&w.input, "bud");
        // Simulate an outline arriving after the first few keystrokes.
        w.chapters = {{"A field guide to trees", 1}, {"Leaves and stems", 1, 1},    {"Winter buds", 2, 1},
                      {"Bark and sapwood", 3, 1},    {"Identifying evergreens", 4}, {"Further reading", 5}};
        w.list(Window::Contents);
        CHECK(w.input.text() == "bud" && w.matches.size() == 1);
        w.input.clear();
        auto box = w.navigatorBox();
        CHECK(w.selected == 1 && box.contains(w.input.geometry()) && box.width() < w.width());
        auto overlay = w.grab().toImage();
        overlay.save("chapters.png");
        CHECK(overlay != page && w.frame.cacheKey() == pageID);
        // The text below the floating panel must be the actual reading view.
        QRect bottom(0, overlay.height() * 2 / 3, overlay.width(), overlay.height() / 3);
        CHECK(overlay.copy(bottom) == page.copy(bottom));
        QTest::keyClicks(&w.input, "ever");
        CHECK(w.navigatorBox().top() == box.top() && w.navigatorBox().height() < box.height());
        QTest::keyClick(&w.input, Qt::Key_Escape);
        CHECK(w.mode == Window::Reading && w.r.y == 80 && w.r.page == 1 && w.r.fit_width);
        CHECK(w.grab().toImage() == page);
        QTest::keyClicks(&w, "t");
        QTest::mouseClick(&w, Qt::LeftButton, Qt::NoModifier, QPoint(10, 40));
        CHECK(w.mode == Window::Reading && w.r.page == 1 && !w.dragging);
        QTest::keyClicks(&w, "M");
        CHECK(w.mode == Window::Marks && w.navigatorBox().contains(w.input.geometry()));
        QTest::keyClick(&w.input, Qt::Key_Escape);
        CHECK(w.grab().toImage() == page);
        QTest::keyClicks(&w, "/");
        CHECK(w.mode == Window::Search && w.promptBox().contains(w.input.geometry()));
        QTest::keyClick(&w.input, Qt::Key_Escape);
        CHECK(w.grab().toImage() == page);
        QTest::keyClick(&w, Qt::Key_G, Qt::ControlModifier);
        CHECK(w.message.contains("Forest.PDF") && w.message.contains("1 / 5") && w.toast.isActive());
        QTest::keyClicks(&w, "t");
        QTest::keyClick(&w.input, Qt::Key_Down);
        CHECK(w.selected == 2);
        QTest::keyClick(&w.input, Qt::Key_Return);
        WAIT(w.mode == Window::Reading && w.framePage == 2);
        QTest::keyClicks(&w, "t");
        CHECK(w.selected == 2);
        QTest::mouseClick(&w, Qt::LeftButton, Qt::NoModifier,
                          w.navigatorBox().topLeft() + QPoint(20, Window::navigatorHeader + 10));
        WAIT(w.mode == Window::Reading && w.framePage == 1);
        QTest::keyClicks(&w, "I");
        WAIT(w.frameDark);
        w.grab().save("seamless-dark.png");
        QTest::keyClicks(&w, "t");
        w.grab().save("chapters-dark.png");
        for (int i = 0; i < 40; ++i)
            w.chapters.append({QString("Appendix %1").arg(i), 5});
        w.list(Window::Contents);
        w.resize(510, 380);
        WAIT(w.r.width == 510 && w.r.height == 380);
        CHECK(w.rect().contains(w.navigatorBox()) && w.navigatorBox().contains(w.input.geometry()));
        QTest::keyClick(&w.input, Qt::Key_PageDown);
        CHECK(w.first > 0 && w.selected < w.first + w.capacity());
        QTest::keyClick(&w.input, Qt::Key_Escape);
        CHECK(w.mode == Window::Reading && w.r.page == 1);
        w.resize(960, 760);
        WAIT(w.r.width == 960 && w.r.height == 760);
        QTest::keyClicks(&w, "i");
        WAIT(!w.frameDark);
        w.chapters.clear();
    }

  public:
    static void run(QString root) {
        {
            const auto config = root + "/leaflet/config.toml";
            put(config, "[window]\nwidth=720\n[library]\nraymarch=false\nquery='#paper'\nrefresh_seconds=0");
            Window w;
            CHECK(w.width() == 720 && !w.refresh.isActive() && w.input.text() == "#paper");
            w.input.setText("my search");
            QSaveFile replacement(config);
            CHECK(replacement.open(QIODevice::WriteOnly));
            replacement.write("[reader]\nzoom=130\nresume=false\n[library]\nraymarch=false");
            CHECK(replacement.commit());
            WAIT(w.r.zoom == 130);
            CHECK(!w.prefs.resume && w.refresh.isActive() && w.input.text() == "my search");
            put(config, "[reader]\nzoom='oops'");
            WAIT(w.message.contains("reader.zoom"));
            CHECK(w.r.zoom == 130);
            put(config, "[reader]\nzoom=150\n[library]\nraymarch=false");
            WAIT(w.r.zoom == 150);
        }
        auto base = root + "/Books";
        auto path = base + "/Forest.PDF";
        put(base + "/sub/Distant.pdf", "sample");
        put(base + "/.hidden/no.pdf", "sample");
        put(base + "/node_modules/x/no.pdf", "sample");
        put(base + "/excluded/no.pdf", "sample");
        put(base + "/node_modules_notes/Field.pdf", "sample");
        CHECK(QFile::link(base + "/node_modules/x", root + "/alias"));
        makePdf(path);
        CHECK(Papers::resolve("arXiv:2510.23881v1").url == QUrl("https://arxiv.org/pdf/2510.23881v1"));
        CHECK(Papers::resolve("Author. doi:10.1038/nature14539.").url.path().endsWith("nature14539"));
        CHECK(Papers::resolve("A field guide to trees").search);
        CHECK(!Papers::resolve("https://example.org/forest.pdf").metadata);
        QFile source(path);
        CHECK(source.open(QIODevice::ReadOnly));
        auto bytes = source.readAll();
        const auto folder = root + "/received";
        CHECK(Papers::store(folder, "Not a paper", "<html>").isEmpty());
        auto saved = Papers::store(folder, "../../Forest", bytes);
        CHECK(!saved.isEmpty() && QFileInfo(saved).absolutePath() == folder);
        CHECK(Papers::store(folder, "../../Forest", bytes) == saved);
        put(saved, "keep this");
        CHECK(Papers::store(folder, "../../Forest", bytes) != saved && QFileInfo(saved).size() == 9);
        put(root + "/raymarch/config.toml",
            ("[extensions.pdf]\npaths=['" + base + "','" + base + "/sub','" + base + "/node_modules/x','" +
             root + "/alias']\nexclude=['excluded']")
                .toUtf8());
        put(root + "/leaflet/config.toml", "[reader]\ntraffic_lights=false\nscroll_step=80\n[keys]\nx='J'");
        auto settings = Settings::load(root);
        CHECK(settings.warning.isEmpty() && settings.roots.size() == 4 && settings.step == 80);
        auto books = scan(settings);
        CHECK(books.size() == 3);
        CHECK(ranked(QByteArray("first\0forest\0", 13), 2, "FoR") == QVector<int>{1});
        put(root + "/dict.tsv",
            "maple\ta tree\ndogwood\tA tree or shrub of the genus Cornus. Most species have opposite leaves "
            "with curved veins that run toward the tip.\nforest\t" +
                QByteArray("Trees, shrubs and other vegetation. ").repeated(100) + "\n");
        CHECK(lookup("Maple", root + "/dict.tsv") == "a tree");
        if (qEnvironmentVariableIsSet("LEAFLET_TEST_DICTIONARY")) {
            CHECK(!lookup("maple", {}).isEmpty());
            CHECK(!lookup("jump", {}).isEmpty());
        }
        put(root + "/outside/Curated.pdf", "sample");
        put(root + "/reading.txt", "outside/Curated.pdf\nBooks/Forest.PDF\nBooks/node_modules/x/no.pdf\n");
        auto withList = settings;
        withList.lists << root + "/reading.txt";
        CHECK(scan(withList).size() == 4);
        Pdf doc(path);
        CHECK(doc.count == 5);
        auto size = doc.info(1).size.toSize();
        auto page = doc.render(1, size, QRect({}, size), false);
        CHECK(!page.isNull());
        QRect clip(62, 70, 170, 60);
        auto part = doc.render(1, size, clip, false);
        CHECK(part == page.copy(clip));
        auto inverted = doc.render(1, size, clip, true);
        part.invertPixels();
        CHECK(part == inverted);
        auto boxes = doc.find(3, "maple");
        CHECK(boxes.size() == 1);
        auto center = boxes[0].center();
        CHECK(doc.select(3, center, center, true).text.contains("maple"));
        {
            Window w;
            prepareWindow(w);
            w.show();
            WAIT(!w.scanning && w.matches.size() == 3);
            CHECK(w.prefs.darkPages);
            CHECK(w.palette().window().color() == Qt::black);
            CHECK(w.palette().windowText().color() == Qt::white);
            CHECK(QFontInfo(w.font()).fixedPitch());
            CHECK(QFontInfo(w.input.font()).fixedPitch());
            w.resize(1600, 800);
            CHECK(w.input.width() > 1200 && w.input.geometry().right() < w.onlyPapers.x());
            CHECK(w.onlyOutline.geometry().right() == w.width() - Window::pickerInset - 12);
            auto dashboard = w.grab();
            auto pixels = dashboard.toImage();
            CHECK(pixels.pixelColor(1, 1) == Qt::black);
            // Inspect both ends of the selected row on wide, high-DPI displays.
            auto ratio = dashboard.devicePixelRatio();
            for (int x : {Window::pickerInset + 4, w.width() - Window::pickerInset - 4})
                CHECK(pixels.pixelColor(qRound(x * ratio),
                                        qRound((Window::pickerTop + Window::pickerRow / 2) * ratio)) ==
                      QColor("#680d2a"));
            dashboard.save("dashboard.png");
            w.resize(960, 760);
            CHECK(w.capacity() >= 17);
            CHECK(w.input.width() > 600 && w.input.geometry().right() < w.onlyPapers.x());
            w.prefs.collections["notes"] = QFileInfo(base + "/sub").canonicalFilePath();
            w.input.setText("@notes dis");
            w.commandPalette();
            auto palette = w.findChild<QDialog *>("commands");
            CHECK(palette);
            auto field = palette->findChild<QLineEdit *>();
            auto commands = palette->findChild<QListWidget *>();
            CHECK(commands->count() >= 40);
            field->setText("open");
            for (auto modifier : {Qt::MetaModifier, Qt::ControlModifier}) {
                const int start = commands->currentRow();
                QTest::keyClick(field, Qt::Key_N, modifier);
                CHECK(commands->currentRow() != start);
                QTest::keyClick(field, Qt::Key_P, modifier);
                CHECK(commands->currentRow() == start && field->text() == "open");
            }
            field->setText("dwnld ppr");
            CHECK(commands->currentItem() && commands->currentItem()->data(Qt::UserRole) == "download");
            palette->grab().save("palette.png");
            QTest::keyClick(field, Qt::Key_Escape);
            CHECK(w.input.text() == "@notes dis");
            CHECK(w.matches.size() == 1);
            QTest::keyClick(&w.input, Qt::Key_D, Qt::ControlModifier);
            CHECK(w.dictionary.isVisible() && w.prefs.darkPages);
            QTest::keyClick(&w.dictionary.word, Qt::Key_Escape);
            CHECK(w.dictionary.isHidden() && w.input.text() == "@notes dis" && w.matches.size() == 1);
            QTest::keyClick(&w.input, Qt::Key_I, Qt::ControlModifier);
            CHECK(!w.prefs.darkPages && w.input.text() == "@notes dis");
            w.input.clear();
            w.action(":set dark");
            CHECK(w.prefs.darkPages);
            w.action(":set light");
            CHECK(!w.prefs.darkPages);
            CHECK(w.palette().window().color() == Qt::black && w.palette().text().color() == Qt::white);
            CHECK(w.dictionary.result.palette().base().color() == Qt::black);
            CHECK(QApplication::palette().window().color() == Qt::black);
#ifdef Q_OS_MACOS
            if (qApp->platformName() == "cocoa") {
                CHECK(checkLights(&w, false));
                w.action(":lights");
                CHECK(checkLights(&w, true));
                w.action(":lights");
            }
#endif
            QTest::keyClicks(&w.input, "frst");
            CHECK(w.matches.size() == 1);
            QTest::keyClick(&w.input, Qt::Key_Return);
            if (!QTest::qWaitFor([&] { return w.framePage == 1 && !w.frame.isNull(); }, 10000)) {
                qFatal("Open failed. Mode %d, opening %d, frame %d, page %d, query %s, file %s, requested "
                       "%s, message %s",
                       int(w.mode), w.opening, w.framePage, int(w.r.page), qPrintable(w.input.text()),
                       qPrintable(w.path), qPrintable(w.requested), qPrintable(w.message));
            }
            CHECK(w.r.pages == 5 && w.r.step == 80);
            CHECK(w.paper().height() == w.height() && !w.input.isVisible());
            CHECK(!w.frameDark && w.frame.pixelColor(0, 0) == Qt::white);
            CHECK(w.paper().x() > 0 && w.grab().toImage().pixelColor(0, 0) == Qt::black);
#ifdef Q_OS_MACOS
            if (qApp->platformName() == "cocoa") CHECK(checkLights(&w, false));
#endif
            w.grab().save("reader.png");
            QTest::keyClicks(&w, "s");
            CHECK(w.r.fit_width == 1 && w.r.paper_w == w.width() && w.r.paper_h > w.r.height);
            QTest::keyClicks(&w, "js");
            CHECK(w.r.y == w.r.step);
            w.resize(720, 760);
            WAIT(w.r.paper_w == 720 && w.frameSize.width() == qRound(720 * w.devicePixelRatioF()));
            CHECK(w.r.y == 60 && w.paper().left() == 0);
            w.resize(960, 760);
            WAIT(w.r.paper_w == 960 && w.frameSize.width() == qRound(960 * w.devicePixelRatioF()));
            if (w.r.y != w.r.step)
                qFatal("Resize changed the reading offset from %d to %d at %dx%d on page %d",
                       int(w.r.step), int(w.r.y), int(w.r.width), int(w.r.height), int(w.r.page));
            panels(w);
            QTest::keyClicks(&w, "S");
            CHECK(!w.r.fit_width && w.r.paper_h <= w.r.height);
            QTest::keyClicks(&w, "xmaG");
            CHECK(w.r.page == 5 && w.marks["a"] == 2);
            QTest::keyClicks(&w, "'a");
            CHECK(w.r.page == 2);
            QTest::keyClicks(&w, "gg");
            CHECK(w.r.page == 1);
            w.action(":zoom 250");
            w.action("/");
            QTest::keyClicks(&w.input, "maple");
            QTest::keyClick(&w.input, Qt::Key_Return);
            if (!QTest::qWaitFor([&] { return !w.searching && w.framePage == 3 && w.hit == 0; }, 10000)) {
                qWarning() << "Search state" << w.mode << w.searching << w.hit << w.hits.size() << w.r.page
                           << w.framePage << w.requested << w.message;
                qFatal("Missing search result");
            }
            CHECK(w.r.y > 0);
            w.action("I");
            WAIT(w.frameDark);
            w.grab().save("dark.png");
            dictionary(w, root + "/dict.tsv");
            for (int i = 0; i < 32; i++) {
                w.action("G");
                w.action("gg");
            }
            w.action(":4");
            WAIT(w.framePage == 4 && w.frameDark);
            QTest::keyClick(&w, Qt::Key_Escape);
            CHECK(w.mode == Window::Library && w.input.isVisible());
            CHECK(w.hits.isEmpty() && !w.searching);
            CHECK(w.matches.size() == 3);
            w.escape();
            CHECK(w.mode == Window::Reading);
            linkedPdf(root + "/references.pdf");
            w.open(root + "/references.pdf");
            WAIT(w.framePage == 1 && !w.chapters.isEmpty());
            CHECK(w.pages[1].links.size() == 1 && w.chapters.size() == 2);
            CHECK(w.chapters.last().page == 2 && w.chapters.last().depth == 1);
            // A blank dark PDF should be black down to its last pixel, with no reader labels or bar.
            auto blank = w.grab().toImage();
            auto solid = blank;
            solid.fill(Qt::black);
            CHECK(blank == solid);
            QTest::keyClicks(&w, "sf");
            CHECK(w.r.fit_width && w.hints.size() == 1);
            QTest::keyClick(&w, Qt::Key_Escape);
            CHECK(w.hints.isEmpty() && w.mode == Window::Reading);
            QTest::keyClicks(&w, "f");
            CHECK(w.hints.size() == 1 && !w.previewMode && w.hints.first().code == "a");
            QTest::keyClicks(&w, "a");
            WAIT(w.framePage == 2);
            w.action("C-o");
            WAIT(w.framePage == 1);
            w.action("p");
            w.action("a");
            WAIT(!w.preview.isNull());
            CHECK(w.r.page == 1);
            CHECK(w.preview.pixelColor(0, 0) == Qt::black);
            QTest::keyClicks(&w, "i");
            WAIT(!w.frameDark);
            CHECK(w.previewPage == 2 && w.preview.pixelColor(0, 0) == Qt::white);
            CHECK(w.palette().window().color() == Qt::black);
            QTest::keyClicks(&w, "I");
            WAIT(w.frameDark);
            CHECK(w.preview.pixelColor(0, 0) == Qt::black);
            w.action("Enter");
            WAIT(w.framePage == 2);
            CHECK(w.r.paper_w > w.r.paper_h);
            w.action("C-o");
            WAIT(w.framePage == 1);
            w.action("t");
            QTest::keyClicks(&w.input, "ref");
            CHECK(w.matches.size() == 1);
            w.choose();
            WAIT(w.framePage == 2);
        }
        {
            Window w;
            w.open(path);
            WAIT(w.framePage == 4);
            CHECK(w.marks["a"] == 2);
            CHECK(w.frameDark);
            w.open(root + "/missing.pdf");
            CHECK(w.framePage == 4 && !w.message.isEmpty());
        }
        libraryTags(root);
        djvu(root);
        if (qEnvironmentVariableIsSet("LEAFLET_TEST_DOWNLOAD")) {
            Window live;
            live.show();
            QTimer::singleShot(50, [] {
                auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
                CHECK(dialog);
                dialog->setTextValue("arXiv:2510.23881v1");
                dialog->accept();
            });
            live.downloadReference();
            CHECK(QTest::qWaitFor([&] { return !live.path.isEmpty(); }, 45000));
            CHECK(live.path.startsWith(root + "/papers/") && live.r.pages == 70);
        }
    }
};
int main(int argc, char **argv) {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    qputenv("HOME", tmp.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    app.setApplicationName("LeafletTest-" + QFileInfo(tmp.path()).fileName());
    Smoke::run(tmp.path());
}
