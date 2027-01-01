#include "window.h"
#include "metadata.h"
#include <cmath>

QFont readerFont() {
    // Some platforms return the regular UI font for FixedFont, especially
    // without a desktop session. Check what Qt resolved before drawing.
    static const QFont font = [] {
        auto fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        if (QFontInfo(fixed).fixedPitch()) return fixed;
        for (auto family : {"Menlo", "DejaVu Sans Mono", "Liberation Mono", "Courier New"}) {
            if (QFontDatabase::isFixedPitch(family)) return QFont(family);
        }
        for (const auto &family : QFontDatabase::families())
            if (QFontDatabase::isFixedPitch(family)) return QFont(family);
        fixed.setStyleHint(QFont::Monospace);
        fixed.setFixedPitch(true);
        return fixed;
    }();
    return font;
}

static QString directory() {
    return qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config");
}

static QString statePath() {
    const auto base = qEnvironmentVariable("XDG_STATE_HOME");
    if (QDir::isAbsolutePath(base)) return QDir(base).filePath("leaflet/state.ini");
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/state.ini";
}

Window::Window() : configDir(directory()), history(statePath(), QSettings::IniFormat) {
    QDir().mkpath(configDir + "/leaflet");
    auto configFile = configDir + "/leaflet/config.toml";
    if (!QFile::exists(configFile) && QFile::copy(":/config.toml", configFile))
        QFile::setPermissions(configFile, QFile::ReadOwner | QFile::WriteOwner);
#if defined(Q_OS_MACOS) && QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (qApp->platformName() == "cocoa") {
        setWindowFlags(windowFlags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
        setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
    }
#endif
    setAttribute(Qt::WA_OpaquePaintEvent);
    setWindowTitle("Leaflet");
    setWindowIcon(QIcon(":/assets/leaflet.png"));
    setFont(readerFont());
    styleInterface();
    setMinimumSize(490, 360);

    setAcceptDrops(true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    auto shortcut = [this](QKeySequence key, auto callback) {
        auto *binding = new QShortcut(key, this);
        connect(binding, &QShortcut::activated, this, callback);
    };
    shortcut(QKeySequence("Ctrl+K"), [this] { commandPalette(); });
    shortcut(QKeySequence("Ctrl+Shift+D"), [this] { downloadReference(); });
    shortcut(QKeySequence::Open, [this] {
#ifndef Q_OS_MACOS
        if (mode == Reading) {
            action("C-o");
            return;
        }
#endif
        openFile();
    });
    setupTabs();
    commands.run = [this](const QString &key) { runPaletteCommand(key); };
    shortcut(QKeySequence::Quit, [this] { close(); });
#ifdef Q_OS_MACOS
    shortcut(QKeySequence::Find, [this] {
        if (mode == Reading && dictionary.isHidden() && commands.isHidden()) action("/");
    });
    shortcut(QKeySequence::Preferences, [this] { action(":config"); });
    shortcut(QKeySequence("Ctrl+M"), [this] { showMinimized(); });
#endif
    renderer.setMaxThreadCount(1);
    renderer.setExpiryTimeout(-1);
    finder.setMaxThreadCount(1);
    files.setMaxThreadCount(1);
    tagger.setMaxThreadCount(1);
    tagger.setThreadPriority(QThread::LowPriority);
    for (auto button : {&onlyPapers, &onlyTypst, &onlyOutline}) {
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setAutoDefault(false);
        button->setCursor(Qt::PointingHandCursor);
        auto f = font();
        f.setPixelSize(12);
        button->setFont(f);
        connect(button, &QPushButton::clicked, this, [this, button](bool enabled) {
            auto words = input.text().simplified().split(' ', Qt::SkipEmptyParts);
            words.removeIf(
                [&](const QString &word) { return word.compare(button->text(), Qt::CaseInsensitive) == 0; });
            if (enabled) words.prepend(button->text());
            auto text = words.join(' ');
            input.setText(text.isEmpty() ? text : text + ' ');
            input.setFocus();
        });
    }
    onlyPapers.setToolTip("Filter by likely research papers");
    onlyTypst.setToolTip("Filter by PDFs compiled with Typst");
    onlyOutline.setToolTip("Filter by documents with chapters · Ctrl+Return opens the selected outline");
    dictionary.installEventFilter(this);
    dictionary.word.installEventFilter(this);
    dictionary.result.installEventFilter(this);
    connect(&dictionary.word, &QLineEdit::returnPressed, this, [this] { define(dictionary.word.text()); });
    connect(&dictionary.word, &QLineEdit::textEdited, this, [this] {
        ++lookupID;
        dictionary.result.hide();
        dictionary.arrange();
    });
    input.installEventFilter(this);
    connect(&input, &QLineEdit::textChanged, this, [this] {
        if (picker()) filter();
    });
    connect(&input, &QLineEdit::returnPressed, this, [this] { accept(); });
    toast.setSingleShot(true);
    connect(&toast, &QTimer::timeout, this, [this] {
        message.clear();
        update();
    });
    renderDelay.setSingleShot(true);
    connect(&renderDelay, &QTimer::timeout, this, &Window::render);
    load();
    list(Library);
    connect(&refresh, &QTimer::timeout, this, [this] {
        if (mode == Library && dictionary.isHidden() && isActiveWindow() && !scanning &&
            input.text() == prefs.query)
            load();
    });
    // Editors commonly save by renaming a new file over the watched inode.
    auto watcher = new QFileSystemWatcher(this);
    auto reload = new QTimer(this);
    reload->setSingleShot(true);
    reload->setInterval(250);
    watcher->addPath(configDir + "/leaflet");
    watcher->addPath(configFile);
    connect(watcher, &QFileSystemWatcher::fileChanged, reload, qOverload<>(&QTimer::start));
    connect(watcher, &QFileSystemWatcher::directoryChanged, reload, qOverload<>(&QTimer::start));
    connect(reload, &QTimer::timeout, this, [this, watcher, configFile] {
        if (!QFileInfo(configFile).isFile()) return;
        if (!watcher->files().contains(configFile)) watcher->addPath(configFile);
        load(true);
    });
}
Window::~Window() {
    if (!sessionStarted || sessionDelay.isActive()) saveSession();
    for (const auto &item : std::as_const(tabs))
        ++item->query;
    ++lookupID;
    ++previewID;
    ++index;
    ++renderID;
    ++selectID;
    renderer.clear();
    files.clear();
    tagger.clear();
    finder.clear();
    renderer.start([this] { engines.clear(); });
    renderer.waitForDone();
    files.waitForDone();
    tagger.waitForDone();
    finder.waitForDone();
}

void Window::load(bool automatic) {
    auto s = Settings::load(configDir);
    for (QString name : {"papers", "textbooks"}) {
        if (!s.collections.contains(name)) {
            const auto folder = QDir::home().filePath(name);
            s.collections.insert(name, folder);
            if (QDir(folder).exists() && !s.roots.contains(folder)) s.roots.append(folder);
        }
    }
    if (!s.warning.isEmpty()) {
        notice(s.warning);
        if (index != 0) return;
    }
    if (automatic && s.effective == prefs.effective) return;
    if (index == 0 || sender() != &refresh) {
        if (index == 0 || s.windowSize != prefs.windowSize) resize(s.windowSize);
        if (s.fullscreen != prefs.fullscreen)
            setWindowState(s.fullscreen ? windowState() | Qt::WindowFullScreen
                                        : windowState() & ~Qt::WindowFullScreen);
        if (s.refreshSeconds)
            refresh.start(s.refreshSeconds * 1000);
        else
            refresh.stop();
        if (mode == Library && input.text() == prefs.query) input.setText(s.query);
        // A library refresh or a new paper must not change a tab's reading position.
        auto configure = [&](Tab &item) {
            item.r.step = s.step;
            if (!item.id || prefs.width != s.width) item.r.fit_width = s.width;
            if (!item.id || prefs.zoom != s.zoom) item.r.zoom = s.zoom;
        };
        if (tabs.isEmpty()) configure(*tab);
        for (const auto &item : std::as_const(tabs))
            configure(*item);
        if (prefs.restoreTabs != s.restoreTabs) scheduleSessionSave();
        // A saved override lasts until the configured color matches it.
        // Keep s.effective unchanged so file watching compares the actual config.
        if (history.contains("appearance/dark")) {
            const bool saved = history.value("appearance/dark").toBool();
            if (s.darkPages == saved && s.warning.isEmpty()) history.remove("appearance/dark");
            s.darkPages = saved;
        }
        if (s.darkPages != prefs.darkPages && !preview.isNull()) preview.invertPixels();
        prefs = s;
        arrange();
        images.setMaxCost(prefs.cache * 1024);
        lights();
    }
    if (automatic) render();
    scanning = true;
    auto id = ++index;
    files.clear();
    tagger.clear();
    files.start([this, id, s] {
        auto result = scan(s);
        if (index != id) return;
        TagIndex tags(result);
        auto finish = [this, id, result = std::move(result), tags = std::move(tags)]() mutable {
            if (index != id) return;
            scanning = false;
            if (prompting() && origin == Library) {
                // Avoid drawing old row indices against the new catalog.
                rows.clear();
                matches.clear();
                catalog.clear();
            }
            const auto state = mode == Library ? libraryState() : LibraryState();
            books = std::move(result);
            tagging = tags.pending();
            if (mode == Library) list(Library, &state);
            tagBooks(id, std::move(tags));
        };
        QMetaObject::invokeMethod(this, std::move(finish));
    });
}

// The picker already has the filenames. Read uncached tags separately from the
// file and render workers so a large collection cannot delay reading or lookup.
void Window::tagBooks(unsigned id, TagIndex tags) {
    tagger.start([this, id, tags = std::move(tags)]() mutable {
        auto cancelled = [this, id] { return index != id; };
        tags.run(cancelled, [this, id](TagIndex::Batch batch, bool done) {
            QMetaObject::invokeMethod(this, [this, id, batch = std::move(batch), done] {
                if (index != id) return;
                bool papersChanged = false;
                for (auto [row, labels] : batch) {
                    papersChanged |= (books[row].details.tags ^ labels.tags) & Book::Paper;
                    books[row].details = labels;
                }
                tagging = !done;
                if (mode == Library && (filterTags || papersChanged))
                    filter(librarySelectionMoved);
                else if (libraryVisible())
                    update();
            });
        });
    });
}

void Window::notice(QString text, int duration) {
    message = text;
    toast.start(duration);
    update();
}

void Window::openFile() {
    const auto paths = QFileDialog::getOpenFileNames(this, "Open documents", {},
                                                     "PDF and DjVu (*.pdf *.PDF *.djvu *.DJVU *.djv *.DJV)");
    for (const auto &file : paths)
        open(file);
}

void Window::openNext() {
    while (!opening && mode != Password && !openQueue.isEmpty())
        startOpen(openQueue.dequeue());
    if (!opening && mode != Password && tab->needsOpen()) readDocument(tab->path, {}, false, tab);
}

void Window::open(QString file, QString secret, bool showOutline) {
    commands.dismiss();
    OpenRequest request{file, showOutline, tab->isSearch() ? tab : nullptr};
    if (opening || mode == Password) {
        openQueue.enqueue(request);
        return;
    }
    startOpen(request, secret);
}

void Window::startOpen(OpenRequest request, QString secret) {
    // Only the first file in a batch can take the original Search tab.
    const auto destination = tabs.contains(request.destination) ? request.destination : nullptr;
    auto file = request.file;
    if (file.startsWith("~/")) file.replace(0, 1, QDir::homePath());
    const QFileInfo info(file);
    if (!info.isFile() || info.canonicalFilePath().isEmpty()) {
        notice("File unavailable · " + file);
        return;
    }
    file = info.canonicalFilePath();
    for (int i = 0; i < tabs.size(); ++i) {
        if (tabs[i]->path != file) continue;
        activate(tabs[i]);
        if (tab->needsOpen())
            readDocument(file, secret, request.outline, tab);
        else if (request.outline)
            list(Contents);
        if (destination) closeTab(tabs.indexOf(destination));
        return;
    }

    readDocument(file, secret, request.outline, destination);
}

void Window::readDocument(const QString &file, const QString &secret, bool outline,
                          const TabPtr &destination) {
    closeDictionary();
    resetHints();
    opening = true;
    pendingPath = file;
    pendingOutline = outline;
    auto next = std::make_shared<Tab>(++nextID, file, secret);
    update();
    renderer.start([this, next, destination] {
        auto book = Document::open(next->path, next->password);
        const auto error = book->error;
        const auto locked = book->locked;
        const int count = book->count;
        if (error.isEmpty()) engines.insert(next->id, book.release());
        QMetaObject::invokeMethod(this, [this, next, destination, error, locked, count] {
            opening = false;
            if (destination && !tabs.contains(destination)) {
                // The user closed the target tab while the file was opening.
                if (error.isEmpty()) renderer.start([this, id = next->id] { engines.remove(id); });
                openNext();
                return;
            }
            if (locked) {
                if (destination && destination->needsOpen() && tab != destination) {
                    // Ask when this tab next becomes active.
                    openNext();
                    return;
                }
                if (destination && tab != destination) activate(destination);
                prompt(Password);
                if (!next->password.isEmpty()) notice("Incorrect password");
                return;
            }
            if (error.isEmpty())
                finishOpen(next, count, destination);
            else {
                if (destination && destination->needsOpen()) closeTab(tabs.indexOf(destination));
                notice(error);
            }
            openNext();
        });
    });
}

void Window::finishOpen(const TabPtr &next, int count, const TabPtr &destination) {
    restoreView(next, count, destination && destination->needsOpen());
    placeTab(next, tabs.indexOf(destination));
    if (!destination || tab == destination) {
        activate(next);
        if (pendingOutline) list(Contents);
    }
    renderer.start([this, next] {
        auto *doc = engine(next);
        auto items = doc ? doc->chapters() : QVector<Chapter>();
        QMetaObject::invokeMethod(this, [this, next, items = std::move(items)] {
            next->chapters = items;
            next->chaptersReady = true;
            if (tab == next && mode == Contents) list(Contents);
        });
    });
}

DictionaryPanel::DictionaryPanel(QWidget *parent) : QWidget(parent) {
    hide();
    auto f = readerFont();
    f.setPixelSize(16);
    word.setFont(f);
    word.setFrame(false);
    word.setPlaceholderText("Look up a word…");
    word.setAccessibleName("Dictionary word");
    word.setAttribute(Qt::WA_MacShowFocusRect, false);
    f.setPixelSize(14);
    result.setFont(f);
    result.setReadOnly(true);
    result.setAccessibleName("Definition");
    result.setFrameShape(QFrame::NoFrame);
    result.setAttribute(Qt::WA_MacShowFocusRect, false);
    result.hide();
}

void DictionaryPanel::arrange() {
    const int w = qMin(560, width() - 64);
    const int h = qMin(340, height() - 64);
    box = QRect((width() - w) / 2, (height() - h) / 3, w, 48);
    word.setGeometry(box.adjusted(50, 3, -16, -3));
    if (!result.isHidden()) {
        result.setFixedWidth(w - 28);
        const int lines = qCeil(result.document()->size().height());
        const int body = qBound(32, lines + 4, h - 68);
        result.setGeometry(box.x() + 14, box.y() + 56, w - 28, body);
        box.setHeight(body + 68);
    }
    update();
}

void Window::closeDictionary() {
    if (dictionary.isHidden()) return;
    ++lookupID;
    dictionary.hide();
    dictionary.word.clear();
    dictionary.result.clear();
    if (mode == Reading)
        setFocus();
    else
        input.setFocus();
}

// Without Lung Collapse, show the built-in panel instead.
void Window::openLungCollapse(const QString &word) {
    if (opening) return;
#ifdef Q_OS_MACOS
    QUrl url("lung-collapse://define");
    const auto text = QString::fromLatin1(QUrl::toPercentEncoding(word.simplified()));
    if (!text.isEmpty()) url.setQuery("word=" + text, QUrl::StrictMode);
    if (launch(url)) {
        closeDictionary();
        return;
    }
#endif
    define(word);
}

void Window::define(QString word) {
    if (opening) return;
    const auto id = ++lookupID;
    dragging = false;
    unsetCursor();
    word = word.simplified();
    dictionary.setGeometry(viewport());
    dictionary.word.setText(word);
    dictionary.result.setVisible(!word.isEmpty());
    dictionary.show();
    if (word.isEmpty()) {
        dictionary.word.setFocus();
        dictionary.arrange();
        return;
    }
    dictionary.result.setPlainText("Looking up…");
    dictionary.result.setFocus();
    dictionary.word.deselect();
    dictionary.word.setCursorPosition(0);
    dictionary.arrange();
    files.start(
        [this, id, word, dict = prefs.dictionary] {
            if (id != lookupID) return;
            auto text = lookup(word, dict);
            QMetaObject::invokeMethod(this, [this, id, text] {
                if (id != lookupID) return;
                dictionary.result.setPlainText(text.isEmpty()
                                                   ? "No local definition found. Try a different "
                                                     "form or configure a dictionary in config.toml."
                                                   : text);
                dictionary.arrange();
            });
        },
        1);
}

void Window::lights() {
#ifdef Q_OS_MACOS
    if (isVisible() && qApp->platformName() == "cocoa") trafficLights(this, prefs.lights);
#endif
}
void Window::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    lights();
    QTimer::singleShot(0, this, &Window::lights);
}
void Window::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange || event->type() == QEvent::ActivationChange)
        QTimer::singleShot(0, this, &Window::lights);
}

// The interface has one palette. The reader preference affects page rasters only.
void Window::styleInterface() {
    QPalette pal = QApplication::palette();
    for (auto role : {QPalette::Window, QPalette::Base, QPalette::ToolTipBase})
        pal.setColor(role, Qt::black);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ToolTipText, QPalette::ButtonText,
                      QPalette::PlaceholderText, QPalette::HighlightedText})
        pal.setColor(role, Qt::white);
    pal.setColor(QPalette::AlternateBase, QColor("#101010"));
    pal.setColor(QPalette::Button, QColor("#171717"));
    pal.setColor(QPalette::Highlight, QColor("#a8143e"));
    pal.setColor(QPalette::Disabled, QPalette::Text, QColor("#888888"));
    QApplication::setPalette(pal);
    setPalette(pal);
    input.setFrame(false);
    input.setAttribute(Qt::WA_MacShowFocusRect, false);
    auto edit = pal;
    edit.setColor(QPalette::Base, Qt::transparent);
    input.setPalette(edit);
    dictionary.word.setPalette(edit);
    commands.field.setPalette(edit);
    dictionary.result.setPalette(pal);
    const auto style =
        "QPushButton {color:white; border:1px solid #484848; background:black; border-radius:5px;}"
        "QPushButton:hover {border-color:white;}"
        "QPushButton:checked {color:white; background:#861236; border-color:#b21541;}";
    for (auto button : {&onlyPapers, &onlyTypst, &onlyOutline})
        button->setStyleSheet(style);
}
void Window::arrange() {
    arrangeTabs();
    if (!commands.isHidden()) commands.setGeometry(viewport());
    for (auto button : {&onlyPapers, &onlyTypst, &onlyOutline})
        button->setVisible(mode == Library);
    if (mode == Library) {
        const auto box = librarySearchBox();
        const bool narrow = box.width() < 596;
        const int w = narrow ? 56 : 68;
        int right = box.right() - 10;
        for (auto button : {&onlyOutline, &onlyTypst, &onlyPapers}) {
            const int length = button == &onlyOutline ? w + 14 : w;
            button->setGeometry(right - length, box.y() + 7, length, 26);
            right -= length + (narrow ? 4 : 6);
        }
        input.setGeometry(box.x() + 36, box.y() + 1, onlyPapers.x() - box.x() - 44, box.height() - 2);
    } else if (navigator()) {
        input.setGeometry(Navigator::field(navigatorBox()));
    } else if (prompting())
        input.setGeometry(promptBox().adjusted(34, 3, -16, -3));
    if (mode != Reading) {
        auto f = font();
        f.setPixelSize(15);
        input.setFont(f);
    }
    first = qMax(0, qMin(first, selected));
    if (selected >= first + capacity()) first = selected - capacity() + 1;
    update();
}
void Window::resizeEvent(QResizeEvent *) {
    dictionary.setGeometry(viewport());
    arrange();
    if (!libraryVisible()) renderDelay.start(35);
}
void Window::help() {
    auto dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("Leaflet shortcuts");
    auto layout = new QFormLayout(dialog);
    layout->setContentsMargins(28, 24, 28, 24);
    auto line = [&](QString keys, QString info) {
        auto label = new QLabel(keys);
        label->setFont(readerFont());
        layout->addRow(label, new QLabel(info));
    };
    line(QKeySequence("Ctrl+K").toString(QKeySequence::NativeText) + "   " +
             QKeySequence("Ctrl+Shift+D").toString(QKeySequence::NativeText),
         "Command palette, download reference");
    auto key = [](const char *binding) { return QKeySequence(binding).toString(QKeySequence::NativeText); };
    line(key("Ctrl+T") + "   " + key("Ctrl+W"), "New Search tab, close tab");
    line(key("Ctrl+1") + " … " + key("Ctrl+9") + "   gt   gT", "Switch to a tab, next tab, previous tab");
    line("Esc", "Dismiss a panel or return to the picker");
    line("o   t   M", "Library, chapters, marks");
    line("#paper #typst #outline #locked #djvu", "Combine tags to filter the library");
    line("Ctrl-Return   Ctrl-i   Ctrl-d", "Picker · chapters, page colors, dictionary");
    line("Ctrl-g", "Show file, page and zoom briefly");
    line("↑ ↓   Ctrl-n/p   ↵", "Choose a result and open it");
    line("j k   h l", "Scroll vertically or horizontally");
    line("← →   Space", "Previous or next page, advance");
    line("Ctrl-d/u   Ctrl-f/b", "Half screen, full page");
    line("gg   G   42G", "First, last, or numbered page");
    line("Ctrl-o/i", "Jump back or forward");
    line("f   p   ↵", "Follow a link, preview it, jump from preview");
    line("[   ]", "Previous or next chapter");
    line("ma   'a", "Set or visit mark a");
    line("/   n N   Esc", "Search, next, previous, picker");
    line("s   S", "Fit page width or show the whole page");
    line("K J   + −   zz", "Zoom in or out, center vertically");
    line("d", "Toggle two-page view or look up selected text");
    line("y   D", "Copy selection, open Lung Collapse");
    line("i / I   F", "Invert document colors, fullscreen");
    line("?   q", "Help or quit");
    dialog->show();
}
