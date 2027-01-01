#include "window.h"
#include <algorithm>
#include <cmath>

QRect Window::librarySearchBox() const {
    int top = viewport().top() + 8;
#ifdef Q_OS_MACOS
    if (!showBar() && prefs.lights && !isFullScreen()) top += 22;
#endif
    return {pickerInset, top, width() - 2 * pickerInset, 40};
}

int Navigator::capacity(const QRect &area, int limit) {
    return qBound(1, (area.height() - 64 - header - inset) / row, limit);
}

QRect Navigator::box(const QRect &area, int count, int rows, int maxWidth) {
    const int w = qMin(maxWidth, area.width() - 64);
    // Keep the search field still when filtering shrinks the panel.
    const int full = header + inset + rows * row;
    const int height = header + inset + qBound(1, count, rows) * row;
    return {area.left() + (area.width() - w) / 2, area.top() + (area.height() - full) / 3, w, height};
}

QRect Navigator::field(const QRect &box) {
    return {box.x() + 46, box.y() + 3, box.width() - 62, header - 9};
}

int Window::capacity() const {
    if (navigator()) return Navigator::capacity(viewport(), 9);
    const int reserved = prompting() ? promptHeight : 4;
    return qMax(1, (height() - pickerTop() - reserved) / pickerRow);
}

QRect Window::navigatorBox() const {
    return Navigator::box(viewport(), matches.size(), capacity(), 640);
}

QRect Window::promptBox() const {
    if (libraryVisible()) return {0, height() - promptHeight, width(), promptHeight};
    const int w = qMin(600, width() - 48);
    return {(width() - w) / 2, height() - 62, w, 44};
}

int Window::indexAt(QPoint point) const {
    auto box = navigator() ? navigatorBox() : rect();
    if (!box.contains(point)) return -1;
    const int y = point.y() - box.y() - (navigator() ? Navigator::header : pickerTop());
    const int row = navigator() ? Navigator::row : pickerRow;
    if (y < 0 || y >= row * capacity()) return -1;
    const int index = first + y / row;
    return index < matches.size() ? index : -1;
}
void Window::filter(bool keepSelection) {
    const int previous = keepSelection ? matches.value(selected, -1) : -1;
    auto q = input.text().simplified();
    QString root;
    filterTags = 0;
    if (mode == Library) {
        if (!keepSelection) librarySelectionMoved = false;
        auto words = q.split(' ', Qt::SkipEmptyParts);
        words.removeIf([&](const QString &token) {
            if (token.startsWith('#')) {
                for (auto [flag, name] : Book::filters) {
                    if (token.compare(name, Qt::CaseInsensitive) != 0) continue;
                    filterTags |= flag;
                    return true;
                }
                return false;
            }
            if (token.startsWith('@') && root.isEmpty()) {
                root = prefs.collections.value(token.mid(1).toCaseFolded());
                if (root.isEmpty()) return false;
                if (!root.endsWith('/')) root += '/';
                return true;
            }
            return false;
        });
        q = words.join(' ');
        onlyPapers.setChecked(filterTags & Book::Paper);
        onlyTypst.setChecked(filterTags & Book::Typst);
        onlyOutline.setChecked(filterTags & Book::Outline);
    }
    matches = ranked(catalog, rows.size(), q);
    if (!root.isEmpty() || filterTags)
        matches.removeIf([&](int i) {
            return (books[i].details.tags & filterTags) != filterTags ||
                   (!root.isEmpty() && !books[i].path.startsWith(root));
        });
    if (mode == Library) {
        // Preserve fuzzy rank (or recency for a blank query) within each
        // group. A paper written in Typst is still a paper.
        std::stable_partition(matches.begin(), matches.end(),
                              [&](int i) { return books[i].details.tags & Book::Paper; });
        if (!q.isEmpty()) {
            const auto exact = q.normalized(QString::NormalizationForm_C);
            std::stable_partition(matches.begin(), matches.end(), [&](int i) {
                return books[i]
                           .name.normalized(QString::NormalizationForm_C)
                           .compare(exact, Qt::CaseInsensitive) == 0;
            });
        }
    }
    if (previous == -1) first = 0;
    selected = previous == -1 ? 0 : qMax(0, int(matches.indexOf(previous)));
    if (mode == Contents && q.isEmpty()) {
        // Start at the current section even when the outline spans hundreds of rows.
        int current = 0;
        for (int i = 0; i < matches.size(); ++i) {
            const int page = rows[matches[i]].page;
            if (page <= tab->r.page && page >= current) {
                selected = i;
                current = page;
            }
        }
        first = qBound(0, selected - capacity() / 2, qMax(0, int(matches.size()) - capacity()));
    }
    arrange();
}
Window::LibraryState Window::libraryState() const {
    LibraryState state;
    state.text = input.text();
    state.cursor = input.cursorPosition();
    if (input.hasSelectedText())
        state.anchor = state.cursor == input.selectionStart() ? input.selectionEnd() : input.selectionStart();
    if (librarySelectionMoved && selected < matches.size()) {
        state.selectedPath = books[matches[selected]].path;
        state.first = first;
    }
    return state;
}

void Window::list(Mode target, const LibraryState *restore) {
    // An index or outline may arrive while the user is typing.
    const bool keepQuery = target == mode && (mode == Library || mode == Contents);
    mode = target;
    if (navigator()) {
        dragging = false;
        message.clear();
    }
    unsetCursor();
    rows.clear();
    if (target == Library)
        for (const auto &b : std::as_const(books))
            rows.append({b.name, 0});
    else if (target == Contents)
        rows = tab->chapters;
    else
        for (auto i = tab->marks.begin(); i != tab->marks.end(); ++i)
            rows.append({"Mark " + i.key(), i.value()});
    catalog.clear();
    for (auto &item : std::as_const(rows)) {
        catalog += item.title.normalized(QString::NormalizationForm_C).toCaseFolded().toUtf8();
        catalog += '\0';
    }
    if (restore || !keepQuery) {
        QSignalBlocker block(input);
        const auto text = restore ? restore->text : (target == Library ? prefs.query : QString());
        // Reset the shared editor's undo history between tabs, even for identical queries.
        if (restore == &tab->library || text != input.text()) input.setText(text);
    }
    input.setEchoMode(QLineEdit::Normal);
    input.setPlaceholderText(target == Library    ? "Find a document…"
                             : target == Contents ? "Find a chapter…"
                                                  : "Find a mark…");
    input.show();
    if (dictionary.isHidden() && commands.isHidden()) input.setFocus();
    if (target == Library) setWindowTitle(tab->isSearch() ? "Search — Leaflet" : "Leaflet");
    filter();
    if (!restore) return;
    if (restore->anchor >= 0)
        input.setSelection(restore->anchor, restore->cursor - restore->anchor);
    else if (restore->cursor >= 0)
        input.setCursorPosition(restore->cursor);
    if (restore->selectedPath.isEmpty()) return;
    // A refresh may have reordered or replaced the catalog while this tab was hidden.
    for (int i = 0; i < matches.size(); ++i) {
        if (books[matches[i]].path != restore->selectedPath) continue;
        selected = i;
        first = restore->first;
        librarySelectionMoved = true;
        arrange();
        break;
    }
}
void Window::choose(bool showOutline) {
    if (selected < 0 || selected >= matches.size()) return;
    auto idx = matches[selected];
    if (mode == Library)
        open(books[idx].path, {}, showOutline);
    else {
        int page = rows[idx].page;
        normal();
        jump(page);
    }
}
void Window::normal() {
    if (tab->path.isEmpty()) {
        list(Library);
        return;
    }
    mode = Reading;
    input.hide();
    input.clear();
    setFocus();
    setWindowTitle(QFileInfo(tab->path).completeBaseName() + " — Leaflet");
    arrange();
    render();
    update();
}

void Window::prompt(Mode target) {
    if (mode == Library) tab->library = libraryState();
    origin = mode;
    mode = target;
    input.clear();
    input.setEchoMode(target == Password ? QLineEdit::Password : QLineEdit::Normal);
    input.setPlaceholderText(target == Search ? "Search document" : "Password");
    input.show();
    input.setFocus();
    arrange();
    update();
}

void Window::accept() {
    if (picker()) {
        choose();
        return;
    }
    auto text = input.text();
    auto target = mode;
    if (origin == Library)
        list(Library, &tab->library);
    else
        normal();
    if (target == Search) search(text);

    if (target == Password) {
        open(pendingPath, text, pendingOutline);
        openNext();
    }
}
void Window::escape() {
    if (!dictionary.isHidden()) {
        closeDictionary();
        return;
    }
    if (mode == Library && !input.text().isEmpty()) {
        input.clear();
        return;
    }
    if (mode == Library && tab->isSearch()) return closeCurrentTab();
    if (mode == Password && tab->needsOpen() && tab->path == pendingPath) return closeCurrentTab();
    if (prompting() && origin == Library)
        list(Library, &tab->library);
    else if (prompting() && origin <= Marks)
        list(origin);
    else
        normal();
    openNext();
}
void Window::action(QString key) {
    if (opening) return;
    if (!dictionary.isHidden() && key == "Escape") {
        closeDictionary();
        return;
    }
    if (mode == Reading && !message.isEmpty()) {
        message.clear();
        toast.stop();
        update();
    }
    if (previewPage && key != "i" && key != "I") {
        int target = previewPage;
        resetHints();
        if (key == "Enter") jump(target);
        return;
    }
    if (!hints.isEmpty()) {
        hintPrefix += key;
        for (const auto &hint : std::as_const(hints)) {
            if (hint.code == hintPrefix) {
                follow(hint.link, previewMode);
                return;
            }
            if (hint.code.startsWith(hintPrefix)) {
                update();
                return;
            }
        }
        resetHints();
        return;
    }
    if (prefs.keys.contains(key)) key = prefs.keys.value(key);
    int old = tab->r.page;
    QByteArray output(16384, 0);
    auto data = key.toUtf8();
    auto n = leaf_key(&tab->r, reinterpret_cast<const uint8_t *>(data.constData()), data.size(),
                      reinterpret_cast<uint8_t *>(output.data()), output.size());
    if (n > uint64_t(output.size())) {
        notice("Command too long");
        return;
    }
    QString op = QString::fromUtf8(output.constData(), n);
    if (op == "pending") return;
    if (op == "quit")
        close();
    else if (op == "tabnew")
        newTab();
    else if (op == "tabclose")
        closeTab(tabBar.currentIndex());
    else if (op == "tabnext" || op == "tabprevious")
        cycleTabs(op == "tabnext" ? 1 : -1);
    else if (op.startsWith("tab "))
        switchTab(op.mid(4).toInt() - 1);
    else if (op == "library")
        list(Library);
    else if (op == "dark" || op == "set light" || op == "set dark") {
        const bool dark = op == "dark" ? !prefs.darkPages : op == "set dark";
        if (prefs.darkPages == dark) return;
        prefs.darkPages = dark;
        if (dark == prefs.effective.value("dark").toBool(true))
            history.remove("appearance/dark");
        else
            history.setValue("appearance/dark", dark);
        history.sync();
        if (!preview.isNull()) preview.invertPixels();
        if (mode == Library) notice(dark ? "Inverted page colors" : "Original page colors", 1400);
        render();
    } else if (op == "lights") {
        prefs.lights = !prefs.lights;
        lights();
        arrange();
    } else if (op == "reload" || op == "rescan") {
        load();
        render();
    } else if (op == "help")
        help();
    else if (op == "fullscreen")
        isFullScreen() ? showNormal() : showFullScreen();
    else if (op.startsWith("open "))
        open(op.mid(5));
    else if (op.startsWith("define "))
        define(op.mid(7));
    else if (op == "define" && key == "d" && dictionary.isHidden() && tab->r.pages &&
             tab->selection.text.trimmed().isEmpty()) {
        auto &r = tab->r;
        tab->spread = !tab->spread;
        std::swap(r.zoom, tab->otherZoom);
        std::swap(r.fit_width, tab->otherFitWidth);
        std::swap(r.x, tab->otherX);
        r.width = tab->spread ? width() / 2 : width();
        if (r.paper_h && tab->pages.contains(r.page)) {
            auto size = tab->pages.value(r.page).size;
            auto previousHeight = r.paper_h;
            leaf_layout(&r, size.width(), size.height());
            r.y = qRound64(double(r.y) * r.paper_h / previousHeight);
        }
        changed(old);
    } else if (op == "define") {
        if (dictionary.isHidden())
            define(tab->selection.text);
        else
            closeDictionary();
    } else if (op == "collapse")
        openLungCollapse(dictionary.isHidden() ? tab->selection.text : dictionary.word.text());
    else if (op == "config")
        QDesktopServices::openUrl(QUrl::fromLocalFile(configDir + "/leaflet/config.toml"));
    else if (op == "unknown")
        notice("Unknown command · ⌘K");
    else if (!tab->path.isEmpty()) {
        if (op == "jump" && old != tab->r.page) {
            tab->back << old;
            tab->forward.clear();
        }
        if (op == "jump" || op == "draw" || op == "scroll") {
            tab->scrolling = op == "scroll";
            changed(old);
        }
        if (op == "info")
            notice(QString("%1   %2 / %3   %4 %5%")
                       .arg(QFileInfo(tab->path).fileName())
                       .arg(tab->r.page)
                       .arg(tab->r.pages)
                       .arg(tab->r.fit_width ? "width" : "fit")
                       .arg(tab->r.zoom),
                   2000);
        if (op == "toc") list(Contents);
        if (op == "links" || op == "preview") beginHints(op == "preview");
        if (op == "next_chapter" || op == "previous_chapter") {
            int target = 0;
            for (const auto &chapter : std::as_const(tab->chapters)) {
                if (op == "next_chapter" && chapter.page > old && (!target || chapter.page < target))
                    target = chapter.page;
                if (op == "previous_chapter" && chapter.page < old && chapter.page > target)
                    target = chapter.page;
            }
            if (target)
                jump(target);
            else
                notice("No further chapter");
        }
        if (op == "marks") list(Marks);
        if (op == "search") prompt(Search);
        if (op == "next") focusHit(tab->hit + 1);
        if (op == "previous") focusHit(tab->hit - 1);
        if (op == "copy" && !tab->selection.text.isEmpty()) {
            QApplication::clipboard()->setText(tab->selection.text);
            notice("Copied");
        }
        if (op == "back" && !tab->back.isEmpty()) {
            tab->forward << old;
            jump(tab->back.takeLast(), false);
        }
        if (op == "forward" && !tab->forward.isEmpty()) {
            tab->back << old;
            jump(tab->forward.takeLast(), false);
        }
        if (op.startsWith("mark ") && op.size() == 6 && op.back().isLetterOrNumber()) {
            tab->marks[op.right(1)] = tab->r.page;
            save(tab);
            notice("Saved mark " + op.right(1));
        }
        if (op.startsWith("recall ")) {
            if (tab->marks.contains(op.mid(7)))
                jump(tab->marks[op.mid(7)]);
            else
                notice("Mark not set");
        }
        if (op == "picker") {
            ++tab->query;
            ++selectID;
            tab->selection = {};
            tab->searching = false;
            tab->pendingHit = false;
            tab->hits.clear();
            tab->hitRanges.clear();
            tab->hit = -1;
            message.clear();
            dragging = false;
            save(tab);
            list(Library);
        }
    }
    update();
}
