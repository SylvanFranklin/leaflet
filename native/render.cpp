#include "window.h"
#include <cmath>

QRect Window::paper() const {
    return {int(std::max<int64_t>(0, (r.width - r.paper_w) / 2) - r.x),
            int(std::max<int64_t>(0, (r.height - r.paper_h) / 2) - r.y), int(r.paper_w), int(r.paper_h)};
}
QPointF Window::position(QPointF point) const {
    auto delta = point - paper().topLeft();
    auto size = pages.value(r.page).size;
    return {delta.x() * size.width() / qMax(1, paper().width()),
            delta.y() * size.height() / qMax(1, paper().height())};
}
static QString cacheKey(int page, const leaflet_Raster &a, bool dark) {
    return QString("%1/%2/%3/%4/%5/%6/%7/%8")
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

void Window::render() {
    if (path.isEmpty() || opening || libraryVisible()) return;
    leaf_viewport(&r, width(), height());
    auto page = int(r.page);
    auto id = generation.load();
    if (!pages.contains(page)) {
        auto token = "info" + QString::number(page);
        if (requested == token) return;
        requested = token;
        auto seq = ++renderID;
        renderer.start(
            [this, page, id, seq] {
                if (id != generation || seq != renderID) return;
                auto meta = document->info(page);
                QMetaObject::invokeMethod(this, [this, page, id, meta] {
                    if (id != generation) return;
                    pages.insert(page, meta);
                    if (r.page == page) {
                        if (hit >= 0 && hit < hits.size() && hits[hit].page == page)
                            focusHit(hit);
                        else
                            render();
                    }
                });
            },
            1);
        return;
    }
    auto size = pages.value(page).size;
    if (!size.isValid() || size.isEmpty() || !std::isfinite(size.width() + size.height())) {
        notice("Invalid page dimensions");
        return;
    }
    leaf_layout(&r, size.width(), size.height());
    auto ratio = devicePixelRatioF();
    auto a = leaf_raster(&r, ratio);
    bool dark = prefs.darkPages;
    auto key = cacheKey(page, a, dark);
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
            [this, id, seq, page, a, key, dark, showFrame] {
                if (id != generation || seq != renderID) return;
                auto image = document->render(page, QSize(a.width, a.height), region(a), dark);
                auto error = document->error;
                QMetaObject::invokeMethod(this, [this, id, seq, image, key, error, showFrame] {
                    if (id != generation || seq != renderID) return;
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
    int next = page + direction;
    if (next < 1 || next > r.pages || r.zoom > 150) return;
    auto state = r;
    state.x = state.y = 0;
    if (pages.contains(next)) {
        auto sz = pages.value(next).size;
        if (sz.isEmpty()) return;
        leaf_layout(&state, sz.width(), sz.height());
        if (images.contains(cacheKey(next, leaf_raster(&state, ratio), dark))) return;
    }
    renderer.start(
        [this, id, seq, next, state, ratio, dark]() mutable {
            if (id != generation || seq != renderID) return;
            auto meta = document->info(next);
            if (meta.size.isEmpty() || !std::isfinite(meta.size.width() + meta.size.height())) return;
            leaf_layout(&state, meta.size.width(), meta.size.height());
            auto plan = leaf_raster(&state, ratio);
            if (seq != renderID || region(plan).size() != QSize(plan.width, plan.height)) return;
            auto image = document->render(next, QSize(plan.width, plan.height), region(plan), dark);
            auto key = cacheKey(next, plan, dark);
            QMetaObject::invokeMethod(this, [this, id, next, meta, image, key] {
                if (id != generation || image.isNull()) return;
                pages.insert(next, meta);
                images.insert(key, new QImage(image), int(image.sizeInBytes() / 1024) + 1);
            });
        },
        -1);
}

void Window::changed(int old) {
    if (r.page != old) {
        resetHints();
        direction = r.page > old ? 1 : -1;
        ++selectID;
        selection = {};
        dragging = false;
    }
    render();
    update();
}
void Window::jump(int page, bool record) {
    int old = r.page;
    r.page = qBound(1, page, int(r.pages));
    if (record && old != r.page) {
        back << old;
        forward.clear();
    }
    r.x = r.y = 0;
    changed(old);
}

void Window::search(QString needle) {
    if (path.isEmpty() || needle.isEmpty()) return;
    message.clear();
    auto id = ++query;
    searching = true;
    hits.clear();
    hitRanges.clear();
    hit = -1;
    finder.clear();
    finder.start([this, id, needle, file = path, secret = password, start = int(r.page)] {
        auto source = Document::open(file, secret);
        for (int i = 0; i < source->count && id == query; i++) {
            int page = (start + i - 1) % source->count + 1;
            auto results = source->find(page, needle);
            if (results.isEmpty()) continue;
            QMetaObject::invokeMethod(this, [this, page, id, results] {
                if (id != query) return;
                bool firstHit = hits.isEmpty();
                hitRanges.insert(page, {int(hits.size()), int(hits.size() + results.size())});
                for (auto box : results)
                    hits.append({page, box});
                if (firstHit) focusHit(0);
                update();
            });
        }
        QMetaObject::invokeMethod(this, [this, id, error = source->error] {
            if (id != query) return;
            searching = false;
            if (hits.isEmpty()) notice(error.isEmpty() ? "No matches" : error);
            update();
        });
    });
}
void Window::focusHit(int n) {
    if (hits.isEmpty()) return;
    hit = (n + hits.size()) % hits.size();
    auto h = hits[hit];
    jump(h.page);
    if (!pages.contains(h.page)) return;
    auto size = pages.value(h.page).size;
    if (size.isEmpty()) return;
    r.y = qMax(0, int(h.box.center().y() * r.paper_h / size.height() - r.height / 2));
    r.x = qMax(0, int(h.box.center().x() * r.paper_w / size.width() - r.width / 2));
    render();
}

void Window::select(QPointF point, bool word) {
    auto id = ++selectID;
    renderer.start(
        [this, id, page = int(r.page), from = anchor, point, word] {
            if (id != selectID) return;
            auto result = document->select(page, from, point, word);
            QMetaObject::invokeMethod(this, [this, id, result] {
                if (id == selectID) {
                    selection = result;
                    update();
                }
            });
        },
        2);
}
