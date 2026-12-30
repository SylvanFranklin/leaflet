#include "window.h"
#include "metadata.h"

class Application : public QApplication {
  public:
    using QApplication::QApplication;
    Window *window = nullptr;
    QStringList pending;
    bool event(QEvent *event) override {
        if (event->type() == QEvent::FileOpen) {
            auto file = static_cast<QFileOpenEvent *>(event)->file();
            if (window) {
                window->open(file);
                window->show();
                window->raise();
            } else
                pending.append(file);
            return true;
        }
        return QApplication::event(event);
    }
};

int main(int argc, char **argv) {
    bool init = false, help = false;
    bool check = false, dump = false, defaults = false;
    bool list = false, withTags = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArrayView option(argv[i]);
        if (option == "--init-config") init = true;
        if (option == "--help") help = true;
        if (option == "--check-config") check = true;
        if (option == "--dump-config") dump = true;
        if (option == "--default-config") defaults = true;
        if (option == "--list") list = true;
        if (option == "--list-tags") withTags = true;
    }
    QCoreApplication::setApplicationName("Leaflet");
    QCoreApplication::setOrganizationName("Leaflet");
    if (list || withTags || check || dump || defaults || init || help) {
        // Catalog queries should also work in a shell without a display server.
        QCoreApplication app(argc, argv);
        QTextStream stream(stdout);
        if (help) {
            stream << "Usage: leaflet [DOCUMENT… | OPTION]\n"
                      "  Open PDF and DjVu files in separate tabs\n"
                      "  --init-config     Create config.toml if missing\n"
                      "  --default-config  Print the TOML template\n"
                      "  --check-config    Validate settings and print the config path\n"
                      "  --dump-config     Print parsed settings as JSON\n"
                      "  --list            List PDF and DjVu paths\n"
                      "  --list-tags       List tags and document paths\n";
            return 0;
        }
        if (defaults) {
            QFile file(":/config.toml");
            if (!file.open(QIODevice::ReadOnly)) return 1;
            stream << QString::fromUtf8(file.readAll());
            return 0;
        }
        auto dir = qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config");
        auto path = dir + "/leaflet/config.toml";
        if (init && !QFileInfo::exists(path)) {
            if (!QDir().mkpath(dir + "/leaflet") || !QFile::copy(":/config.toml", path)) {
                qWarning().noquote() << "Cannot create" << path;
                return 1;
            }
            QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
        }
        if ((check || dump || init) && !QFileInfo(path).isFile()) {
            qWarning().noquote() << "Missing" << path;
            return 1;
        }
        auto settings = Settings::load(dir);
        if (!settings.warning.isEmpty()) {
            qWarning().noquote() << path << settings.warning;
            return 1;
        }
        if (dump) {
            stream << QString::fromUtf8(QJsonDocument(settings.effective).toJson());
            return 0;
        }
        if (check || init) {
            stream << path << " OK\n";
            return 0;
        }
        auto books = scan(settings);
        if (withTags) {
            TagIndex tags(books);
            tags.run([] { return false; },
                     [&](const TagIndex::Batch &batch, bool) {
                         for (auto [row, labels] : batch)
                             books[row].details = labels;
                     });
        }
        for (const auto &book : std::as_const(books)) {
            if (withTags) {
                QStringList names;
                for (auto [flag, name] : Book::filters)
                    if (book.details.tags & flag) names << name;
                stream << names.join(' ') << '\t';
            }
            stream << book.path << "\n";
        }
        return 0;
    }
    Application app(argc, argv);
    Window window;
    app.window = &window;
    window.show();
    for (const auto &file : std::as_const(app.pending))
        window.open(file);
    for (const auto &file : app.arguments().mid(1))
        if (!file.startsWith("-psn")) window.open(file);
    int result = app.exec();
    app.window = nullptr;
    return result;
}
