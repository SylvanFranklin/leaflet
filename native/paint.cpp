#include "window.h"
#include <cmath>

static void type(QPainter &p, int px, QColor color, QFont::Weight weight = QFont::Normal) {
    auto font = readerFont();
    font.setPixelSize(px);
    font.setWeight(weight);
    p.setFont(font);
    p.setPen(color);
}
static void label(QPainter &p, QRect r, QString text, Qt::Alignment side = Qt::AlignLeft,
                  Qt::TextElideMode cut = Qt::ElideRight) {
    p.drawText(r, side | Qt::AlignVCenter, p.fontMetrics().elidedText(text, cut, r.width()));
}
static QString parentFolder(const QString &path) {
    QString parent = QFileInfo(path).absolutePath();
    if (parent.startsWith(QDir::homePath() + "/") || parent == QDir::homePath())
        parent.replace(0, QDir::homePath().size(), "~");
    return parent;
}

void Window::drawPicker(QPainter &p) {
    const auto fg = palette().windowText().color();
    const QColor rule("#414141"), muted("#c4c4c4");
    const int x = pickerInset, w = width() - 2 * x;
    p.fillRect(rect(), palette().window());
    if (!showBar()) {
        int brand = x;
#ifdef Q_OS_MACOS
        if (prefs.lights) brand += 74;
#endif
        p.drawPixmap(QRect(brand - 3, 7, 36, 36), logo);
        type(p, 20, fg, QFont::DemiBold);
        label(p, {brand + 40, 0, 140, pickerSearch}, "Leaflet");
        type(p, 12, fg);
        label(p, {x + w - 220, 0, 214, pickerSearch},
              scanning            ? "Updating library…"
              : tagging           ? "Reading tags…"
              : books.size() == 1 ? "1 document"
                                  : QString("%1 documents").arg(books.size()),
              Qt::AlignRight);
    }
    p.setPen(QPen(rule, 1));
    p.setBrush(palette().base());
    p.drawRoundedRect(QRectF(x, pickerSearch, w, pickerSearchHeight), 8, 8);
    p.setPen(QPen(fg, 1.6, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    const int center = pickerSearch + pickerSearchHeight / 2;
    p.drawEllipse(QPointF(x + 17, center - 2), 5.5, 5.5);
    p.drawLine(x + 21, center + 2, x + 26, center + 7);
    type(p, 11, fg, QFont::DemiBold);
    label(p, {x + 10, pickerTop - 28, w - 130, 28},
          input.text().isEmpty() || prompting() ? "RECENTLY MODIFIED"
          : matches.size() == 1                 ? "1 MATCH"
                                                : QString("%1 MATCHES").arg(matches.size()));
    if (!matches.isEmpty())
        label(p, {x + w - 122, pickerTop - 28, 112, 28},
              QString("%1 / %2").arg(selected + 1).arg(matches.size()), Qt::AlignRight);

    // One line per document. Give up the size and folder columns before truncating names.
    const int sizeWidth = w >= 620 ? 94 : 0;
    const int pagesWidth = 88;
    const int folderWidth = w >= 760 ? qMin(460, w / 4) : 0;
    const int right = x + w - 10;
    const int pagesRight = right - sizeWidth;
    const int folderRight = pagesRight - pagesWidth;
    const int left = x + 10;
    type(p, 11, fg, QFont::Medium);
    const auto small = p.fontMetrics();
    for (int i = first; i < qMin(int(matches.size()), first + capacity()); ++i) {
        const int y = pickerTop + (i - first) * pickerRow;
        const bool active = i == selected;
        const auto &book = books[matches[i]];
        if (active) {
            p.setBrush(QColor("#680d2a"));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(x, y + 1, w, pickerRow - 2), 6, 6);
        }
        QStringList badges;
        if (book.details.tags & Book::DjVu) badges << "DjVu";
        if (book.details.tags & Book::Paper) badges << "Paper";
        if (book.details.tags & Book::Typst) badges << "Typst";
        if (book.details.tags & Book::Outline) badges << QString("Outline %1").arg(book.details.chapters);
        if (book.details.tags & Book::Locked) badges << "Locked";
        int span = 0;
        for (const auto &name : std::as_const(badges))
            span += small.horizontalAdvance(name) + 18;
        const int available = folderRight - left - folderWidth - span - 10;
        type(p, 14, fg, active ? QFont::DemiBold : QFont::Medium);
        const auto title = p.fontMetrics().elidedText(book.name, Qt::ElideMiddle, available);
        p.drawText(QRect(left, y, available, pickerRow), Qt::AlignVCenter | Qt::AlignLeft, title);
        int badgeX = left + p.fontMetrics().horizontalAdvance(title) + 9;
        for (const auto &name : std::as_const(badges)) {
            const QRect box(badgeX, y + (pickerRow - 18) / 2, small.horizontalAdvance(name) + 12, 18);
            const QColor edge = active            ? QColor(255, 255, 255, 130)
                                : name == "Paper" ? QColor("#cd4068")
                                                  : QColor("#606060");
            p.setPen(QPen(edge, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(box, 4, 4);
            type(p, 11, fg, QFont::Medium);
            label(p, box, name, Qt::AlignHCenter);
            badgeX += box.width() + 6;
        }
        type(p, 12, active ? fg : muted);
        if (folderWidth)
            label(p, {folderRight - folderWidth + 6, y, folderWidth - 6, pickerRow}, parentFolder(book.path),
                  Qt::AlignRight, Qt::ElideLeft);
        if (sizeWidth)
            label(p, {pagesRight + 4, y, sizeWidth - 4, pickerRow},
                  QLocale().formattedDataSize(book.bytes, 1, QLocale::DataSizeSIFormat), Qt::AlignRight);
        const int pages = book.details.pages;
        if (pages > 0) {
            type(p, 12, fg);
            label(p, {folderRight + 6, y, pagesWidth - 6, pickerRow},
                  pages == 1 ? "1 page" : QString("%1 pages").arg(pages), Qt::AlignRight);
        }
    }
    if (matches.isEmpty()) {
        type(p, 15, fg);
        label(p, {x, pickerTop, w, height() - pickerTop - pickerFooter},
              scanning                ? "Looking for documents…"
              : tagging && filterTags ? "Reading tags…"
              : !books.isEmpty()      ? "No matches"
                                      : "Drop a PDF or DjVu file here",
              Qt::AlignHCenter);
    }
    if (prompting()) return;
    const int foot = height() - pickerFooter;
    p.setPen(rule);
    p.drawLine(x, foot, x + w, foot);
    type(p, 12, fg);
    auto status = opening ? "Opening " + QFileInfo(pendingPath).fileName() + "…" : message;
    if (status.isEmpty()) {
        const bool outline = selected < matches.size() && books[matches[selected]].details.chapters;
        status = outline ? "↵ Open    Ctrl+T Chapters    ? Help" : "↵ Open    ? Help";
        if (folderWidth)
            status = "↑ ↓ Move    " + status + "    " +
                     QKeySequence("Ctrl+K").toString(QKeySequence::NativeText) + " Commands";
        else if (selected < matches.size()) {
            int start = x + p.fontMetrics().horizontalAdvance(status) + 22;
            label(p, {start, foot, right - start, pickerFooter}, parentFolder(books[matches[selected]].path),
                  Qt::AlignRight, Qt::ElideLeft);
        }
    }
    label(p, {x + 6, foot, w - 12, pickerFooter}, status);
}

static void panel(QPainter &p, QRect box, const QPalette &palette) {
    p.save();
    p.setPen(Qt::NoPen);
    for (int i = 12; i > 0; i -= 2) {
        p.setBrush(QColor(0, 0, 0, 5 + (12 - i) * 2));
        p.drawRoundedRect(box.adjusted(-i, -i + 4, i, i + 4), 12 + i, 12 + i);
    }
    auto border = palette.windowText().color();
    border.setAlpha(85);
    p.setPen(QPen(border, 1));
    p.setBrush(palette.window());
    p.drawRoundedRect(box, 12, 12);
    p.restore();
}

void Window::drawNavigator(QPainter &p) {
    const QRect box = navigatorBox();
    const auto fg = palette().windowText().color();
    panel(p, box, palette());
    p.save();
    p.translate(box.topLeft());
    const int w = box.width();
    p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap));
    for (int y : {18, 24, 30}) {
        p.drawPoint(18, y);
        p.drawLine(23, y, 33, y);
    }
    auto divider = fg;
    divider.setAlpha(56);
    p.setPen(divider);
    p.drawLine(1, navigatorHeader - 5, w - 1, navigatorHeader - 5);
    if (matches.isEmpty()) {
        type(p, 14, fg);
        label(p, {18, navigatorHeader, w - 36, navigatorRow},
              mode == Contents && !tab->chaptersReady ? "Loading chapters…"
              : !input.text().isEmpty()               ? "No matches"
              : mode == Contents                      ? "This document has no outline"
                                                      : "No saved marks");
    }
    for (int i = first; i < qMin(int(matches.size()), first + capacity()); ++i) {
        const auto &row = rows[matches[i]];
        const int y = navigatorHeader + (i - first) * navigatorRow;
        if (i == selected) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#680d2a"));
            p.drawRoundedRect(navigatorInset, y, w - 2 * navigatorInset, navigatorRow, 6, 6);
        }
        const int x = 18 + qMin(row.depth, 5) * 15;
        type(p, 14, fg, row.depth == 0 ? QFont::DemiBold : QFont::Normal);
        label(p, {x, y, w - x - 94, navigatorRow}, row.title);
        type(p, 13, fg);
        label(p, {w - 88, y, 68, navigatorRow}, QString::number(row.page), Qt::AlignRight);
    }
    p.restore();
}

void Window::drawPrompt(QPainter &p) {
    const auto box = promptBox();
    if (!libraryVisible()) panel(p, box, palette());
    type(p, 15, palette().windowText().color(), QFont::DemiBold);
    label(p, {box.x() + 15, box.y(), 18, box.height()}, mode == Search ? "/" : "*");
}

void DictionaryPanel::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    panel(p, box, palette());
    auto fg = palette().windowText().color();
    type(p, 15, fg, QFont::DemiBold);
    label(p, {box.x() + 17, box.y(), 32, 48}, "Aa");
    if (!result.isHidden()) {
        fg.setAlpha(56);
        p.setPen(fg);
        p.drawLine(box.left() + 1, box.y() + 47, box.right(), box.y() + 47);
    }
}

void Window::drawPage(QPainter &p) {
    const bool dark = prefs.darkPages;
    p.save();
    if (framePage == tab->r.page && frameDark == dark && !frame.isNull()) {
        auto page = paper();
        p.fillRect(page, dark ? Qt::black : Qt::white);
        double sx = double(page.width()) / frameSize.width(), sy = double(page.height()) / frameSize.height();
        p.drawImage(QRectF(page.x() + frameClip.x() * sx, page.y() + frameClip.y() * sy,
                           frameClip.width() * sx, frameClip.height() * sy),
                    frame);
        auto sz = tab->pages.value(tab->r.page).size;
        p.translate(page.topLeft());
        p.scale(page.width() / sz.width(), page.height() / sz.height());
        auto range = tab->hitRanges.value(tab->r.page);
        for (int i = range.first; i < range.second; ++i)
            p.fillRect(tab->hits[i].box,
                       i == tab->hit ? QColor(255, 133, 40, 155) : QColor(255, 218, 41, 100));
        for (auto box : tab->selection.boxes)
            p.fillRect(box, QColor(76, 160, 246, 110));
    }
    p.restore();
    if (mode != Reading) return;
    drawHints(p);
    if (!message.isEmpty() && hints.isEmpty() && !previewPage) {
        type(p, 13, palette().windowText().color());
        const int w = qMin(width() - 48, p.fontMetrics().horizontalAdvance(message) + 32);
        const QRect box((width() - w) / 2, height() - 56, w, 36);
        panel(p, box, palette());
        label(p, box.adjusted(16, 0, -16, 0), message, Qt::AlignHCenter, Qt::ElideMiddle);
    }
}

void Window::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (libraryVisible())
        drawPicker(p);
    else {
        p.fillRect(rect(), palette().window());
        p.setClipRect(viewport());
        drawPage(p);
    }
    if (navigator()) drawNavigator(p);
    if (prompting()) drawPrompt(p);
}

void Window::drawHints(QPainter &p) {
    if (previewPage) {
        p.fillRect(rect(), QColor(16, 10, 14, 170));
        auto sz = preview.size() / devicePixelRatioF();
        QRect box(QPoint(), sz);
        box.moveCenter(viewport().center());
        if (!preview.isNull()) {
            panel(p, box.adjusted(-8, -8, 8, 8), palette());
            p.drawImage(box, preview);
        }
    } else if (!hints.isEmpty()) {
        auto size = tab->pages.value(tab->r.page).size;
        for (auto &h : std::as_const(hints)) {
            if (!h.code.startsWith(hintPrefix)) continue;
            auto x = paper().x() + h.link.box.left() * tab->r.paper_w / size.width();
            auto y = paper().y() + h.link.box.top() * tab->r.paper_h / size.height();
            const int tagWidth = 10 + h.code.size() * 10;
            QRect tag(qBound(0, int(x), width() - tagWidth), qBound(viewport().top(), int(y), height() - 20),
                      tagWidth, 20);
            p.setBrush(QColor("#a5143c"));
            p.setPen(Qt::white);
            p.drawRoundedRect(tag, 4, 4);
            type(p, 14, Qt::white, QFont::Bold);
            label(p, tag, h.code, Qt::AlignHCenter);
        }
    }
}
