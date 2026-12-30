#include "window.h"
#include <cmath>

void Window::resetHints() {
    ++previewID;
    preview = {};
    previewPage = 0;
    hints.clear();
    hintPrefix.clear();
    update();
}

void Window::beginHints(bool peek) {
    resetHints();
    previewMode = peek;
    auto meta = tab->pages.value(tab->r.page);
    auto visible = QRectF(position(viewport().topLeft()), position({double(width()), double(height())}));
    for (const auto &link : meta.links)
        if (visible.intersects(link.box) && (!peek || link.page > 0)) hints.append({{}, link});
    for (int i = 0; i < hints.size(); i++) {
        uint8_t bytes[8];
        auto length = leaf_hint(i, hints.size(), bytes, sizeof(bytes));
        hints[i].code = QString::fromLatin1(reinterpret_cast<char *>(bytes), length);
    }
    if (hints.isEmpty())
        notice(peek ? "No local links in view" : "No links in view");
    else
        message.clear();
    update();
}

void Window::follow(Link link, bool peek) {
    resetHints();
    if (!link.page) {
        if (!peek) QDesktopServices::openUrl(QUrl(link.url));
        return;
    }
    if (!peek) {
        jump(link.page);
        return;
    }
    previewPage = link.page;
    auto id = previewID.load();
    auto area = QSize(width() - 110, viewport().height() - 140) * devicePixelRatioF();
    renderer.start(
        [this, id, area, source = tab, page = link.page, dark = prefs.darkPages] {
            if (id != previewID) return;
            auto *document = engine(source);
            auto sz = document ? document->info(page).size : QSizeF();
            if (sz.isEmpty() || !std::isfinite(sz.width() + sz.height())) {
                QMetaObject::invokeMethod(this, [this, id] {
                    if (id == previewID) {
                        resetHints();
                        notice("Preview unavailable");
                    }
                });
                return;
            }
            auto target = sz.scaled(area, Qt::KeepAspectRatio).toSize();
            auto image = document->render(page, target, QRect({}, target), dark);
            QMetaObject::invokeMethod(this, [this, id, image, dark]() mutable {
                if (id != previewID) return;
                if (image.isNull()) {
                    resetHints();
                    notice("Preview unavailable");
                } else {
                    if (dark != prefs.darkPages) image.invertPixels();
                    preview = image;
                    update();
                }
            });
        },
        1);
}
