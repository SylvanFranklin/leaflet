#include "window.h"

void Window::startSession(const QStringList &files) {
    if (sessionStarted) return;
    sessionStarted = true;
    sessionDelay.setSingleShot(true);
    sessionDelay.setInterval(400);
    connect(&sessionDelay, &QTimer::timeout, this, &Window::saveSession);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Window::saveSession);

    // Restore tab labels immediately. Only the selected document needs a
    // decoder, a password prompt or a page raster at launch.
    if (prefs.restoreTabs) {
        const auto paths = history.value("session/files").toStringList();
        const auto active = history.value("session/active").toString();
        QSet<QString> seen;
        int selectedTab = 0;
        for (const auto &path : paths) {
            const QFileInfo file(path);
            if (!file.isAbsolute() || !file.isFile()) continue;
            const auto resolved = file.canonicalFilePath();
            if (resolved.isEmpty() || seen.contains(resolved)) continue;
            seen.insert(resolved);
            if (path == active) selectedTab = tabs.size();
            placeTab(std::make_shared<Tab>(++nextID, resolved));
        }
        if (!tabs.isEmpty()) activate(tabs[selectedTab]);
    }

    // Explicitly opened files take focus, reusing a saved tab when possible.
    for (const auto &file : files)
        open(file);
    openNext();
    scheduleSessionSave();
}

void Window::scheduleSessionSave() {
    if (sessionStarted) sessionDelay.start();
}

void Window::saveSession() {
    sessionDelay.stop();
    QStringList files;
    for (const auto &item : std::as_const(tabs)) {
        if (item->path.isEmpty()) continue;
        files.append(item->path);
        save(item);
    }
    if (sessionStarted) {
        if (prefs.restoreTabs && !files.isEmpty()) {
            history.setValue("session/files", files);
            history.setValue("session/active", files.contains(lastDocument) ? lastDocument : files.last());
        } else
            history.remove("session");
    }
    history.sync();
}

void Window::save(const TabPtr &source) {
    // Unvisited session tabs still have a valid view on disk.
    const auto &r = source->r;
    if (!r.pages) return;
    history.beginGroup(QUrl::toPercentEncoding(source->path));
    history.setValue("page", int(r.page));
    history.setValue("spread", source->spread);
    history.setValue("other_zoom", int(source->otherZoom));
    history.setValue("other_fit_width", bool(source->otherFitWidth));
    history.setValue("other_x", int(source->otherX));
    history.setValue("zoom", int(r.zoom));
    history.setValue("fit_width", bool(r.fit_width));
    history.setValue("width", int(r.width));
    history.setValue("x", int(r.x));
    history.setValue("y", int(r.y));
    history.beginGroup("marks");
    for (auto it = source->marks.cbegin(); it != source->marks.cend(); ++it)
        history.setValue(it.key(), it.value());
    history.endGroup();
    history.endGroup();
}

void Window::restoreView(const TabPtr &source, int count, bool fromSession) {
    auto &r = source->r;
    r.pages = count;
    source->otherZoom = r.zoom = prefs.zoom;
    source->otherFitWidth = prefs.width;
    r.step = prefs.step;
    r.fit_width = prefs.width;
    history.beginGroup(QUrl::toPercentEncoding(source->path));
    r.page = prefs.resume ? qBound(1, history.value("page", 1).toInt(), count) : 1;
    if (fromSession && prefs.resume) {
        source->spread = history.value("spread", false).toBool();
        source->otherZoom = qBound(20, history.value("other_zoom", prefs.zoom).toInt(), 800);
        source->otherFitWidth = history.value("other_fit_width", prefs.width).toBool();
        source->otherX = qBound(0, history.value("other_x").toInt(), 32000);
        r.zoom = qBound(20, history.value("zoom", prefs.zoom).toInt(), 800);
        r.fit_width = history.value("fit_width", prefs.width).toBool();
        r.width = qBound(0, history.value("width").toInt(), 32000);
        r.x = qBound(0, history.value("x").toInt(), 32000);
        r.y = qBound(-32000, history.value("y").toInt(), 32000);
    }
    history.beginGroup("marks");
    for (const auto &key : history.childKeys())
        source->marks.insert(key, history.value(key).toInt());
    history.endGroup();
    history.endGroup();
}
