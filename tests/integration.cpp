#include "window.h"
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
        if (i == 3) p.drawText(80, 705, "maple");
    }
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
        "<< /Type /Outlines /First 7 0 R /Last 7 0 R /Count 1 >>",
        "<< /Title (References) /Parent 6 0 R /Dest [4 0 R /Fit] >>"};
    QByteArray pdf = "%PDF-1.7\n", xref = "xref\n0 8\n0000000000 65535 f \n";
    int id = 1;
    for (const auto &object : objects) {
        xref += QByteArray::number(pdf.size()).rightJustified(10, '0') + " 00000 n \n";
        pdf += QByteArray::number(id++) + " 0 obj\n" + object + "\nendobj\n";
    }
    pdf += xref + "trailer\n<< /Root 1 0 R /Size 8 >>\nstartxref\n" + QByteArray::number(pdf.size()) +
           "\n%%EOF\n";
    put(file, pdf);
}

class Smoke {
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
            CHECK(w.input.width() == 1600 - 2 * Window::pickerInset - 62);
            auto dashboard = w.grab();
            auto pixels = dashboard.toImage();
            CHECK(pixels.pixelColor(1, 1) == Qt::black);
            // Inspect both ends of the selected row on wide, high-DPI displays.
            auto ratio = dashboard.devicePixelRatio();
            for (int x : {Window::pickerInset + 4, w.width() - Window::pickerInset - 4})
                CHECK(pixels.pixelColor(qRound(x * ratio), qRound(215 * ratio)) == QColor("#680d2a"));
            dashboard.save("dashboard.png");
            w.resize(960, 760);
            CHECK(w.input.width() == 960 - 2 * Window::pickerInset - 62);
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
                qWarning() << "Search state" << w.mode << w.searching << w.hit << w.hits.size()
                           << w.r.page << w.framePage << w.requested << w.message;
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
            CHECK(w.pages[1].links.size() == 1 && w.chapters.first().page == 2);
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
