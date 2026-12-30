#include "document.h"
#include "djvu.h"
#include "pdf.h"

bool Document::isDjVu(QStringView name) {
    return name.endsWith(u".djvu", Qt::CaseInsensitive) || name.endsWith(u".djv", Qt::CaseInsensitive);
}

QString Document::title(const QString &filename) {
    if (!filename.endsWith(".pdf", Qt::CaseInsensitive) && !isDjVu(filename)) return {};
    return filename.left(filename.lastIndexOf('.'));
}

std::unique_ptr<Document> Document::open(const QString &path, const QString &password) {
    if (isDjVu(path)) return std::make_unique<DjVu>(path);
    return std::make_unique<Pdf>(path, password);
}
