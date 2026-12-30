#include <QCoreApplication>
#include <QPdfDocument>
#include <QImage>
#include <mupdf/fitz.h>
#include <chrono>
#include <cstdio>
#include <algorithm>

// Hot file cache, no encoding or I/O of the resulting pixels.
template <class F> void measure(const char *label, F render) {
    double samples[21];
    for (double &ms : samples) {
        auto start = std::chrono::steady_clock::now();
        render();
        ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
    printf("%-18s first %7.2f", label, samples[0]);
    std::sort(samples + 1, samples + 21);
    printf(" median %7.2f p95 %7.2f ms\n", (samples[10] + samples[11]) / 2, samples[19]);
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc < 2) return 1;
    int n = argc > 2 ? atoi(argv[2]) - 1 : 0;
    QPdfDocument doc;
    if (doc.load(argv[1]) != QPdfDocument::Error::None || n < 0 || n >= doc.pageCount()) return 2;
    auto size = doc.pagePointSize(n);
    QSize target(1600, qRound(1600 * size.height() / size.width()));
    measure("Qt PDF", [&] {
        if (doc.render(n, target).isNull()) abort();
    });
    auto ctx = fz_new_context(nullptr, nullptr, 64 << 20);
    fz_register_document_handlers(ctx);
    auto d = fz_open_document(ctx, argv[1]);
    auto page = fz_load_page(ctx, d, n);
    auto matrix = fz_scale(1600 / size.width(), 1600 / size.width());
    auto rgb = fz_device_rgb(ctx);
    measure("MuPDF page", [&] { fz_drop_pixmap(ctx, fz_new_pixmap_from_page(ctx, page, matrix, rgb, 1)); });
    fz_display_list *list = nullptr;
    measure("MuPDF list", [&] {
        if (!list) list = fz_new_display_list_from_page(ctx, page);
        fz_drop_pixmap(ctx, fz_new_pixmap_from_display_list(ctx, list, matrix, rgb, 1));
    });
    fz_drop_display_list(ctx, list);
    fz_drop_page(ctx, page);
    fz_drop_document(ctx, d);
    fz_drop_context(ctx);
}
