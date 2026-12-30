#include "window.h"
#include <cmath>

QRect Window::paper() const {
    const auto &r = tab->r;
    return {int(std::max<int64_t>(0, (r.width - r.paper_w) / 2) - r.x),
            viewport().top() + int(std::max<int64_t>(0, (r.height - r.paper_h) / 2) - r.y), int(r.paper_w),
            int(r.paper_h)};
}
QPointF Window::position(QPointF point) const {
    auto delta = point - paper().topLeft();
    auto size = tab->pages.value(tab->r.page).size;
    return {delta.x() * size.width() / qMax(1, paper().width()),
            delta.y() * size.height() / qMax(1, paper().height())};
}
static QString cacheKey(quint64 id, int page, const leaflet_Raster &a, bool dark) {
    return QString("%1/%2/%3/%4/%5/%6/%7/%8/%9")
        .arg(id)
        .arg(page)
        .arg(a.width)
        .arg(a.height)
        .arg(a.left)
        .arg(a.top)
        .arg(a.right)
        .arg(a.bottom)
        .arg(dark);
}
static QRect region(const leaflet_Raster &a) {
    return {int(a.left), int(a.top), int(a.right - a.left), int(a.bottom - a.top)};
}

// Called only on the renderer. A cold tab can still display its last raster
// immediately, opening its file again only when uncached data is requested.
Document *Window::engine(const TabPtr &source) {
    if (auto *cached = engines.object(source->id)) return cached;
    auto doc = Document::open(source->path, source->password);
    if (!doc->error.isEmpty()) {
        QMetaObject::invokeMethod(this, [this, source, error = doc->error] {
            if (source != tab) return;
            requested.clear();
            notice(error);
        });
        return nullptr;
    }
    engines.insert(source->id, doc.release());
    return engines.object(source->id);
}

void Window::render() {
    if (!tab->r.pages || libraryVisible()) return;
    leaf_viewport(&tab->r, width(), viewport().height());
    auto page = int(tab->r.page);
    if (!tab->pages.contains(page)) {
        auto token = "info" + QString::number(page);
        if (requested == token) return;
        requested = token;
        auto seq = ++renderID;
        renderer.start(
            [this, page, source = tab, seq] {
                if (seq != renderID) return;
                auto *document = engine(source);
                if (!document) return;
                auto meta = document->info(page);
                QMetaObject::invokeMethod(this, [this, page, seq, meta] {
                    if (seq != renderID) return;
                    tab->pages.insert(page, meta);
                    if (tab->r.page == page) {
                        if (tab->hit >= 0 && tab->hit < tab->hits.size() && tab->hits[tab->hit].page == page)
                            focusHit(tab->hit);
                        else
                            render();
                    }
                });
            },
            1);
        return;
    }
    auto size = tab->pages.value(page).size;
    if (!size.isValid() || size.isEmpty() || !std::isfinite(size.width() + size.height())) {
        notice("Invalid page dimensions");
        return;
    }
    leaf_layout(&tab->r, size.width(), size.height());
    auto ratio = devicePixelRatioF();
    auto a = leaf_raster(&tab->r, ratio);
    bool dark = prefs.darkPages;
    auto key = cacheKey(tab->id, page, a, dark);
    update();
    if (requested == key) return;
    requested = key;
    auto seq = ++renderID;
    auto showFrame = [this, page, a, dark](const QImage &image) {
        frame = image;
        framePage = page;
        frameDark = dark;
        frameSize = {int(a.width), int(a.height)};
        frameClip = region(a);
        update();
    };
    if (auto cached = images.object(key))
        showFrame(*cached);
    else {
        renderer.start(
            [this, source = tab, seq, page, a, key, dark, showFrame] {
                if (seq != renderID) return;
                auto *document = engine(source);
                if (!document) return;
                auto image = document->render(page, QSize(a.width, a.height), region(a), dark);
                auto error = document->error;
                QMetaObject::invokeMethod(this, [this, seq, image, key, error, showFrame] {
                    if (seq != renderID) return;
                    if (image.isNull()) {
                        notice(error.isEmpty() ? "Cannot render page" : error);
                        return;
                    }
                    showFrame(image);
                    images.insert(key, new QImage(image), int(image.sizeInBytes() / 1024) + 1);
                });
            },
            1);
    }
    // Prefetch one neighbor in the direction of travel, at its own aspect ratio.
    int next = page + tab->direction;
    if (next < 1 || next > tab->r.pages || tab->r.zoom > 150) return;
    auto state = tab->r;
    state.x = state.y = 0;
    if (tab->pages.contains(next)) {
        auto sz = tab->pages.value(next).size;
        if (sz.isEmpty()) return;
        leaf_layout(&state, sz.width(), sz.height());
        if (images.contains(cacheKey(tab->id, next, leaf_raster(&state, ratio), dark))) return;
    }
    renderer.start(
        [this, source = tab, seq, next, state, ratio, dark]() mutable {
            if (seq != renderID) return;
            auto *document = engine(source);
            if (!document) return;
            auto meta = document->info(next);
            if (meta.size.isEmpty() || !std::isfinite(meta.size.width() + meta.size.height())) return;
            leaf_layout(&state, meta.size.width(), meta.size.height());
            auto plan = leaf_raster(&state, ratio);
            if (seq != renderID || region(plan).size() != QSize(plan.width, plan.height)) return;
            auto image = document->render(next, QSize(plan.width, plan.height), region(plan), dark);
            auto key = cacheKey(source->id, next, plan, dark);
            QMetaObject::invokeMethod(this, [this, source, next, meta, image, key] {
                if (source != tab || image.isNull()) return;
                tab->pages.insert(next, meta);
                images.insert(key, new QImage(image), int(image.sizeInBytes() / 1024) + 1);
            });
        },
        -1);
}

void Window::changed(int old) {
    scheduleSessionSave();
    if (tab->r.page != old) {
        resetHints();
        tab->direction = tab->r.page > old ? 1 : -1;
        ++selectID;
        tab->selection = {};
        dragging = false;
    }
    render();
    update();
}
void Window::jump(int page, bool record) {
    int old = tab->r.page;
    tab->r.page = qBound(1, page, int(tab->r.pages));
    if (record && old != tab->r.page) {
        tab->back << old;
        tab->forward.clear();
    }
    tab->r.x = tab->r.y = 0;
    changed(old);
}

void Window::search(QString needle) {
    if (tab->path.isEmpty() || needle.isEmpty()) return;
    message.clear();
    auto id = ++tab->query;
    tab->searching = true;
    tab->hits.clear();
    tab->hitRanges.clear();
    tab->hit = -1;
    tab->pendingHit = false;
    finder.start([this, id, needle, owner = tab, start = int(tab->r.page)] {
        if (id != owner->query) return;
        auto source = Document::open(owner->path, owner->password);
        for (int i = 0; i < source->count && id == owner->query; i++) {
            int page = (start + i - 1) % source->count + 1;
            auto results = source->find(page, needle);
            if (results.isEmpty()) continue;
            QMetaObject::invokeMethod(this, [this, page, id, owner, results] {
                if (id != owner->query) return;
                if (owner->hits.isEmpty()) owner->pendingHit = true;
                const int first = int(owner->hits.size());
                owner->hitRanges.insert(page, {first, first + int(results.size())});
                for (auto box : results)
                    owner->hits.append({page, box});
                if (tab != owner) return;
                if (owner->pendingHit) focusHit(0);
                update();
            });
        }
        QMetaObject::invokeMethod(this, [this, id, owner, error = source->error] {
            if (id != owner->query) return;
            owner->searching = false;
            if (owner != tab) return;
            if (owner->hits.isEmpty()) notice(error.isEmpty() ? "No matches" : error);
            update();
        });
    });
}
void Window::focusHit(int n) {
    if (tab->hits.isEmpty()) return;
    tab->pendingHit = false;
    tab->hit = (n + tab->hits.size()) % tab->hits.size();
    auto h = tab->hits[tab->hit];
    jump(h.page);
    if (!tab->pages.contains(h.page)) return;
    auto size = tab->pages.value(h.page).size;
    if (size.isEmpty()) return;
    tab->r.y = qMax(0, int(h.box.center().y() * tab->r.paper_h / size.height() - tab->r.height / 2));
    tab->r.x = qMax(0, int(h.box.center().x() * tab->r.paper_w / size.width() - tab->r.width / 2));
    render();
}

void Window::select(QPointF point, bool word) {
    auto id = ++selectID;
    renderer.start(
        [this, id, source = tab, page = int(tab->r.page), from = anchor, point, word] {
            if (id != selectID) return;
            auto *document = engine(source);
            if (!document) return;
            auto result = document->select(page, from, point, word);
            QMetaObject::invokeMethod(this, [this, id, result] {
                if (id == selectID) {
                    tab->selection = result;
                    update();
                }
            });
        },
        2);
}
