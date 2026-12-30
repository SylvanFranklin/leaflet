#include "djvu.h"
#include <QScopeGuard>
#include <QUrl>
#include <limits>
#include <cstdlib>

namespace {
QString stringValue(miniexp_t value) {
    return miniexp_stringp(value) ? QString::fromUtf8(miniexp_to_str(value)) : QString();
}

// DjVu hidden text is bottom-up and unrotated. Page dimensions and annotations
// already account for rotation. Return the same coordinates as the displayed page.
QRectF textBox(miniexp_t node, const ddjvu_pageinfo_t &page) {
    for (int i = 1; i <= 4; ++i)
        if (!miniexp_numberp(miniexp_nth(i, node))) return {};
    const double x0 = miniexp_to_int(miniexp_nth(1, node)), y0 = miniexp_to_int(miniexp_nth(2, node));
    const double x1 = miniexp_to_int(miniexp_nth(3, node)), y1 = miniexp_to_int(miniexp_nth(4, node));
    switch (page.rotation) {
    case DDJVU_ROTATE_90:
        return {page.width - y1, page.height - x1, y1 - y0, x1 - x0};
    case DDJVU_ROTATE_180:
        return {page.width - x1, y0, x1 - x0, y1 - y0};
    case DDJVU_ROTATE_270:
        return {y0, x0, y1 - y0, x1 - x0};
    default:
        return {x0, page.height - y1, x1 - x0, y1 - y0};
    }
}

QRectF linkBox(miniexp_t area, int height) {
    const auto kind = miniexp_car(area);
    if (kind == miniexp_symbol("poly") || kind == miniexp_symbol("line")) {
        QPolygonF points;
        for (auto rest = miniexp_cdr(area); miniexp_consp(miniexp_cdr(rest)); rest = miniexp_cddr(rest)) {
            if (!miniexp_numberp(miniexp_car(rest)) || !miniexp_numberp(miniexp_cadr(rest))) return {};
            const double x = miniexp_to_int(miniexp_car(rest)), y = miniexp_to_int(miniexp_cadr(rest));
            points << QPointF(x, height - y);
        }
        return points.boundingRect();
    }
    if (kind != miniexp_symbol("rect") && kind != miniexp_symbol("oval") && kind != miniexp_symbol("text"))
        return {};
    for (int i = 1; i <= 4; ++i)
        if (!miniexp_numberp(miniexp_nth(i, area))) return {};
    const double x = miniexp_to_int(miniexp_nth(1, area)), y = miniexp_to_int(miniexp_nth(2, area));
    const double w = miniexp_to_int(miniexp_nth(3, area)), h = miniexp_to_int(miniexp_nth(4, area));
    return {x, height - y - h, w, h};
}
} // namespace

DjVu::DjVu(const QString &file) {
    ctx = ddjvu_context_create("Leaflet");
    if (!ctx) {
        error = "Cannot allocate DjVu context";
        return;
    }
    ddjvu_cache_set_size(ctx, 32 << 20);
    doc = ddjvu_document_create_by_filename_utf8(ctx, file.toUtf8().constData(), 0);
    if (doc) {
        while (!ddjvu_document_decoding_done(doc))
            messages();
        if (!ddjvu_document_decoding_error(doc)) count = ddjvu_document_get_pagenum(doc);
    }
    if (count <= 0) error = "Cannot open DjVu document";
}

DjVu::~DjVu() {
    if (decoded) ddjvu_page_release(decoded);
    if (doc) ddjvu_document_release(doc);
    if (ctx) ddjvu_context_release(ctx);
}

// This message pump runs on a render, search or catalog worker, never on the GUI thread.
void DjVu::messages(bool wait) {
    if (wait) ddjvu_message_wait(ctx);
    while (ddjvu_message_peek(ctx))
        ddjvu_message_pop(ctx);
}

bool DjVu::geometry(int page, ddjvu_pageinfo_t &size) {
    if (page < 1 || page > count) return false;
    ddjvu_status_t status;
    while ((status = ddjvu_document_get_pageinfo(doc, page - 1, &size)) < DDJVU_JOB_OK)
        messages();
    return status == DDJVU_JOB_OK && size.width > 0 && size.height > 0;
}

int DjVu::destination(QString url, int current) {
    if (!url.startsWith('#')) return 0;
    const auto id = QUrl::fromPercentEncoding(url.mid(1).toUtf8());
    if (id.isEmpty()) return 0;
    bool number = false;
    qint64 page = id.toInt(&number);
    if (number) {
        if (id.startsWith('+') || id.startsWith('-')) page += current;
        return page > 0 && page <= count ? int(page) : 0;
    }
    // Bundled books often reference page IDs instead of page numbers.
    if (pageIds.isEmpty()) {
        const int files = ddjvu_document_get_filenum(doc);
        for (int i = 0; i < files; ++i) {
            ddjvu_fileinfo_t file{};
            if (ddjvu_document_get_fileinfo(doc, i, &file) != DDJVU_JOB_OK || file.pageno < 0 ||
                file.pageno >= count)
                continue;
            for (auto name : {file.id, file.name, file.title})
                if (name && *name) pageIds.insert(QString::fromUtf8(name), file.pageno + 1);
        }
    }
    return pageIds.value(id);
}

QVector<Chapter> DjVu::chapters() {
    if (!count) return {};
    miniexp_t outline;
    while ((outline = ddjvu_document_get_outline(doc)) == miniexp_dummy)
        messages();
    const auto release = qScopeGuard([&] { ddjvu_miniexp_release(doc, outline); });
    QVector<Chapter> result;
    QVector<QPair<miniexp_t, int>> stack{{miniexp_cdr(outline), 0}};
    while (!stack.isEmpty() && result.size() < 100000) {
        auto [siblings, depth] = stack.takeLast();
        if (!miniexp_consp(siblings)) continue;
        auto item = miniexp_car(siblings);
        auto title = stringValue(miniexp_car(item)).simplified();
        const int page = destination(stringValue(miniexp_cadr(item)), 1);
        if (page && !title.isEmpty()) result.append({title, page, depth});
        if (miniexp_consp(miniexp_cdr(siblings))) stack.append({miniexp_cdr(siblings), depth});
        if (miniexp_consp(miniexp_cddr(item))) stack.append({miniexp_cddr(item), depth + 1});
    }
    return result;
}

PageInfo DjVu::info(int page) {
    ddjvu_pageinfo_t size{};
    if (!geometry(page, size)) return {};
    PageInfo result{QSize(size.width, size.height), {}};
    miniexp_t anno;
    while ((anno = ddjvu_document_get_pageanno(doc, page - 1)) == miniexp_dummy)
        messages();
    const auto release = qScopeGuard([&] { ddjvu_miniexp_release(doc, anno); });
    if (!miniexp_consp(anno)) return result;
    auto links = ddjvu_anno_get_hyperlinks(anno);
    if (!links) return result;
    const auto freeLinks = qScopeGuard([&] { std::free(links); });
    for (auto item = links; *item; ++item) {
        auto target = miniexp_cadr(*item);
        if (miniexp_car(target) == miniexp_symbol("url")) target = miniexp_cadr(target);
        const auto url = stringValue(target);
        const int dest = destination(url, page);
        if (!dest && !url.startsWith("https://") && !url.startsWith("http://")) continue;
        auto box = linkBox(miniexp_nth(3, *item), size.height).intersected(QRectF({}, result.size));
        if (!box.isEmpty()) result.links.append({box, dest, url});
    }
    return result;
}

QImage DjVu::render(int page, QSize size, QRect clip, bool dark) {
    if (page < 1 || page > count || clip.isEmpty() || !QRect({}, size).contains(clip)) return {};
    if (decodedNumber != page) {
        if (decoded) ddjvu_page_release(decoded);
        decoded = ddjvu_page_create_by_pageno(doc, page - 1);
        decodedNumber = 0;
        if (!decoded) return {};
        while (!ddjvu_page_decoding_done(decoded))
            messages();
        messages(false);
        if (ddjvu_page_decoding_error(decoded)) {
            error = "Cannot decode DjVu page";
            return {};
        }
        decodedNumber = page;
    }
    // Render just the requested viewport. DjVuLibre can invert RGB in the same
    // pass that packs opaque pixels for QImage, without an intermediate bitmap.
    unsigned int masks[] = {0xff0000u, 0xff00u, 0xffu, dark ? 0xffffffffu : 0xff000000u};
    auto format = ddjvu_format_create(DDJVU_FORMAT_RGBMASK32, 4, masks);
    if (!format) return {};
    const auto release = qScopeGuard([&] { ddjvu_format_release(format); });
    ddjvu_format_set_row_order(format, 1);
    ddjvu_format_set_y_direction(format, 1);
    // The color downsampler uses neighboring samples. Pad partial regions so
    // scrolling across a tile boundary gives the same colors as a full page.
    const auto bounds = QRect({}, size);
    auto area = clip;
    if (clip != bounds && ddjvu_page_get_type(decoded) != DDJVU_PAGETYPE_BITONAL &&
        size.width() < ddjvu_page_get_width(decoded))
        area = clip.adjusted(-16, -16, 16, 16).intersected(bounds);
    QImage image(area.size(), QImage::Format_RGB32);
    if (image.isNull()) return {};
    ddjvu_rect_t whole{0, 0, unsigned(size.width()), unsigned(size.height())};
    ddjvu_rect_t region{area.x(), area.y(), unsigned(area.width()), unsigned(area.height())};
    if (!ddjvu_page_render(decoded, DDJVU_RENDER_COLOR, &whole, &region, format, image.bytesPerLine(),
                           reinterpret_cast<char *>(image.bits())))
        return {};
    return area == clip ? image : image.copy(clip.translated(-area.topLeft()));
}

// Only request hidden text. Searching a book should never decode its page images.
void DjVu::readText(int page) {
    if (textPage == page) return;
    textPage = page;
    text.clear();
    words.clear();
    if (page < 1 || page > count) return;
    miniexp_t root;
    while ((root = ddjvu_document_get_pagetext(doc, page - 1, "word")) == miniexp_dummy)
        messages();
    const auto release = qScopeGuard([&] { ddjvu_miniexp_release(doc, root); });
    if (!miniexp_consp(root)) return;
    ddjvu_pageinfo_t size{};
    if (!geometry(page, size)) return;
    const QRectF bounds(0, 0, size.width, size.height);
    bool lineBreak = false;
    auto visit = [&](auto &&self, miniexp_t node, int depth) -> void {
        if (!miniexp_consp(node) || depth > 12) return;
        if (miniexp_car(node) == miniexp_symbol("line")) lineBreak = true;
        auto children = node;
        for (int i = 0; i < 5; ++i)
            children = miniexp_cdr(children);
        for (; miniexp_consp(children); children = miniexp_cdr(children)) {
            if (text.size() >= 4 * 1024 * 1024 || words.size() >= 200000) return;
            auto child = miniexp_car(children);
            if (miniexp_consp(child)) {
                self(self, child, depth + 1);
                continue;
            }
            auto value = stringValue(child).simplified();
            if (value.isEmpty()) continue;
            const auto box = textBox(node, size).intersected(bounds);
            if (box.isEmpty()) continue;
            if (!text.isEmpty()) text += lineBreak ? '\n' : ' ';
            lineBreak = false;
            words.append({int(text.size()), int(value.size()), box});
            text += value;
        }
    };
    visit(visit, root, 0);
}

QVector<QRectF> DjVu::find(int page, const QString &needle) {
    const auto query = needle.simplified();
    if (query.isEmpty()) return {};
    readText(page);
    QString searchable = text;
    searchable.replace('\n', ' ');
    QVector<QRectF> hits;
    qsizetype start = 0, index = 0;
    while (hits.size() < 4096) {
        start = searchable.indexOf(query, start, Qt::CaseInsensitive);
        if (start < 0) break;
        const auto end = start + query.size();
        while (index < words.size() && words[index].start + words[index].length <= start)
            ++index;
        QRectF box;
        for (auto i = index; i < words.size() && words[i].start < end; ++i)
            box |= words[i].box;
        if (!box.isEmpty()) hits.append(box);
        start = end;
    }
    return hits;
}

Selection DjVu::select(int page, QPointF from, QPointF to, bool word) {
    readText(page);
    if (words.isEmpty()) return {};
    auto nearest = [&](QPointF point) {
        int index = -1;
        double best = std::numeric_limits<double>::infinity();
        for (int i = 0; i < words.size(); ++i) {
            const auto &box = words[i].box;
            if (box.contains(point)) return i;
            if (word) continue;
            const double dx = point.x() - qBound(box.left(), point.x(), box.right());
            const double dy = point.y() - qBound(box.top(), point.y(), box.bottom());
            const double distance = dx * dx + dy * dy;
            if (distance < best) {
                index = i;
                best = distance;
            }
        }
        return index;
    };
    int first = nearest(from), last = word ? first : nearest(to);
    if (first < 0 || last < 0) return {};
    if (first > last) std::swap(first, last);
    Selection result;
    result.text = text.mid(words[first].start, words[last].start + words[last].length - words[first].start);
    for (int i = first; i <= last; ++i)
        result.boxes << words[i].box;
    return result;
}
