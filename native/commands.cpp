#include "window.h"
#include <cmath>

int Window::capacity() const {
    return qMax(1, (height() - 248) / 56);
}
void Window::filter() {
    auto q = input.text().simplified();
    QString root;
    if (mode == Library && q.startsWith('@')) {
        auto name = q.section(' ', 0, 0).mid(1).toCaseFolded();
        if (prefs.collections.contains(name)) {
            root = prefs.collections.value(name);
            if (!root.endsWith('/')) root += '/';
            q = q.section(' ', 1);
        }
    }
    matches = ranked(catalog, rows.size(), q);
    if (!root.isEmpty()) matches.removeIf([&](int i) { return !books[i].path.startsWith(root); });
    first = selected = 0;
    update();
}
void Window::list(Mode target) {
    mode = target;
    unsetCursor();
    rows.clear();
    if (target == Library)
        for (const auto &b : std::as_const(books))
            rows.append({b.name, 0});
    else if (target == Contents)
        rows = chapters;
    else
        for (auto i = marks.begin(); i != marks.end(); ++i)
            rows.append({"Mark " + i.key(), i.value()});
    catalog.clear();
    for (auto &item : std::as_const(rows)) {
        catalog += item.title.normalized(QString::NormalizationForm_C).toCaseFolded().toUtf8();
        catalog += '\0';
    }
    input.clear();
    input.setEchoMode(QLineEdit::Normal);
    input.setPlaceholderText(target == Library    ? "Find a PDF…"
                             : target == Contents ? "Find a chapter…"
                                                  : "Find a mark…");
    input.show();
    input.setFocus();
    setWindowTitle("Leaflet");
    arrange();
    filter();
}
void Window::choose() {
    if (selected < 0 || selected >= matches.size()) return;
    auto idx = matches[selected];
    if (mode == Library)
        open(books[idx].path);
    else {
        int page = rows[idx].page;
        normal();
        jump(page);
    }
}
void Window::normal() {
    if (path.isEmpty()) {
        list(Library);
        return;
    }
    mode = Reading;
    input.hide();
    input.clear();
    setFocus();
    setWindowTitle(QFileInfo(path).completeBaseName() + " — Leaflet");
    arrange();
    render();
    update();
}

void Window::prompt(Mode target) {
    origin = mode;
    mode = target;
    input.clear();
    input.setEchoMode(target == Password ? QLineEdit::Password : QLineEdit::Normal);
    input.setPlaceholderText(target == Search     ? "Search document"
                             : target == Define   ? "Look up a word"
                             : target == Password ? "Password"
                                                  : "Command");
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
    if (origin <= Marks)
        list(origin);
    else
        normal();
    if (target == Search) search(text);
    if (target == Command) action(":" + text);
    if (target == Define && !text.isEmpty()) define(text);
    if (target == Password) open(pendingPath, text);
}
void Window::escape() {
    if (picker() && !input.text().isEmpty()) {
        input.clear();
        return;
    }
    if (!picker() && mode != Reading && origin <= Marks)
        list(origin);
    else
        normal();
}
void Window::action(QString key) {
    if (opening) return;
    if (previewPage) {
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
    if (key == ":") {
        prompt(Command);
        return;
    }
    int old = r.page;
    QByteArray output(16384, 0);
    auto data = key.toUtf8();
    auto n = leaf_key(&r, reinterpret_cast<const uint8_t *>(data.constData()), data.size(),
                      reinterpret_cast<uint8_t *>(output.data()), output.size());
    if (n > uint64_t(output.size())) {
        notice("Command too long");
        return;
    }
    QString op = QString::fromUtf8(output.constData(), n);
    if (op == "pending") {
        pendingKeys += key;
        update();
        return;
    }
    pendingKeys.clear();
    if (op == "quit")
        close();
    else if (op == "library")
        list(Library);
    else if (op == "dark" || op == "set light" || op == "set dark") {
        prefs.dark = op == "dark" ? !prefs.dark : op == "set dark";
        theme();
        render();
    } else if (op == "lights") {
        prefs.lights = !prefs.lights;
        lights();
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
    else if (op == "define")
        define(selection.text);
    else if (op == "config")
        QDesktopServices::openUrl(QUrl::fromLocalFile(configDir + "/leaflet/config.toml"));
    else if (op == "unknown")
        notice("Unknown command · :help");
    else if (!path.isEmpty()) {
        if (op == "jump" && old != r.page) {
            back << old;
            forward.clear();
        }
        if (op == "jump" || op == "draw") changed(old);
        if (op == "toc") list(Contents);
        if (op == "links" || op == "preview") beginHints(op == "preview");
        if (op == "next_chapter" || op == "previous_chapter") {
            int target = 0;
            for (const auto &chapter : std::as_const(chapters)) {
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
        if (op == "next") focusHit(hit + 1);
        if (op == "previous") focusHit(hit - 1);
        if (op == "copy" && !selection.text.isEmpty()) {
            QApplication::clipboard()->setText(selection.text);
            notice("Copied");
        }
        if (op == "back" && !back.isEmpty()) {
            forward << old;
            jump(back.takeLast(), false);
        }
        if (op == "forward" && !forward.isEmpty()) {
            back << old;
            jump(forward.takeLast(), false);
        }
        if (op.startsWith("mark ") && op.size() == 6 && op.back().isLetterOrNumber()) {
            marks[op.right(1)] = r.page;
            save();
            notice("Saved mark " + op.right(1));
        }
        if (op.startsWith("recall ")) {
            if (marks.contains(op.mid(7)))
                jump(marks[op.mid(7)]);
            else
                notice("Mark not set");
        }
        if (op == "picker") {
            ++query;
            ++selectID;
            selection = {};
            searching = false;
            hits.clear();
            hitRanges.clear();
            hit = -1;
            message.clear();
            dragging = false;
            save();
            list(Library);
        }
    }
    update();
}
