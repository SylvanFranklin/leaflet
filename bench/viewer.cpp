#include "../tests/headless.h"
#include "window.h"
#include <algorithm>

// Exercise the same async path and raster cache as a keypress, with a private
// state directory. Timings end when an image is ready, before presentation.
class ViewerBenchmark {
  public:
    static int run(QString file, QString other) {
        QElapsedTimer timer;
        auto wait = [&](Window &window, int page) {
            while ((window.opening || window.framePage != page) && timer.elapsed() < 15000)
                QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 5);
            if (window.opening || window.framePage != page) failTest("No raster received for page %d", page);
            return timer.nsecsElapsed() / 1e6;
        };
        Window w;
        w.resize(1100, 900);
        w.show();
        timer.start();
        w.open(file);
        printf("First page ready %.2f ms\n", wait(w, 1));
        if (w.tab->r.pages < 2) return 0;
        w.action("PageDown");
        timer.restart();
        wait(w, 2);
        QVector<double> measurements;
        for (int i = 0; i < 100; ++i) {
            timer.restart();
            w.action(i % 2 ? "PageDown" : "PageUp");
            measurements << wait(w, i % 2 ? 2 : 1);
        }
        std::sort(measurements.begin(), measurements.end());
        printf("Cached switch median %.3f ms, p95 %.3f ms, raster cache %.1f MiB\n", measurements[49],
               measurements[94], w.images.totalCost() / 1024.);
        if (!other.isEmpty()) {
            timer.restart();
            w.open(other);
            wait(w, 1);
            if (w.tabs.size() != 2) failTest("Expected two distinct documents");
            measurements.clear();
            for (int i = 0; i < 102; ++i) {
                timer.restart();
                w.switchTab(i % 2);
                const double ms = wait(w, int(w.tab->r.page));
                if (i >= 2) measurements << ms;
            }
            std::sort(measurements.begin(), measurements.end());
            printf("Tab switch to raster ready median %.3f ms, p95 %.3f ms\n", measurements[49],
                   measurements[94]);
        }
        QByteArray catalog;
        for (int i = 0; i < 10000; i++) {
            catalog += "research paper " + QByteArray::number(i) + " on reading";
            catalog += '\0';
        }
        timer.restart();
        for (int i = 0; i < 100; i++)
            ranked(catalog, 10000, "rsch " + QString::number(i));
        printf("10k filename search mean %.3f ms\n", timer.nsecsElapsed() / 1e8);
        return 0;
    }
};
int main(int argc, char **argv) {
    QTemporaryDir tmp;
    if (!tmp.isValid() || argc < 2 || argc > 3) return 1;
    qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
    qputenv("XDG_STATE_HOME", (tmp.path() + "/state").toUtf8());
    QDir().mkpath(tmp.path() + "/leaflet");
    QFile prefs(tmp.path() + "/leaflet/config.toml");
    if (!prefs.open(QIODevice::WriteOnly)) return 2;
    prefs.write("[library]\nraymarch=false\n");
    prefs.close();
    defaultToOffscreen();
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    app.setApplicationName("LeafletBench-" + QFileInfo(tmp.path()).fileName());
    return ViewerBenchmark::run(app.arguments()[1], app.arguments().value(2));
}
