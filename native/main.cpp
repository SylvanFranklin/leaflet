#include "window.h"
#include "metadata.h"

class Application : public QApplication {
  public:
    using QApplication::QApplication;
    Window *window = nullptr;
    QString pending;
    bool event(QEvent *event) override {
        if (event->type() == QEvent::FileOpen) {
            auto file = static_cast<QFileOpenEvent *>(event)->file();
            if (window) {
                window->open(file);
                window->show();
                window->raise();
            } else
                pending = file;
            return true;
        }
        return QApplication::event(event);
    }
};

int main(int argc, char **argv) {
    bool list = false, withTags = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArrayView option(argv[i]);
        if (option == "--list") list = true;
        if (option == "--list-tags") withTags = true;
    }
    QCoreApplication::setApplicationName("Leaflet");
    QCoreApplication::setOrganizationName("Leaflet");
    if (list || withTags) {
        // Catalog queries should also work in a shell without a display server.
        QCoreApplication app(argc, argv);
        auto settings =
            Settings::load(qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config"));
        if (!settings.warning.isEmpty()) qWarning().noquote() << settings.warning;
        QTextStream stream(stdout);
        auto books = scan(settings);
        if (withTags) {
            TagIndex tags(books);
            tags.run([] { return false; },
                     [&](const TagIndex::Batch &batch, bool) {
                         for (auto [row, labels] : batch)
                             books[row].tags = labels;
                     });
        }
        for (const auto &book : std::as_const(books)) {
            if (withTags) {
                QStringList names;
                if (book.tags & Book::Paper) names << "#paper";
                if (book.tags & Book::Typst) names << "#typst";
                stream << names.join(' ') << '\t';
            }
            stream << book.path << "\n";
        }
        return settings.warning.isEmpty() ? 0 : 1;
    }
    Application app(argc, argv);
    Window window;
    app.window = &window;
    window.show();
    if (!app.pending.isEmpty())
        window.open(app.pending);
    else if (argc > 1 && !app.arguments()[1].startsWith("-psn"))
        window.open(app.arguments()[1]);
    int result = app.exec();
    app.window = nullptr;
    return result;
}
