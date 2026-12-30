#pragma once
#include <QtCore>
#include <QWidget>
#include "leaflet.h"

struct Book {
    enum Tag { Paper = 1, Typst = 2, Outline = 4, Locked = 8, DjVu = 16 };
    static constexpr struct {
        Tag flag;
        const char *token;
    } filters[] = {
        {Paper, "#paper"}, {Typst, "#typst"}, {Outline, "#outline"}, {Locked, "#locked"}, {DjVu, "#djvu"}};
    QString name, path;
    double modified;
    qint64 bytes;
    struct Details {
        int tags = 0;
        int pages = 0;
        int chapters = 0;

        bool valid() const {
            if (tags == Locked) return pages == 0 && chapters == 0;
            return !(tags & ~(Paper | Typst | Outline | DjVu)) && pages > 0 && chapters >= 0 &&
                   bool(tags & Outline) == (chapters > 0);
        }
    } details;
};
struct Settings {
    QStringList roots, lists;
    QMap<QString, QString> collections;
    QSet<QString> skip{"node_modules"};
    bool darkPages = true, lights = true, width = false;
    int step = 60, zoom = 100, cache = 128;
    QMap<QString, QString> keys;
    QSize windowSize{960, 760};
    bool fullscreen = false, showSingleTab = false, restoreTabs = true, resume = true;
    int refreshSeconds = 120;
    QString dictionary, warning, query;
    QJsonObject effective;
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
