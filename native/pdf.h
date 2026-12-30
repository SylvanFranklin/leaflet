#pragma once
#include <QImage>
#include <QVector>
#include <QString>
#include <mupdf/fitz.h>

struct Chapter {
    QString title;
    int page;
    int depth = 0;
};
// Both the picker and the reader use exactly these navigable destinations.
QVector<Chapter> readChapters(fz_context *ctx, fz_document *doc, int count);

struct Link {
    QRectF box;
    int page;
    QString url;
};
struct Selection {
    QString text;
    QVector<QRectF> boxes;
};
struct PageInfo {
    QSizeF size;
    QVector<Link> links;
};

// One instance per worker. No fitz pointer crosses a thread boundary.
class Pdf {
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
    ~Pdf();
    Pdf(const Pdf &) = delete;
    Pdf &operator=(const Pdf &) = delete;
    QString error;
    int count = 0;
    bool locked = false;
    QVector<Chapter> chapters();
    PageInfo info(int page);
    QImage render(int page, QSize size, QRect clip, bool dark);
    Selection select(int page, QPointF from, QPointF to, bool word);
    QVector<QRectF> find(int page, const QString &needle);
};
