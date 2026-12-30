#include "papers.h"
#include "window.h"
#include "pdf.h"
#include <QtNetwork>

namespace Papers {
Request resolve(QString reference) {
    const auto text = reference.simplified();
    static const QRegularExpression arxiv(
        R"((?:^|arxiv\s*:\s*|arxiv\.org/(?:abs|pdf)/)(\d{4}\.\d{4,5}(?:v\d+)?|[a-z.-]+/\d{7}(?:v\d+)?)\b)",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression doi(R"(\b10\.\d{4,9}/[^\s"<>]+)",
                                        QRegularExpression::CaseInsensitiveOption);
    if (auto match = arxiv.match(text); match.hasMatch())
        return {QUrl("https://arxiv.org/pdf/" + match.captured(1))};
    if (text.startsWith("https://") && QUrl(text).path().endsWith(".pdf", Qt::CaseInsensitive))
        return {QUrl(text)};
    if (auto match = doi.match(text); match.hasMatch()) {
        auto id = match.captured().remove(QRegularExpression("[.,;:]+$"));
        if (id.endsWith(')') && id.count(')') > id.count('(')) id.chop(1);
        QUrl endpoint("https://api.openalex.org");
        endpoint.setPath("/works/https://doi.org/" + id);
        return {endpoint, true};
    }
    if (text.contains("://")) return {QUrl(text)};
    QUrl endpoint("https://api.openalex.org/works");
    QUrlQuery query;
    query.addQueryItem("search", text);
    query.addQueryItem("filter", "has_pdf_url:true");
    query.addQueryItem("select", "title,publication_year,locations,best_oa_location");
    query.addQueryItem("per_page", "8");
    endpoint.setQuery(query);
    return {endpoint, true, true};
}

// No overwrites, even when the same title belongs to two different editions.
QString store(const QString &folder, QString title, const QByteArray &data) {
    if (!data.startsWith("%PDF-") || !data.right(4096).contains("%%EOF")) return {};
    QDir directory(folder);
    if (!directory.mkpath(".")) return {};
    title = title.remove(QRegularExpression("\\.pdf$", QRegularExpression::CaseInsensitiveOption))
                .replace(QRegularExpression("[^\\p{L}\\p{N} .,()_-]+"), " ")
                .simplified()
                .left(78);
    while (title.startsWith('.'))
        title.remove(0, 1);
    if (title.isEmpty()) title = "Paper";
    QTemporaryFile temp(directory.filePath(".leaflet-XXXXXX.pdf"));
    if (!temp.open() || temp.write(data) != data.size() || !temp.flush()) return {};
    temp.close();
    {
        Pdf pdf(temp.fileName());
        if (pdf.locked || !pdf.error.isEmpty() || pdf.count <= 0) return {};
    }
    for (int i = 1; i <= 999; ++i) {
        auto path = directory.filePath(title + (i == 1 ? "" : QString(" (%1)").arg(i)) + ".pdf");
        QFile existing(path);
        if (existing.exists()) {
            if (!QFileInfo(path).isSymLink() && existing.size() == data.size() &&
                existing.open(QIODevice::ReadOnly) && existing.readAll() == data)
                return path;
            continue;
        }
        if (!temp.rename(path)) return {};
        temp.setAutoRemove(false);
        return path;
    }
    return {};
}

struct Candidate {
    QString title;
    QUrl url;
};

QVector<Candidate> candidates(QJsonObject response, bool search) {
    QVector<Candidate> result;
    const auto works = search ? response["results"].toArray() : QJsonArray{response};
    for (auto value : works) {
        auto work = value.toObject();
        auto locations = work["locations"].toArray();
        locations.prepend(work["best_oa_location"]);
        for (const auto &item : std::as_const(locations)) {
            auto location = item.toObject();
            auto pdf = QUrl(location["pdf_url"].toString());
            if (!location["is_oa"].toBool() || pdf.scheme() != "https") continue;
            result.append(
                {work["title"].toString() + " (" + QString::number(work["publication_year"].toInt()) + ")",
                 pdf});
            break;
        }
    }
    return result;
}

class Transfer : public QObject {
    QNetworkAccessManager network;
    QProgressDialog *progress;
    QString folder;
    std::function<void(QString)> finished;
    QPointer<QNetworkReply> active;

    void stop(QString message) {
        progress->hide();
        progress->deleteLater();
        deleteLater();
        if (!message.isEmpty()) finished(message);
    }

  public:
    Transfer(QWidget *window, QString path, std::function<void(QString)> done)
        : QObject(window), progress(new QProgressDialog("Finding paper…", "Cancel", 0, 0, window)),
          folder(path), finished(done) {
        progress->setWindowTitle("Leaflet");
        progress->setAutoClose(false);
        progress->setMinimumDuration(0);
        progress->show();
        connect(progress, &QProgressDialog::canceled, this, [this] {
            if (active) active->abort();
        });
    }

    void get(Request request, QString title = {}) {
        auto url = request.url;
        if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty())
            return stop("Use an HTTPS link, DOI, arXiv ID or title");
        progress->setLabelText((request.metadata ? "Looking up " : "Downloading from ") + url.host() + "…");
        QNetworkRequest req(url);
        req.setTransferTimeout(30000);
        req.setMaximumRedirectsAllowed(5);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setRawHeader("User-Agent", "Leaflet/0.1 (desktop PDF reader)");
        auto reply = network.get(req);
        active = reply;
        auto bytes = std::make_shared<QByteArray>();
        qint64 limit = request.metadata ? 8 * 1024 * 1024 : 128 * 1024 * 1024;
        connect(reply, &QNetworkReply::readyRead, this, [reply, bytes, limit] {
            bytes->append(reply->readAll());
            if (bytes->size() > limit) reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, request, title, bytes, limit] {
            active = nullptr;
            reply->deleteLater();
            if (progress->wasCanceled()) return stop({});
            if (bytes->size() > limit) return stop("Response too large");
            if (reply->error() != QNetworkReply::NoError)
                return stop("Could not download · " + reply->errorString());
            if (!request.metadata) {
                auto path = store(folder, title.isEmpty() ? request.url.fileName() : title, *bytes);
                return stop(path.isEmpty() ? "No readable PDF saved · check the link and folder" : path);
            }
            auto options = candidates(QJsonDocument::fromJson(*bytes).object(), request.search);
            if (options.isEmpty()) return stop("No open PDF found · try a title or direct link");
            int index = 0;
            if (request.search) {
                progress->hide();
                QStringList items;
                for (int i = 0; i < options.size(); ++i)
                    items << QString::number(i + 1) + ". " + options[i].title;
                bool ok;
                auto selected =
                    QInputDialog::getItem(progress->parentWidget(), "Download paper",
                                          "Choose an open PDF from OpenAlex", items, 0, false, &ok);
                index = items.indexOf(selected);
                if (!ok || index < 0) return stop({});
                progress->show();
            }
            get({options[index].url}, options[index].title);
        });
    }
};
} // namespace Papers

void Window::downloadReference() {
    if (mode == Password || opening) return;
    QString text;
    if (mode == Reading) {
        text = tab->selection.text.simplified();
        if (text.isEmpty() && framePage == tab->r.page) {
            auto point = position(mapFromGlobal(QCursor::pos()));
            for (const auto &link : tab->pages.value(tab->r.page).links)
                if (link.box.contains(point) && link.url.startsWith("https://")) text = link.url;
        }
    }
    bool ok;
    text = QInputDialog::getText(this, "Download reference paper",
                                 "Title, DOI, arXiv ID or HTTPS PDF link\nTitles and DOIs are sent to "
                                 "OpenAlex. Files go to ~/papers.",
                                 QLineEdit::Normal, text, &ok)
               .simplified();
    if (!ok || text.isEmpty()) return;
    auto transfer = new Papers::Transfer(this, QDir::home().filePath("papers"), [this](QString result) {
        if (!result.startsWith('/')) return notice(result, 6000);
        load();
        notice("Saved in ~/papers · " + QFileInfo(result).fileName(), 5000);
        open(result);
    });
    transfer->get(Papers::resolve(text));
}
