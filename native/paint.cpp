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
void Window::drawPicker(QPainter &p) {
    bool dark = prefs.dark;
    auto fg = palette().windowText().color();
    QColor muted(dark ? "#ffffff" : "#796d74"), accent(dark ? "#ffffff" : "#9a153b");
    QColor rule(dark ? "#444444" : "#e8e1df");
    const int x = pickerInset, w = width() - 2 * x;
    p.fillRect(rect(), palette().window());
    p.drawPixmap(QRect(x - 6, 29, 62, 62), logo);
    type(p, 29, fg, QFont::DemiBold);
    label(p, {x + 66, 30, w - 200, 58}, "Leaflet");
    type(p, 13, muted);
    label(p, {x + w - 220, 30, 220, 58},
          scanning  ? "Updating library…"
          : tagging ? "Reading tags…"
                    : QString("%1 PDFs").arg(books.size()),
          Qt::AlignRight);
    p.setPen(QPen(rule, 1));
    p.setBrush(palette().base());
    p.drawRoundedRect(QRectF(x, 103, w, 48), 11, 11);
    p.setPen(QPen(accent, 1.8, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(x + 23, 125), 6.5, 6.5);
    p.drawLine(x + 28, 130, x + 33, 135);
    type(p, 11, muted, QFont::DemiBold);
    label(p, {x + 12, 155, w - 130, 32},
          input.text().isEmpty() || prompting() ? "RECENTLY MODIFIED"
                                                : QString("%1 MATCHES").arg(matches.size()));
    if (!matches.isEmpty())
        label(p, {x + w - 120, 155, 108, 32}, QString("%1 / %2").arg(selected + 1).arg(matches.size()),
              Qt::AlignRight);
    for (int i = first; i < qMin(int(matches.size()), first + capacity()); i++) {
        int y = 188 + (i - first) * 56;
        bool active = i == selected;
        int index = matches[i];
        const auto &item = rows[index];
        if (active) {
            p.setBrush(dark ? QColor("#680d2a") : QColor("#f6e7eb"));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(x, y, w, 54), 9, 9);
        }
        auto &b = books[index];
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(active ? accent : muted, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath icon;
        icon.moveTo(x + 17, y + 16);
        icon.lineTo(x + 29, y + 16);
        icon.lineTo(x + 35, y + 22);
        icon.lineTo(x + 35, y + 38);
        icon.lineTo(x + 17, y + 38);
        icon.closeSubpath();
        icon.moveTo(x + 29, y + 16);
        icon.lineTo(x + 29, y + 22);
        icon.lineTo(x + 35, y + 22);
        icon.moveTo(x + 21, y + 28);
        icon.lineTo(x + 31, y + 28);
        icon.moveTo(x + 21, y + 32);
        icon.lineTo(x + 28, y + 32);
        p.drawPath(icon);
        type(p, 15, active ? accent : fg, QFont::DemiBold);
        const int badgeCount = bool(b.tags & Book::Paper) + bool(b.tags & Book::Typst);
        const int available = w - 175 - 56 * badgeCount;
        auto title = p.fontMetrics().elidedText(item.title, Qt::ElideRight, available);
        p.drawText(QRect(x + 50, y + 6, available, 22), Qt::AlignVCenter | Qt::AlignLeft, title);
        if (badgeCount) {
            int left = x + 60 + p.fontMetrics().horizontalAdvance(title);
            auto badge = [&](const QString &name, bool paper) {
                QRect box(left, y + 8, 49, 18);
                QColor edge = dark ? (paper ? "#cd4068" : "#555555") : (paper ? "#b21541" : "#b9adae");
                if (active && dark) edge = QColor(255, 255, 255, 125);
                p.setPen(QPen(edge, 1));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(box, 4, 4);
                type(p, 11, paper ? accent : fg, QFont::Medium);
                label(p, box, name, Qt::AlignHCenter);
                left += 56;
            };
            if (b.tags & Book::Paper) badge("Paper", true);
            if (b.tags & Book::Typst) badge("Typst", false);
        }
        type(p, 12, muted);
        QString parent = QFileInfo(b.path).absolutePath();
        if (parent.startsWith(QDir::homePath() + "/") || parent == QDir::homePath())
            parent.replace(0, QDir::homePath().size(), "~");
        label(p, {x + 50, y + 27, w - 175, 20}, parent, Qt::AlignLeft, Qt::ElideLeft);
        label(p, {x + w - 119, y, 101, 54},
              QLocale().formattedDataSize(b.bytes, 1, QLocale::DataSizeSIFormat), Qt::AlignRight);
    }
    if (matches.isEmpty()) {
        type(p, 16, muted);
        label(p, {x, 188, w, height() - 240},
              scanning                ? "Looking for PDFs…"
              : tagging && filterTags ? "Reading tags…"
              : !books.isEmpty()      ? "No matches"
                                      : "Drop a PDF here or add a folder in :config",
              Qt::AlignHCenter);
    }
    if (prompting()) return;
    p.setPen(rule);
    p.drawLine(x, height() - 51, x + w, height() - 51);
    type(p, 13, muted);
    auto status = opening ? "Opening " + QFileInfo(pendingPath).fileName() + "…" : message;
    if (status.isEmpty())
        status = w < 530 ? "↑ ↓ Move    ↵ Open    : Command    ? Help"
                         : "↑ ↓   Move       ↵   Open       :   Command       ?   Help";
    label(p, {x + 6, height() - 49, w - 12, 48}, status);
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
              mode == Contents && !chaptersReady ? "Loading chapters…"
              : !input.text().isEmpty()          ? "No matches"
              : mode == Contents                 ? "This PDF has no outline"
                                                 : "No saved marks");
    }
    for (int i = first; i < qMin(int(matches.size()), first + capacity()); ++i) {
        const auto &row = rows[matches[i]];
        const int y = navigatorHeader + (i - first) * navigatorRow;
        if (i == selected) {
            p.setPen(Qt::NoPen);
            p.setBrush(prefs.dark ? QColor("#680d2a") : QColor("#f6e7eb"));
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
    label(p, {box.x() + 15, box.y(), 18, box.height()},
          mode == Command  ? ":"
          : mode == Search ? "/"
          : mode == Define ? "D"
                           : "*");
}

void Window::drawPage(QPainter &p) {
    const bool dark = prefs.dark;
    p.fillRect(rect(), dark ? QColor("#000000") : QColor("#e8e6e5"));
    p.save();
    if (framePage == r.page && frameDark == dark && !frame.isNull()) {
        auto page = paper();
        p.fillRect(page, dark ? Qt::black : Qt::white);
        double sx = double(page.width()) / frameSize.width(), sy = double(page.height()) / frameSize.height();
        p.drawImage(QRectF(page.x() + frameClip.x() * sx, page.y() + frameClip.y() * sy,
                           frameClip.width() * sx, frameClip.height() * sy),
                    frame);
        auto sz = pages.value(r.page).size;
        p.translate(page.topLeft());
        p.scale(page.width() / sz.width(), page.height() / sz.height());
        auto range = hitRanges.value(r.page);
        for (int i = range.first; i < range.second; ++i)
            p.fillRect(hits[i].box, i == hit ? QColor(255, 133, 40, 155) : QColor(255, 218, 41, 100));
        for (auto box : selection.boxes)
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
    else
        drawPage(p);
    if (navigator()) drawNavigator(p);
    if (prompting()) drawPrompt(p);
}

void Window::drawHints(QPainter &p) {
    if (previewPage) {
        p.fillRect(rect(), QColor(16, 10, 14, 170));
        auto sz = preview.size() / devicePixelRatioF();
        QRect box(QPoint(), sz);
        box.moveCenter(rect().center());
        if (!preview.isNull()) {
            panel(p, box.adjusted(-8, -8, 8, 8), palette());
            p.drawImage(box, preview);
        }
    } else if (!hints.isEmpty()) {
        auto size = pages.value(r.page).size;
        for (auto &h : std::as_const(hints)) {
            if (!h.code.startsWith(hintPrefix)) continue;
            auto x = paper().x() + h.link.box.left() * r.paper_w / size.width();
            auto y = paper().y() + h.link.box.top() * r.paper_h / size.height();
            const int tagWidth = 10 + h.code.size() * 10;
            QRect tag(qBound(0, int(x), width() - tagWidth), qBound(0, int(y), height() - 20), tagWidth, 20);
            p.setBrush(QColor("#a5143c"));
            p.setPen(Qt::white);
            p.drawRoundedRect(tag, 4, 4);
            type(p, 14, Qt::white, QFont::Bold);
            label(p, tag, h.code, Qt::AlignHCenter);
        }
    }
}
