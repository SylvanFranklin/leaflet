#pragma once
#include <QtCore>
#include <QWidget>
#include "leaflet.h"

struct Book {
    enum Tag { Paper = 1, Typst = 2 };
    QString name, path;
    double modified;
    qint64 bytes;
    int tags = 0;
};
struct Settings {
    QStringList roots, lists;
    QMap<QString, QString> collections;
    QSet<QString> skip{"node_modules"};
    bool dark = true, lights = true, width = false;
    int step = 60, zoom = 100, cache = 128;
    QMap<QString, QString> keys;
    QString dictionary, warning;
    static Settings load(const QString &directory);
};
QVector<Book> scan(const Settings &settings);
QVector<int> ranked(const QByteArray &catalog, int count, QString query);
QString lookup(QString word, QString dictionary);
bool excludedRoot(const QString &path);
#ifdef Q_OS_MACOS
void trafficLights(QWidget *widget, bool visible);
QString appleDefinition(QString word);
#endif
