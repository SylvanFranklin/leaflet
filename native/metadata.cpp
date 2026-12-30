#include "metadata.h"
#include "pdf.h"
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
#ifdef Q_OS_MACOS
#include <sys/stat.h>
QString downloadSource(const QString &path);
#elif defined(Q_OS_LINUX)
#include <sys/xattr.h>
static QString downloadSource(const QString &path) {
    char url[4096];
    auto n = getxattr(QFile::encodeName(path).constData(), "user.xdg.origin.url", url, sizeof(url));
    return n > 0 ? QString::fromUtf8(url, n) : QString();
}
#else
static QString downloadSource(const QString &) {
    return {};
}
#endif

namespace {
// Read only selected metadata. A document is never rendered or searched for keywords.
struct Metadata {
    int pages = 0, chapters = 0;
    bool locked = false;
    QByteArray records, xmp;

    void add(const char *field, const QString &value = QStringLiteral("1")) {
        if (value.isEmpty() || records.size() > 65536) return;
        records += field;
        records += '\t';
        records += value.left(1024).toUtf8();
        records += '\n';
    }

    void source(const QString &address) {
        const QUrl url(address);
        const auto host = url.host().toLower();
        const auto path = url.path().toLower();
        if (url.scheme() != "https" && url.scheme() != "http") return;
        if (((host == "arxiv.org" || host.endsWith(".arxiv.org")) &&
             (path.startsWith("/pdf/") || path.startsWith("/abs/"))) ||
            ((host == "aclanthology.org" || host == "proceedings.mlr.press" || host == "papers.neurips.cc" ||
              host == "proceedings.neurips.cc") &&
             path.endsWith(".pdf")) ||
            (host == "openreview.net" && path == "/pdf" && !url.query().isEmpty()) ||
            ((host.endsWith(".biorxiv.org") || host.endsWith(".medrxiv.org")) &&
             path.startsWith("/content/")) ||
            (host == "dl.acm.org" && path.startsWith("/doi/pdf/")))
            add("repository");
    }
    void field(QString key, const QString &raw) {
        auto value = raw.left(8192).simplified().toCaseFolded();
        if (value.isEmpty() || value == "(unspecified)") return;
        key = key.toLower();
        if (key == "creator" || key == "creatortool" || key == "producer")
            add("tool", value);
        else if (key == "title")
            add("title");
        else if (key == "author")
            add("author");
        else if (key == "type" || key == "documenttype" || key == "articletype")
            add("type", value);
        else if (key == "journal" || key == "journaltitle" || key == "issn" || key == "eissn" ||
                 (key == "aggregationtype" && value == "journal"))
            add("journal");
        else if (key == "publicationname" || key == "conference" || key == "booktitle")
            add("venue");
        else if (key == "volume" || key == "startingpage")
            add("volume");
        else if (key == "source" || key == "url")
            source(value);
        else if (key == "keywords" || key == "subject" || key == "description" || key == "doi" ||
                 key == "identifier" || key == "arxivid" || key == "pmid") {
            static const QRegularExpression arxiv(
                R"((?:\barxiv(?:\.org/(?:pdf|abs)/|[:. ]+)\s*|^)(?:[0-9]{4}\.[0-9]{4,5}|[a-z.-]+/[0-9]{7})(?:v[0-9]+)?\b)");
            static const QRegularExpression doi(R"(\b10\.[0-9]{4,9}/[^\s]+)");
            static const QRegularExpression pubmed(R"(^[0-9]{5,9}$)");
            static const QRegularExpression meeting(
                R"(^(?:[a-z][0-9]{2}-[0-9]+|acl|naacl|eacl|emnlp|coling|semeval|inlg|neurips|icml|iclr|cvpr|aaai|ijcai) (?:19|20)[0-9]{2}$)");
            if ((key == "pmid" && pubmed.match(value).hasMatch()) ||
                ((key == "arxivid" || key == "identifier" || value.contains("arxiv")) &&
                 arxiv.match(value).hasMatch()))
                add("repository");
            if (doi.match(value).hasMatch()) add("doi");
            if (key == "subject" && meeting.match(value).hasMatch()) add("venue");
            if (key == "subject" || key == "keywords" || key == "description") {
                for (const auto &item : value.replace(';', ',').split(',', Qt::SkipEmptyParts))
                    add("topic", item.trimmed());
            }
        }
    }

    void section(QString heading) {
        static const QRegularExpression numbering(R"(^[0-9.\s:()-]+)");
        add("section", heading.toCaseFolded().remove(numbering));
    }

    // Accept both RDF attributes and nested elements, including rdf:Bag and rdf:Alt.
    // dc:creator contains people. xmp:CreatorTool is the application.
    void readXmp() {
        if (xmp.isEmpty()) return;
        QXmlStreamReader xml(xmp);
        xml.setEntityExpansionLimit(1024);
        QVector<QString> fields;
        while (!xml.atEnd()) {
            const auto token = xml.readNext();
            if (token == QXmlStreamReader::DTD || fields.size() > 32) return;
            if (xml.isStartElement()) {
                auto key = xml.name().toString().toLower();
                if (key == "creator") key = "author";
                if (key == "bag" || key == "alt" || key == "seq" || key == "li")
                    key = fields.isEmpty() ? QString() : fields.last();
                fields.append(key);
                for (const auto &a : xml.attributes()) {
                    auto name = a.name().toString().toLower();
                    field(name == "creator" ? "author" : name, a.value().toString());
                }
            } else if (xml.isEndElement() && !fields.isEmpty()) {
                fields.removeLast();
            } else if (xml.isCharacters() && !xml.isWhitespace() && !fields.isEmpty()) {
                field(fields.last(), xml.text().toString());
            }
        }
    }
};

// Keep the MuPDF setjmp boundary free of local C++ objects with destructors.
// The caller owns the accumulated fields even if an optional stream is corrupt.
void readMetadata(fz_context *ctx, const char *path, Metadata &data) {
    pdf_document *doc = nullptr;
    fz_stream *stream = nullptr;
    fz_var(doc);
    fz_var(stream);
    fz_try(ctx) {
        doc = pdf_open_document(ctx, path);
        data.locked = pdf_needs_password(ctx, doc);
        if (!data.locked) {
            auto trailer = pdf_trailer(ctx, doc);
            auto catalog = pdf_dict_gets(ctx, trailer, "Root");
            auto info = pdf_dict_gets(ctx, trailer, "Info");
            data.pages = pdf_to_int(ctx, pdf_dict_getp(ctx, catalog, "Pages/Count"));
            // An unreadable optional metadata stream must not hide a working outline.
            if (pdf_dict_gets(ctx, catalog, "Outlines")) {
                const auto entries = readChapters(ctx, &doc->super, data.pages);
                data.chapters = entries.size();
                int headings = 0;
                for (const auto &entry : entries) {
                    if (entry.depth != 0) continue;
                    data.section(entry.title);
                    if (++headings == 128) break;
                }
            }
            int count = qMin(96, pdf_dict_len(ctx, info));
            for (int i = 0; i < count; ++i) {
                auto key = pdf_to_name(ctx, pdf_dict_get_key(ctx, info, i));
                auto item = pdf_dict_get_val(ctx, info, i);
                if (!pdf_is_string(ctx, item) || pdf_to_str_len(ctx, item) > 16384) continue;
                auto value = pdf_to_text_string(ctx, item);
                data.field(QString::fromLatin1(key), QString::fromUtf8(value));
            }
            auto xml = pdf_dict_gets(ctx, catalog, "Metadata");
            if (pdf_is_stream(ctx, xml)) {
                stream = pdf_open_stream(ctx, xml);
                data.xmp.resize(256 * 1024);
                size_t length =
                    fz_read(ctx, stream, reinterpret_cast<unsigned char *>(data.xmp.data()), data.xmp.size());
                data.xmp.truncate(length);
            }
        }
    }
    fz_always(ctx) {
        fz_drop_stream(ctx, stream);
        pdf_drop_document(ctx, doc);
    }
    fz_catch(ctx) {
        if (data.xmp.size() == 256 * 1024) data.xmp.clear();
    }
}

Book::Details identify(fz_context *ctx, const QString &path) {
    auto file = QFile::encodeName(path);
#ifdef Q_OS_MACOS
    struct stat info;
    // A search must not download an offline iCloud file just to show a badge.
    if (stat(file.constData(), &info) || (info.st_flags & SF_DATALESS)) return {};
#endif
    if (Document::isDjVu(path)) {
        auto document = Document::open(path);
        if (document->count <= 0) return {};
        const int chapters = document->chapters().size();
        return {Book::DjVu | (chapters ? Book::Outline : 0), document->count, chapters};
    }
    Metadata data;
    readMetadata(ctx, file.constData(), data);
    if (data.locked) return {Book::Locked};
    if (data.pages <= 0) return {};
    data.readXmp();
    data.source(downloadSource(path));
    static const QRegularExpression datedPaper(R"(/papers/(?:19|20)[0-9]{2}[-_ ][^/\s][^/]*\.pdf$)",
                                               QRegularExpression::CaseInsensitiveOption);
    if (datedPaper.match(path).hasMatch()) data.add("filed");
    auto flags = int(leaf_tags(reinterpret_cast<const uint8_t *>(data.records.constData()),
                               data.records.size(), data.pages));
    if (data.chapters) flags |= Book::Outline;
    return {flags, data.pages, data.chapters};
}

QString cacheKey(const Book &book) {
    // Never store titles, author names, URLs or paths in the on-disk tag index.
    auto stamp = book.path.toUtf8() + '\0' + QByteArray::number(book.bytes) + '/' +
                 QByteArray::number(book.modified, 'f', 6);
    return QString::fromLatin1(QCryptographicHash::hash(stamp, QCryptographicHash::Sha256).toHex());
}
} // namespace

TagIndex::TagIndex(QVector<Book> &books, QString directory) {
    if (!directory.isEmpty()) file = directory + "/pdf-tags-v2.json";
    QFile cache(file);
    QJsonObject known;
    if (!file.isEmpty() && cache.open(QIODevice::ReadOnly) && cache.size() <= 32 * 1024 * 1024)
        known = QJsonDocument::fromJson(cache.readAll()).object();
    for (int i = 0; i < books.size(); ++i) {
        auto &book = books[i];
        auto key = cacheKey(book);
        auto values = known.value(key).toArray();
        if (values.size() == 3)
            book.details = {values[0].toInt(-1), values[1].toInt(-1), values[2].toInt(-1)};
        if (values.size() == 3 && book.details.valid()) {
            saved.insert(key, values);
        } else {
            // The format is known by filename even for an offline file.
            book.details = {Document::isDjVu(book.path) ? Book::DjVu : 0};
            jobs.append({i, book.path, key});
        }
    }
    dirty = saved.size() != known.size();
}

void TagIndex::run(const std::function<bool()> &cancelled, const std::function<void(Batch, bool)> &publish) {
    if (pending()) {
        std::unique_ptr<fz_context, decltype(&fz_drop_context)> ctx(fz_new_context(nullptr, nullptr, 8 << 20),
                                                                    fz_drop_context);
        if (!ctx) {
            publish({}, true);
            return;
        }
        auto quiet = [](void *, const char *) {};
        fz_set_warning_callback(ctx.get(), quiet, nullptr);
        fz_set_error_callback(ctx.get(), quiet, nullptr);
        Batch batch;
        QElapsedTimer elapsed;
        elapsed.start();
        for (const auto &job : std::as_const(jobs)) {
            if (cancelled()) return;
            auto details = identify(ctx.get(), job.path);
            if (details.valid()) {
                saved.insert(job.key, QJsonArray{details.tags, details.pages, details.chapters});
                dirty = true;
                batch.append({job.row, details});
            }
            if (!batch.isEmpty() && elapsed.elapsed() >= 50) {
                publish(std::move(batch), false);
                batch.clear();
                elapsed.restart();
            }
        }
        if (cancelled()) return;
        publish(std::move(batch), true);
    }
    if (dirty && !file.isEmpty() && !cancelled()) {
        QDir().mkpath(QFileInfo(file).absolutePath());
        QSaveFile cache(file);
        if (cache.open(QIODevice::WriteOnly)) {
            cache.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
            auto bytes = QJsonDocument(saved).toJson(QJsonDocument::Compact);
            if (cache.write(bytes) == bytes.size()) cache.commit();
        }
    }
}
