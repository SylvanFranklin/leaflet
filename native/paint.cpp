#include "window.h"
#include <cmath>

static void type(QPainter &p, int px, QColor color, QFont::Weight weight = QFont::Normal, bool mono = false) {
    auto font = mono ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QApplication::font();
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
    QColor muted(dark ? "#aba2a9" : "#796d74"), accent(dark ? "#ff87a4" : "#9a153b");
    QColor rule(dark ? "#3e383c" : "#e8e1df");
    int x = qMax(28, (width() - 780) / 2), w = width() - 2 * x;
    p.fillRect(rect(), palette().window());
    p.drawPixmap(QRect(x - 6, 29, 62, 62), logo);
    type(p, 29, fg, QFont::DemiBold);
    label(p, {x + 66, 30, w - 200, 58},
          mode == Library    ? "Leaflet"
          : mode == Contents ? "Contents"
                             : "Marks");
    type(p, 13, muted);
    label(p, {x + w - 220, 30, 220, 58},
          mode == Library && scanning ? "Updating library…"
          : mode == Library           ? QString("%1 PDFs").arg(books.size())
                                      : QFileInfo(path).completeBaseName(),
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
          input.text().isEmpty() ? (mode == Library    ? "RECENTLY MODIFIED"
                                    : mode == Contents ? "CHAPTERS"
                                                       : "SAVED MARKS")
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
            p.setBrush(dark ? QColor("#48242f") : QColor("#f6e7eb"));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(x, y, w, 54), 9, 9);
        }
        if (mode == Library) {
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
            label(p, {x + 50, y + 6, w - 175, 22}, item.title);
            type(p, 12, muted);
            QString parent = QFileInfo(b.path).absolutePath();
            if (parent.startsWith(QDir::homePath() + "/") || parent == QDir::homePath())
                parent.replace(0, QDir::homePath().size(), "~");
            label(p, {x + 50, y + 27, w - 175, 20}, parent, Qt::AlignLeft, Qt::ElideLeft);
            label(p, {x + w - 119, y, 101, 54},
                  QLocale().formattedDataSize(b.bytes, 1, QLocale::DataSizeSIFormat), Qt::AlignRight);
        } else {
            type(p, 15, active ? accent : fg, QFont::Medium);
            label(p, {x + 16, y, w - 120, 54}, item.title);
            type(p, 13, muted);
            label(p, {x + w - 100, y, 84, 54}, QString("p. %1").arg(item.page), Qt::AlignRight);
        }
    }
    if (matches.isEmpty()) {
        type(p, 16, muted);
        label(p, {x, 188, w, height() - 240},
              !input.text().isEmpty() ? "No matches"
              : mode == Library
                  ? (scanning ? "Looking for PDFs…" : "Drop a PDF here or add a folder in :config")
              : mode == Contents ? "This document has no outline"
                                 : "Press m followed by a letter to save a page",
              Qt::AlignHCenter);
    }
    p.setPen(rule);
    p.drawLine(x, height() - 51, x + w, height() - 51);
    type(p, 13, muted);
    auto status = opening ? "Opening " + QFileInfo(pendingPath).fileName() + "…" : message;
    if (status.isEmpty()) status = "↑ ↓   Move       ↵   Open       :   Command       ?   Help";
    label(p, {x + 6, height() - 49, w - 12, 48}, status);
}

void Window::drawPage(QPainter &p) {
    bool dark = prefs.dark;
    auto fg = palette().windowText().color();
    p.fillRect(rect(), dark ? QColor("#151416") : QColor("#e8e6e5"));
    p.save();
    p.setClipRect(0, 0, width(), height() - 32);
    if (framePage == r.page && frameDark == dark && !frame.isNull()) {
        auto page = paper();
        p.fillRect(page.translated(0, 2), QColor(0, 0, 0, 24));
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
    } else {
        type(p, 16, fg);
        label(p, rect(), QString("Page %1").arg(r.page), Qt::AlignHCenter);
    }
    p.restore();
    drawHints(p);
    int y = height() - 32;
    p.fillRect(0, y, width(), 32, palette().window());
    type(p, 13, fg, QFont::Normal, true);
    if (mode != Reading) {
        label(p, {12, y, 22, 32}, mode == Command ? ":" : mode == Search ? "/" : mode == Define ? "D" : "*");
        return;
    }
    auto status = opening ? "Opening…" : message;
    if (!hints.isEmpty()) status = previewMode ? "Preview link · type a label" : "Follow link · type a label";
    if (status.isEmpty()) status = pendingKeys;
    if (status.isEmpty() && (!hits.isEmpty() || searching))
        status = QString("%1/%2 %3").arg(hit + 1).arg(hits.size()).arg(searching ? "searching…" : "matches");
    if (status.isEmpty()) status = QFileInfo(path).completeBaseName();
    label(p, {14, y, width() - 258, 32}, status);
    label(p, {width() - 240, y, 226, 32},
          QString("%1 %2%   %3 / %4").arg(r.fit_width ? "width" : "fit").arg(r.zoom).arg(r.page).arg(r.pages),
          Qt::AlignRight);
    if (r.pages > 0) p.fillRect(0, y, width() * r.page / r.pages, 2, QColor("#b21541"));
}
void Window::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (picker())
        drawPicker(p);
    else if (origin <= Marks && mode != Reading) {
        auto current = mode;
        mode = origin;
        drawPicker(p);
        mode = current;
        p.fillRect(0, height() - 50, width(), 50, palette().window());
        type(p, 14, palette().windowText().color(), QFont::Medium, true);
        label(p, {12, height() - 32, 22, 32}, mode == Command ? ":" : mode == Password ? "*" : "D");
    } else
        drawPage(p);
}

void Window::drawHints(QPainter &p) {
    if (previewPage) {
        p.fillRect(rect(), QColor(16, 10, 14, 170));
        auto sz = preview.size() / devicePixelRatioF();
        QRect box(QPoint(), sz);
        box.moveCenter(QPoint(width() / 2, height() / 2 - 24));
        p.setBrush(palette().window());
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(box.adjusted(-12, -12, 12, 44), 10, 10);
        p.drawImage(box, preview);
        type(p, 13, palette().windowText().color(), QFont::Medium);
        label(p, {0, box.bottom() + 4, width(), 38},
              QString("Page %1     ↵   Jump     Esc   Dismiss").arg(previewPage), Qt::AlignHCenter);
    } else if (!hints.isEmpty()) {
        auto size = pages.value(r.page).size;
        for (auto &h : std::as_const(hints)) {
            if (!h.code.startsWith(hintPrefix)) continue;
            auto x = paper().x() + h.link.box.left() * r.paper_w / size.width();
            auto y = paper().y() + h.link.box.top() * r.paper_h / size.height();
            QRect tag(qBound(0, int(x), width() - 36), qBound(0, int(y), height() - 55),
                      10 + h.code.size() * 10, 20);
            p.setBrush(QColor("#a5143c"));
            p.setPen(Qt::white);
            p.drawRoundedRect(tag, 4, 4);
            type(p, 14, Qt::white, QFont::Bold, true);
            label(p, tag, h.code, Qt::AlignHCenter);
        }
    }
}
