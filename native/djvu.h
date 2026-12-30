#pragma once
#include "document.h"
#include <QHash>
#include <libdjvu/ddjvuapi.h>
#include <libdjvu/miniexp.h>

class DjVu final : public Document {
    ddjvu_context_t *ctx = nullptr;
    ddjvu_document_t *doc = nullptr;
    ddjvu_page_t *decoded = nullptr;
    int decodedNumber = 0;
    QHash<QString, int> pageIds;
    struct Word {
        int start, length;
        QRectF box;
    };
    int textPage = 0;
    QString text;
    QVector<Word> words;

    void messages(bool wait = true);
    bool geometry(int page, ddjvu_pageinfo_t &size);
    int destination(QString url, int current);
    void readText(int page);

  public:
    explicit DjVu(const QString &file);
    ~DjVu() override;
    DjVu(const DjVu &) = delete;
    DjVu &operator=(const DjVu &) = delete;
    QVector<Chapter> chapters() override;
    PageInfo info(int page) override;
    QImage render(int page, QSize size, QRect clip, bool dark) override;
    Selection select(int page, QPointF from, QPointF to, bool word) override;
    QVector<QRectF> find(int page, const QString &needle) override;
};
