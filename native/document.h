#pragma once
#include <QImage>
#include <QString>
#include <QVector>
#include <memory>

struct Chapter {
    QString title;
    int page;
    int depth = 0;
};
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

// Each worker opens its own document. Pages are one-based and geometry is
// expressed relative to the top left of the displayed (rotated) page.
class Document {
  public:
    virtual ~Document() = default;
    static bool isDjVu(QStringView name);
    static QString title(const QString &filename);
    static std::unique_ptr<Document> open(const QString &path, const QString &password = {});

    QString error;
    int count = 0;
    bool locked = false;
    virtual QVector<Chapter> chapters() = 0;
    virtual PageInfo info(int page) = 0;
    virtual QImage render(int page, QSize size, QRect clip, bool dark) = 0;
    virtual Selection select(int page, QPointF from, QPointF to, bool word) = 0;
    virtual QVector<QRectF> find(int page, const QString &needle) = 0;
};
