#include "window.h"
#include <cmath>

QRect Window::paper() const {
    return tiles.value(tab->r.page).rect;
}
int Window::pageAt(QPoint point) const {
    for (auto [page, tile] : tiles.asKeyValueRange())
        if (tile.column.contains(point) && tile.rect.contains(point) && !tile.image.isNull()) return page;
    return 0;
}
bool Window::activatePage(QPoint point) {
    int page = pageAt(point);
    if (!page) return false;
    if (page != tab->r.page) {
        int old = tab->r.page;
        tab->r.page = page;
        tab->r.y = viewport().top() - tiles.value(page).rect.top();
        changed(old);
    }
    return true;
}
QPointF Window::position(QPointF point, int page) const {
    if (!page) page = tab->r.page;
    auto rect = tiles.value(page).rect;
    auto delta = point - rect.topLeft();
    auto size = tab->pages.value(page).size;
    return {delta.x() * size.width() / qMax(1, rect.width()),
            delta.y() * size.height() / qMax(1, rect.height())};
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

bool Window::ensurePage(int page) {
    if (tab->pages.contains(page)) {
        auto size = tab->pages.value(page).size;
        return !size.isEmpty() && std::isfinite(size.width() + size.height());
    }
    if (loading.contains(page)) return false;
    loading.insert(page);
    renderer.start(
        [this, page, source = tab, seq = renderID.load()] {
            if (seq != renderID) return;
            auto *document = engine(source);
            auto meta = document ? document->info(page) : PageInfo{};
            QMetaObject::invokeMethod(this, [this, page, seq, meta] {
                if (seq != renderID) return;
                loading.remove(page);
                tab->pages.insert(page, meta);
                if (!ensurePage(page)) {
                    notice("Invalid page dimensions");
                    return;
                }
                if (tab->r.page == page && !tab->scrolling && tab->hit >= 0 && tab->hit < tab->hits.size() &&
                    tab->hits[tab->hit].page == page)
                    focusHit(tab->hit);
                else
                    render();
            });
        },
        2);
    return false;
}

void Window::render() {
    auto &r = tab->r;
    if (!r.pages || libraryVisible()) return;
    const int gap = tab->spread ? spreadGap : 12;
    int columns = tab->spread ? 2 : 1;
    leaf_viewport(&r, columnWidth(), viewport().height());
    int first = int(r.page) - (int(r.page) - 1) % columns;
    // Both columns share a baseline for scrolling, even on mixed-size documents.
    auto rowHeight = [&](int start) {
        int height = 0;
        for (int n = start; n < start + columns && n <= r.pages; ++n) {
            if (!ensurePage(n)) return 0;
            auto size = tab->pages.value(n).size;
            auto state = r;
            leaf_layout(&state, size.width(), size.height());
            height = qMax(height, int(state.paper_h));
        }
        return height;
    };
    int h = rowHeight(first);
    if (!h) return;
    if (tab->scrolling) {
        // Carry the remaining pixels across as many rows as the gesture crossed.
        // Missing sizes resume here when the renderer supplies the metadata.
        auto offset = r.y;
        while (offset >= h + gap && first + columns <= r.pages) {
            int next = rowHeight(first + columns);
            if (!next) return;
            offset -= h + gap;
            first += columns;
            h = next;
        }
        while (offset < 0 && first > 1) {
            int prev = rowHeight(first - columns);
            if (!prev) return;
            offset += prev + gap;
            first -= columns;
            h = prev;
        }
        r.y = offset;
        tab->scrolling = false;
        if (r.page < first || r.page >= first + columns) {
            int old = r.page;
            r.page = first;
            changed(old);
            return;
        }
    }
    if (first == 1) r.y = std::max<int64_t>(0, r.y);
    if (first + columns > r.pages) r.y = std::min<int64_t>(r.y, std::max<int64_t>(0, h - r.height));
    auto size = tab->pages.value(r.page).size;
    leaf_layout(&r, size.width(), size.height());
    QMap<int, Tile> visible;
    auto place = [&](int page, int column, int top) {
        auto sz = tab->pages.value(page).size;
        auto state = r;
        leaf_layout(&state, sz.width(), sz.height());
        // Align both inner edges to the spine even when the pages fit with room to spare.
        int margin = std::max<int64_t>(0, r.width - state.paper_w);
        int inset = tab->spread ? (column ? 0 : margin) : margin / 2;
        int columnLeft = column * (r.width + spreadGap);
        int left = columnLeft + inset - state.x;
        auto &tile = visible[page];
        tile = tiles.value(page);
        tile.rect = QRect(left, top, state.paper_w, state.paper_h);
        tile.column = QRect(columnLeft, viewport().top(), r.width, r.height);
        state.y = std::clamp<int64_t>(viewport().top() - top, 0,
                                      std::max<int64_t>(0, state.paper_h - state.height));
        requestTile(page, state, tile);
    };
    auto placeRow = [&](int start, int top) {
        for (int i = 0; i < columns && start + i <= r.pages; ++i)
            place(start + i, i, top);
    };
    const int origin = viewport().top() - r.y;
    placeRow(first, origin);
    missingRow = false;
    const int overscan = qMax(300, viewport().height() / 2);
    int top = origin + h + gap;
    for (int n = first + columns; n <= r.pages && top < viewport().bottom() + overscan; n += columns) {
        int height = rowHeight(n);
        if (!height) {
            missingRow = top <= viewport().bottom() && !loading.isEmpty();
            break;
        }
        placeRow(n, top);
        top += height + gap;
    }
    top = origin;
    for (int n = first - columns; n > 0 && top > viewport().top() - overscan; n -= columns) {
        int height = rowHeight(n);
        if (!height) {
            missingRow |= top - gap > viewport().top() && !loading.isEmpty();
            break;
        }
        top -= height + gap;
        placeRow(n, top);
    }
    tiles.swap(visible);
    syncFrame();
    update();
}

void Window::requestTile(int page, const leaflet_Reader &state, Tile &tile) {
    const bool dark = prefs.darkPages;
    auto plan = leaf_raster(&state, devicePixelRatioF());
    auto key = cacheKey(tab->id, page, plan, dark);
    if (tile.key == key) return;
    tile.key = key;
    tile.job.reset();
    auto show = [plan, dark](Tile &target, const QImage &image) {
        target.job.reset();
        target.image = image;
        target.dark = dark;
        target.size = QSize(plan.width, plan.height);
        target.clip = region(plan);
    };
    if (auto *cached = images.object(key)) {
        show(tile, *cached);
        return;
    }
    // Skip queued raster jobs once their tile has scrolled out of the working set.
    tile.job = std::make_shared<int>(page);
    renderer.start(
        [this, source = tab, seq = renderID.load(), page, plan, key, dark, show,
         job = std::weak_ptr(tile.job)] {
            if (seq != renderID || job.expired()) return;
            auto *document = engine(source);
            if (!document) return;
            auto image = document->render(page, QSize(plan.width, plan.height), region(plan), dark);
            auto error = document->error;
            QMetaObject::invokeMethod(this, [this, seq, page, key, image, error, show] {
                if (seq != renderID || tiles.value(page).key != key) return;
                if (image.isNull()) {
                    tiles[page].job.reset();
                    notice(error.isEmpty() ? "Cannot render page" : error);
                    return;
                }
                show(tiles[page], image);
                images.insert(key, new QImage(image), int(image.sizeInBytes() / 1024) + 1);
                if (tab->r.page == page) syncFrame();
                update();
            });
        },
        tile.rect.intersects(viewport()) ? 1 : -1);
}

void Window::syncFrame() {
    auto tile = tiles.value(tab->r.page);
    requested = tile.key;
    frame = tile.image;
    framePage = frame.isNull() ? 0 : int(tab->r.page);
    frameSize = tile.size;
    frameDark = tile.dark;
}

void Window::changed(int old) {
    scheduleSessionSave();
    if (tab->r.page != old) {
        resetHints();
        tab->scrolling = false;
        ++selectID;
        tab->selection = {};
        dragging = false;
    }
    render();
    update();
}
void Window::jump(int page, bool record) {
    int old = tab->r.page;
    tab->scrolling = false;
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
