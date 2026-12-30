#pragma once
#include <QtCore>

namespace Papers {
struct Request {
    QUrl url;
    bool metadata = false;
    bool search = false;
};
Request resolve(QString reference);
QString store(const QString &folder, QString title, const QByteArray &data);
} // namespace Papers
