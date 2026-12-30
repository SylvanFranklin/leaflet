#include "window.h"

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
    Application app(argc, argv);
    app.setApplicationName("Leaflet");
    app.setOrganizationName("Leaflet");
    if (app.arguments().contains("--list")) {
        auto settings =
            Settings::load(qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config"));
        if (!settings.warning.isEmpty()) qWarning().noquote() << settings.warning;
        QTextStream stream(stdout);
        for (auto &book : scan(settings))
            stream << book.path << "\n";
        return settings.warning.isEmpty() ? 0 : 1;
    }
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
