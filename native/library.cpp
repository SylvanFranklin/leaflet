#include "library.h"
#include "document.h"
#include <algorithm>
#include <numeric>

static QString expand(QString path) {
    if (path == "~" || path.startsWith("~/")) path.replace(0, 1, QDir::homePath());
    return QDir::cleanPath(path);
}

static QByteArray readFile(const QString &path, QString &warning) {
    QFile f(path);
    if (!f.exists()) return {};
    if (!f.open(QIODevice::ReadOnly)) {
        warning = f.errorString();
        return {};
    }
    return f.readAll();
}

Settings Settings::load(const QString &directory) {
    Settings s;
    const auto local = readFile(directory + "/leaflet/config.toml", s.warning);
    const auto ray = readFile(directory + "/raymarch/config.toml", s.warning);
    QByteArray buf(4096, 0);
    auto parse = [&] {
        return leaf_settings(reinterpret_cast<const uint8_t *>(local.constData()), local.size(),
                             reinterpret_cast<const uint8_t *>(ray.constData()), ray.size(),
                             reinterpret_cast<uint8_t *>(buf.data()), buf.size());
    };
    auto n = parse();
    if (n > uint64_t(buf.size())) {
        buf.resize(n);
        n = parse();
    }
    if (!n) {
        s.warning = "Failed to load preferences";
        return s;
    }
    auto doc = QJsonDocument::fromJson(QByteArray::fromRawData(buf.constData(), n)).object();
    if (!doc["warning"].toString().isEmpty()) s.warning = doc["warning"].toString();
    if (!s.warning.isEmpty()) return s;
    s.effective = doc;
    s.windowSize = QSize(doc["window_width"].toInt(), doc["window_height"].toInt());
    s.fullscreen = doc["fullscreen"].toBool();
    s.showSingleTab = doc["show_single_tab"].toBool();
    s.restoreTabs = doc["restore_tabs"].toBool(true);
    s.resume = doc["resume"].toBool();
    s.refreshSeconds = doc["refresh_seconds"].toInt();
    s.query = doc["query"].toString();
    for (auto v : doc["roots"].toArray())
        s.roots << expand(v.toString());
    for (auto v : doc["exclude"].toArray())
        s.skip.insert(v.toString());
    for (auto v : doc["lists"].toArray())
        s.lists << expand(v.toString());
    for (auto v : doc["collections"].toArray()) {
        auto path = v.toObject()["value"].toString();
        if (path.isEmpty()) continue;
        QDir dir(expand(path));
        auto resolved = dir.canonicalPath();
        s.collections.insert(v.toObject()["name"].toString().toCaseFolded(),
                             resolved.isEmpty() ? dir.absolutePath() : resolved);
    }
    for (auto v : doc["keys"].toArray())
        s.keys.insert(v.toObject()["name"].toString(), v.toObject()["value"].toString());
    s.roots.removeDuplicates();
    s.darkPages = doc["dark"].toBool();
    s.lights = doc["lights"].toBool();
    s.width = doc["width"].toBool();
    s.step = doc["step"].toInt();
    s.zoom = doc["zoom"].toInt();
    s.cache = doc["cache"].toInt();
    s.dictionary = expand(doc["dictionary"].toString());
    return s;
}

bool excludedRoot(const QString &path) {
    return QDir::fromNativeSeparators(path).split('/').contains("node_modules") ||
           QFileInfo(path).canonicalFilePath().split('/').contains("node_modules");
}

#ifdef Q_OS_MACOS
QVector<Book> appleScan(const Settings &settings);
#endif
QVector<Book> scan(const Settings &s) {
#ifdef Q_OS_MACOS
    auto books = appleScan(s);
#else
    QVector<Book> books;
    QStringList todo;
    for (const auto &root : s.roots) {
        if (excludedRoot(root)) continue;
        auto resolved = QDir(root).canonicalPath();
        if (!resolved.isEmpty()) todo.append(resolved);
    }
    QSet<QString> visited;
    while (!todo.isEmpty()) {
        auto dir = todo.takeLast();
        if (excludedRoot(dir) || visited.contains(dir)) continue;
        visited.insert(dir);
        for (auto f : QDir(dir).entryInfoList(
                 QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::NoSort)) {
            if (s.skip.contains(f.fileName())) continue;
            if (f.isDir())
                todo << f.absoluteFilePath();
            else if (f.isFile()) {
                const auto title = Document::title(f.fileName());
                if (!title.isEmpty())
                    books.append({title, f.absoluteFilePath(), f.lastModified().toMSecsSinceEpoch() / 1000.,
                                  f.size()});
            }
        }
    }
#endif
    for (const auto &manifest : s.lists) {
        if (excludedRoot(manifest)) continue;
        QFile file(manifest);
        if (!file.open(QIODevice::ReadOnly)) continue;
        auto directory = QFileInfo(file).dir();
        while (!file.atEnd()) {
            auto line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith('#')) continue;
            QFileInfo info(directory, expand(line));
            auto path = QDir::cleanPath(info.absoluteFilePath());
            const auto title = Document::title(info.fileName());
            if (title.isEmpty() || excludedRoot(path) || !info.isFile()) continue;
            auto parts = path.split('/');
            if (std::any_of(parts.begin(), parts.end(), [&](auto &part) { return s.skip.contains(part); }))
                continue;
            books.append({title, info.canonicalFilePath(), info.lastModified().toMSecsSinceEpoch() / 1000.,
                          info.size()});
        }
    }
    std::sort(books.begin(), books.end(), [](const Book &a, const Book &b) {
        if (a.modified != b.modified) return a.modified > b.modified;
        return a.path.toUtf8() < b.path.toUtf8();
    });
    QSet<QString> seen;
    books.removeIf([&](const Book &b) {
        auto key = b.path.normalized(QString::NormalizationForm_C);
        if (seen.contains(key)) return true;
        seen.insert(key);
        return false;
    });
    return books;
}

QVector<int> ranked(const QByteArray &catalog, int count, QString query) {
    QVector<int> order(count);
    std::iota(order.begin(), order.end(), 0);
    if (query.simplified().isEmpty()) return order;
    auto q = query.simplified().normalized(QString::NormalizationForm_C).toCaseFolded().toUtf8();
    QVector<int64_t> scores(count);
    auto n = leaf_rank(reinterpret_cast<const uint8_t *>(q.constData()), q.size(),
                       reinterpret_cast<const uint8_t *>(catalog.constData()), catalog.size(), scores.data(),
                       count);
    order.resize(n);
    order.removeIf([&](int i) { return scores[i] < 0; });
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return scores[a] > scores[b]; });
    return order;
}

// WordNet indexes are sorted by ASCII lemma and end each line with
// byte offsets into the matching data file. Seek only the requested senses.
static QList<QByteArray> senses(QFile &index, const QByteArray &lemma) {
    qint64 lo = 0, hi = index.size();
    while (lo < hi) {
        qint64 middle = lo + (hi - lo) / 2;
        if (!index.seek(middle)) return {};
        if (middle > lo) index.readLine();
        if (index.pos() >= hi) {
            index.seek(lo);
        }
        auto start = index.pos();
        auto line = index.readLine();
        if (line.isEmpty()) return {};
        auto name = line.left(line.indexOf(' '));
        if (name == lemma) {
            auto fields = line.simplified().split(' ');
            auto n = fields.value(2).toInt();
            return n > 0 && n < fields.size() ? fields.mid(fields.size() - n) : QList<QByteArray>{};
        }
        if (name < lemma)
            lo = index.pos();
        else
            hi = start;
    }
    return {};
}

#ifdef Q_OS_MACOS
// Lung Collapse prints an entry and exits with 0, or prints suggestions and exits with 1.
static QString lungCollapse(const QString &word, bool &found) {
    found = false;
    for (const auto &root : {QDir::homePath() + "/Applications", QString("/Applications")}) {
        const QString program = root + "/Lung Collapse.app/Contents/MacOS/LungCollapse";
        if (!QFileInfo(program).isExecutable()) continue;
        QProcess process;
        process.start(program, {"--define", word}, QIODevice::ReadOnly);
        if (!process.waitForFinished(5000)) {
            process.kill();
            process.waitForFinished(1000);
            return {};
        }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() > 1) return {};
        found = process.exitCode() == 0;
        return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    }
    return {};
}
#endif

QString lookup(QString word, QString dictionary) {
    word = word.trimmed();
    const auto original = word;
    word = word.toLower();
    if (word.isEmpty()) return {};
    if (!dictionary.isEmpty()) {
        QFile file(dictionary);
        if (file.open(QIODevice::ReadOnly)) {
            while (!file.atEnd()) {
                auto line = QString::fromUtf8(file.readLine()).trimmed();
                if (line.section('\t', 0, 0).toLower() == word) return line.section('\t', 1);
            }
        }
    }
    QString missing;
#ifdef Q_OS_MACOS
    bool found;
    missing = lungCollapse(original, found);
    if (found && !missing.isEmpty()) return missing;
    if (auto d = appleDefinition(word); !d.isEmpty()) return d;
#endif
    // WordNet data files are installed by wordnet-base on Debian/Ubuntu.
    QStringList definitions;
    for (auto type : {"noun", "verb", "adj", "adv"}) {
        for (auto base :
             {"/usr/share/wordnet/", "/usr/local/share/wordnet/", "/opt/homebrew/share/wordnet/"}) {
            QFile file(QString(base) + "data." + type), index(QString(base) + "index." + type);
            if (!file.open(QIODevice::ReadOnly) || !index.open(QIODevice::ReadOnly)) continue;
            for (const auto &offset : senses(index, word.replace(' ', '_').toUtf8())) {
                if (definitions.size() >= 6) break;
                bool valid = false;
                auto position = offset.toLongLong(&valid);
                if (!valid || !file.seek(position)) continue;
                auto line = file.readLine();
                auto sep = line.indexOf('|');
                if (sep > 0)
                    definitions << QString(type) + " · " + QString::fromUtf8(line.mid(sep + 1)).trimmed();
            }
            break;
        }
    }
    return definitions.isEmpty() ? missing : definitions.join("\n\n");
}
