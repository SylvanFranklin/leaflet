#include "window.h"
#include "metadata.h"
#include <QTest>
#include <QPdfWriter>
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
        "<< /Title (References) /Parent 7 0 R /Dest [4 0 R /Fit] >>"};
    writePdf(file, objects);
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
    static void libraryTags(const QString &root) {
        const auto base = root + "/Shelf";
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
        put(root + "/leaflet/config.toml", ("[library]\nraymarch=false\npaths=['" + base +
                                            "']\n[collections]\njournal='" + base + "/Journal'")
                                               .toUtf8());
        auto settings = Settings::load(root);
        auto books = scan(settings);
        CHECK(books.size() == 7);
        auto lookupTags = [&](QString name) {
            for (const auto &book : std::as_const(books))
                if (book.name == name) return book.tags;
            return -1;
        };
        auto apply = [&](const TagIndex::Batch &changes, bool) {
            for (auto [index, tags] : changes)
                books[index].tags = tags;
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
        books = scan(settings);
        TagIndex warm(books, cache);
        CHECK(!warm.pending() && lookupTags("Notes on leaf shape") == Book::Typst);
        Window w;
        w.setAttribute(Qt::WA_ShowWithoutActivating);
        w.resize(1050, 760);
        w.show();
        WAIT(!w.scanning && !w.tagging && w.matches.size() == 7);
        CHECK(w.onlyPapers.isVisible() && w.onlyTypst.isVisible());
        w.grab().save("library-tags.png");
        QTest::mouseClick(&w.onlyPapers, Qt::LeftButton);
        CHECK(w.matches.size() == 4 && w.onlyPapers.isChecked());
        QTest::mouseClick(&w.onlyTypst, Qt::LeftButton);
        CHECK(w.matches.size() == 2 && w.onlyTypst.isChecked());
        QTest::keyClicks(&w.input, "oak");
        CHECK(w.matches.size() == 1 && w.books[w.matches[0]].name.contains("oaks"));
        w.input.setText("#PAPER @journal #Typst fld");
        CHECK(w.matches.size() == 1 && w.onlyPapers.isChecked() && w.onlyTypst.isChecked());
        QTest::mouseClick(&w.onlyPapers, Qt::LeftButton);
        CHECK(!w.onlyPapers.isChecked() && !w.input.text().contains("#paper", Qt::CaseInsensitive));
        w.input.setText("#typst");
        CHECK(w.matches.size() == 3);
        QTest::keyClick(&w.input, Qt::Key_Down);
        const auto choice = w.books[w.matches[w.selected]].path;
        w.input.setCursorPosition(2);
        w.load();
        WAIT(!w.scanning && !w.tagging);
        CHECK(w.input.cursorPosition() == 2 && w.input.text() == "#typst");
        CHECK(w.books[w.matches[w.selected]].path == choice);
        w.resize(490, 520);
        CHECK(w.input.width() >= 200 && w.input.geometry().right() < w.onlyPapers.x());
        w.grab().save("small-tags.png");
        QTest::keyClick(&w.input, Qt::Key_Escape);
        CHECK(!w.onlyTypst.isChecked() && w.matches.size() == 7);
        taggedPdf(field, "/Producer (Another editor)");
        books = scan(settings);
        TagIndex changed(books, cache);
        CHECK(changed.pending());
        changed.run([] { return false; }, apply);
        CHECK(lookupTags("Field study of ancient oaks") == 0);
        w.input.setText("#typst #paper");
        w.load();
        WAIT(!w.scanning && !w.tagging);
        CHECK(w.input.text() == "#typst #paper" && w.matches.size() == 1);
        QTest::keyClick(&w.input, Qt::Key_Return);
        WAIT(w.framePage == 1);
        CHECK(!w.onlyPapers.isVisible() && !w.onlyTypst.isVisible());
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
        QTest::keyClicks(&w, "d");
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
        QTest::keyClicks(&w, "d");
        WAIT(!w.frameDark);
        w.chapters.clear();
    }

  public:
    static void run(QString root) {
        auto base = root + "/Books";
        auto path = base + "/Forest.PDF";
        put(base + "/sub/Distant.pdf", "sample");
        put(base + "/.hidden/no.pdf", "sample");
        put(base + "/node_modules/x/no.pdf", "sample");
        put(base + "/excluded/no.pdf", "sample");
        put(base + "/node_modules_notes/Field.pdf", "sample");
        CHECK(QFile::link(base + "/node_modules/x", root + "/alias"));
        makePdf(path);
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
        put(root + "/dict.tsv", "maple\ta tree\n");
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
            w.setAttribute(Qt::WA_ShowWithoutActivating);
            w.show();
            WAIT(!w.scanning && w.matches.size() == 3);
            CHECK(w.prefs.dark);
            CHECK(w.palette().window().color() == Qt::black);
            CHECK(w.palette().windowText().color() == Qt::white);
            CHECK(QFontInfo(w.font()).fixedPitch());
            CHECK(QFontInfo(w.input.font()).fixedPitch());
            w.resize(1600, 800);
            CHECK(w.input.width() > 1300 && w.input.geometry().right() < w.onlyPapers.x());
            CHECK(w.onlyTypst.geometry().right() == w.width() - Window::pickerInset - 12);
            auto dashboard = w.grab();
            auto pixels = dashboard.toImage();
            CHECK(pixels.pixelColor(1, 1) == Qt::black);
            // Inspect both ends of the selected row on wide, high-DPI displays.
            auto ratio = dashboard.devicePixelRatio();
            for (int x : {Window::pickerInset + 4, w.width() - Window::pickerInset - 4})
                CHECK(pixels.pixelColor(qRound(x * ratio), qRound(215 * ratio)) == QColor("#680d2a"));
            dashboard.save("dashboard.png");
            w.resize(960, 760);
            CHECK(w.input.width() > 700 && w.input.geometry().right() < w.onlyPapers.x());
            w.prefs.collections["notes"] = QFileInfo(base + "/sub").canonicalFilePath();
            w.input.setText("@notes dis");
            CHECK(w.matches.size() == 1);
            w.input.clear();
            w.action(":set dark");
            CHECK(w.prefs.dark);
            w.action(":set light");
            CHECK(!w.prefs.dark);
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
            WAIT(w.framePage == 1 && !w.frame.isNull());
            CHECK(w.r.pages == 5 && w.r.step == 80);
            CHECK(w.paper().height() == w.height() && !w.input.isVisible());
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
            CHECK(w.r.y == w.r.step);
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
            w.action("d");
            WAIT(w.frameDark);
            w.grab().save("dark.png");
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
    }
};
int main(int argc, char **argv) {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    app.setApplicationName("LeafletTest-" + QFileInfo(tmp.path()).fileName());
    Smoke::run(tmp.path());
}
