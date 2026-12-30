#pragma once
#include "document.h"
#include <mupdf/fitz.h>

// Both the picker and the reader use exactly these navigable destinations.
QVector<Chapter> readChapters(fz_context *ctx, fz_document *doc, int count);

// One instance per worker. No fitz pointer crosses a thread boundary.
class Pdf final : public Document {
    fz_context *ctx = nullptr;
    fz_document *doc = nullptr;
    struct Entry {
        int number = 0;
        fz_display_list *list = nullptr;
        fz_stext_page *text = nullptr;
        fz_rect bounds{};
    };
    Entry cache[3]{};
    void drop(Entry &);
    Entry &load(int page, bool text);

  public:
    explicit Pdf(const QString &file, const QString &password = {});
    ~Pdf() override;
    Pdf(const Pdf &) = delete;
    Pdf &operator=(const Pdf &) = delete;
    QVector<Chapter> chapters() override;
    PageInfo info(int page) override;
    QImage render(int page, QSize size, QRect clip, bool dark) override;
    Selection select(int page, QPointF from, QPointF to, bool word) override;
    QVector<QRectF> find(int page, const QString &needle) override;
};
