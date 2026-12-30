#pragma once
#include "library.h"

// Loaded on the catalog worker. Only cache misses need an open PDF.
class TagIndex {
    struct Job {
        int row;
        QString path, key;
    };
    QVector<Job> jobs;
    QString file;
    QJsonObject saved;
    bool dirty = false;

  public:
    using Batch = QVector<QPair<int, Book::Details>>;
    explicit TagIndex(QVector<Book> &books,
                      QString directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    bool pending() const { return !jobs.isEmpty(); }
    void run(const std::function<bool()> &cancelled, const std::function<void(Batch, bool)> &publish);
};
