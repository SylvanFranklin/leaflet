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
static QString identity(const QString &path) {
    return QUrl::toPercentEncoding(QFileInfo(path).canonicalFilePath());
}
Window::Window()
    : configDir(directory()),
      history(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/state.ini",
              QSettings::IniFormat) {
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
    setWindowTitle("Leaflet");
    setWindowIcon(QIcon(logo));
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
    shortcut(QKeySequence::Close, [this] { close(); });
    shortcut(QKeySequence::Quit, [this] { close(); });
#ifdef Q_OS_MACOS
    shortcut(QKeySequence::Find, [this] {
        if (mode == Reading && dictionary.isHidden()) action("/");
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
    onlyOutline.setToolTip("Filter by documents with chapters · Ctrl+T opens the selected outline");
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
    save();
    ++lookupID;
    ++generation;
    ++query;
    ++index;
    ++renderID;
    ++selectID;
    renderer.clear();
    files.clear();
    tagger.clear();
    finder.clear();
    renderer.start([this] { document.reset(); });
    renderer.waitForDone();
    files.waitForDone();
    tagger.waitForDone();
    finder.waitForDone();
}

void Window::save() {
    if (path.isEmpty()) return;
    history.beginGroup(identity(path));
    history.setValue("page", int(r.page));
    history.beginGroup("marks");
    for (auto it = marks.begin(); it != marks.end(); ++it)
        history.setValue(it.key(), it.value());
    history.endGroup();
    history.endGroup();
    history.sync();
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
        prefs = s;
        r.step = prefs.step;
        r.fit_width = prefs.width;
        r.zoom = prefs.zoom;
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
            QString chosen;
            if (mode == Library && selected < matches.size()) chosen = books[matches[selected]].path;
            books = std::move(result);
            tagging = tags.pending();
            if (mode == Library) {
                list(Library);
                if (!chosen.isEmpty()) {
                    for (int i = 0; i < matches.size(); ++i) {
                        if (books[matches[i]].path == chosen) {
                            selected = i;
                            break;
                        }
                    }
                    arrange();
                }
            }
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
                for (auto [row, labels] : batch)
                    books[row].details = labels;
                tagging = !done;
                if (mode == Library && filterTags)
                    filter(true);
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
    const auto file = QFileDialog::getOpenFileName(this, "Open document", {},
                                                   "PDF and DjVu (*.pdf *.PDF *.djvu *.DJVU *.djv *.DJV)");
    if (!file.isEmpty()) open(file);
}

void Window::open(QString file, QString secret, bool showOutline) {
    if (file.startsWith("~/")) file.replace(0, 1, QDir::homePath());
    file = QFileInfo(file).absoluteFilePath();
    if (opening) {
        queuedFile = file;
        queuedOutline = showOutline;
        return;
    }
    if (!QFileInfo(file).isFile()) {
        notice("File unavailable · " + file);
        return;
    }
    closeDictionary();
    save();
    resetHints();
    opening = true;
    pendingPath = file;
    pendingOutline = showOutline;
    ++renderID;
    ++query;
    ++selectID;
    searching = false;
    requested.clear();
    auto id = ++generation;
    update();
    renderer.start([this, id, file, secret] {
        if (generation != id) return;
        auto next = Document::open(file, secret);
        auto error = next->error;
        auto locked = next->locked;
        int count = next->count;
        if (generation != id) return;
        if (error.isEmpty()) document = std::move(next);
        QMetaObject::invokeMethod(this, [this, id, error, locked, file, secret, count] {
            if (generation != id) return;
            opening = false;
            if (!queuedFile.isEmpty()) {
                auto next = queuedFile;
                const bool outline = queuedOutline;
                queuedFile.clear();
                if (!error.isEmpty()) {
                    open(next, {}, outline);
                    return;
                }
                QTimer::singleShot(0, this, [this, next, outline] { open(next, {}, outline); });
            }
            if (locked) {
                prompt(Password);
                if (!secret.isEmpty()) notice("Incorrect password");
                return;
            }
            if (!error.isEmpty()) {
                notice(error);
                render();
                return;
            }
            path = file;
            password = secret;
            marks.clear();
            back.clear();
            forward.clear();
            chapters.clear();
            chaptersReady = false;
            hits.clear();
            hitRanges.clear();
            hit = -1;
            selection = {};
            frame = {};
            framePage = 0;
            pages.clear();
            images.clear();
            requested.clear();
            r = {};
            r.pages = count;
            r.zoom = prefs.zoom;
            r.step = prefs.step;
            r.fit_width = prefs.width;
            history.beginGroup(identity(path));
            r.page = prefs.resume ? qBound(1, history.value("page", 1).toInt(), count) : 1;
            history.beginGroup("marks");
            for (auto k : history.childKeys())
                marks.insert(k, history.value(k).toInt());
            history.endGroup();
            history.endGroup();
            message.clear();
            normal();
            if (pendingOutline) list(Contents);
            renderer.start([this, id] {
                if (id != generation || !document) return;
                auto items = document->chapters();
                QMetaObject::invokeMethod(this, [this, id, items] {
                    if (id == generation) {
                        chapters = items;
                        chaptersReady = true;
                        if (mode == Contents) list(Contents);
                    }
                });
            });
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

void Window::define(QString word) {
    if (opening) return;
    const auto id = ++lookupID;
    dragging = false;
    unsetCursor();
    word = word.simplified();
    dictionary.setGeometry(rect());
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
    dictionary.result.setPalette(pal);
    const auto style =
        "QPushButton {color:white; border:1px solid #484848; background:black; border-radius:5px;}"
        "QPushButton:hover {border-color:white;}"
        "QPushButton:checked {color:white; background:#861236; border-color:#b21541;}";
    for (auto button : {&onlyPapers, &onlyTypst, &onlyOutline})
        button->setStyleSheet(style);
}
void Window::arrange() {
    for (auto button : {&onlyPapers, &onlyTypst, &onlyOutline})
        button->setVisible(mode == Library);
    if (mode == Library) {
        const bool narrow = width() < 620;
        const int w = narrow ? 56 : 68;
        int right = width() - pickerInset - 11;
        for (auto button : {&onlyOutline, &onlyTypst, &onlyPapers}) {
            const int length = button == &onlyOutline ? w + 14 : w;
            button->setGeometry(right - length, pickerSearch + 7, length, 26);
            right -= length + (narrow ? 4 : 6);
        }
        input.setGeometry(pickerInset + 36, pickerSearch + 1, onlyPapers.x() - pickerInset - 44,
                          pickerSearchHeight - 2);
    } else if (navigator()) {
        const auto box = navigatorBox();
        input.setGeometry(box.x() + 46, box.y() + 3, box.width() - 62, navigatorHeader - 9);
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
    dictionary.setGeometry(rect());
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
    line("Esc", "Dismiss a panel or return to the picker");
    line("o   t   M", "Library, chapters, marks");
    line("#paper #typst #outline #locked #djvu", "Combine tags to filter the library");
    line("Ctrl-t   Ctrl-i   Ctrl-d", "Picker · chapters, page colors, dictionary");
    line("Ctrl-g", "Show file, page and zoom briefly");
    line("↑ ↓   Ctrl-n/p   ↵", "Choose a result and open it");
    line("j k   h l", "Scroll vertically or horizontally");
    line("J K   Space", "Next or previous page, advance");
    line("Ctrl-d/u   Ctrl-f/b", "Half screen, full page");
    line("gg   G   42G", "First, last, or numbered page");
    line("Ctrl-o/i", "Jump back or forward");
    line("f   p   ↵", "Follow a link, preview it, jump from preview");
    line("[   ]", "Previous or next chapter");
    line("ma   'a", "Set or visit mark a");
    line("/   n N   Esc", "Search, next, previous, picker");
    line("s   S", "Fit page width or show the whole page");
    line("+ −   zz", "Zoom in or out, center vertically");
    line("y   d / D", "Copy selection or toggle dictionary");
    line("i / I   F", "Invert document colors, fullscreen");
    line("?   q", "Help or quit");
    dialog->show();
}
