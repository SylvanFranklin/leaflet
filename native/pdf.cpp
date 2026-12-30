#include "pdf.h"
#include <cmath>

// Keep objects with C++ destructors outside the setjmp/longjmp regions.
// All page coordinates exposed to Qt are relative to the crop box.
static QRectF box(fz_rect r, fz_rect origin) {
    return {r.x0 - origin.x0, r.y0 - origin.y0, r.x1 - r.x0, r.y1 - r.y0};
}

Pdf::Pdf(const QString &path, const QString &password) {
    ctx = fz_new_context(nullptr, nullptr, 64 << 20);
    if (!ctx) {
        error = "Cannot allocate PDF context";
        return;
    }
    auto file = path.toUtf8(), secret = password.toUtf8();
    fz_try(ctx) {
        fz_register_document_handlers(ctx);
        doc = fz_open_document(ctx, file.constData());
        locked = fz_needs_password(ctx, doc) && !fz_authenticate_password(ctx, doc, secret.constData());
        if (!locked) count = fz_count_pages(ctx, doc);
    }
    fz_catch(ctx) {
        error = QString::fromUtf8(fz_caught_message(ctx));
    }
    if (!count && error.isEmpty()) error = locked ? "Password required" : "Empty document";
}
void Pdf::drop(Entry &e) {
    fz_drop_stext_page(ctx, e.text);
    fz_drop_display_list(ctx, e.list);
    e = {};
}
Pdf::~Pdf() {
    if (!ctx) return;
    for (auto &e : cache)
        drop(e);
    fz_drop_document(ctx, doc);
    fz_drop_context(ctx);
}

Pdf::Entry &Pdf::load(int page, bool text) {
    auto &e = cache[page % 3];
    if (e.number != page) drop(e);
    fz_page *p = nullptr;
    fz_var(p);
    fz_try(ctx) {
        if (!e.list) {
            p = fz_load_page(ctx, doc, page - 1);
            e.bounds = fz_bound_page(ctx, p);
            e.list = fz_new_display_list_from_page(ctx, p);
            e.number = page;
        }
        if (text && !e.text) e.text = fz_new_stext_page_from_display_list(ctx, e.list, nullptr);
    }
    fz_always(ctx) {
        fz_drop_page(ctx, p);
    }
    fz_catch(ctx) {
        error = QString::fromUtf8(fz_caught_message(ctx));
    }
    return e;
}

QVector<Chapter> Pdf::chapters() {
    return readChapters(ctx, doc, count);
}

QVector<Chapter> readChapters(fz_context *ctx, fz_document *doc, int count) {
    QVector<Chapter> out;
    fz_outline *root = nullptr;
    fz_var(root);
    fz_try(ctx) {
        root = fz_load_outline(ctx, doc);
    }
    fz_catch(ctx) {
        return {};
    }
    QVector<QPair<fz_outline *, int>> stack;
    if (root) stack.append({root, 0});
    while (!stack.isEmpty() && out.size() < 100000) {
        auto [node, depth] = stack.takeLast();
        if (node->title && node->page.page >= 0 && node->page.page < count) {
            auto title = QString::fromUtf8(node->title).simplified();
            if (!title.isEmpty()) out.append({title, node->page.page + 1, depth});
        }
        if (node->next) stack.append({node->next, depth});
        if (node->down) stack.append({node->down, depth + 1});
    }
    fz_drop_outline(ctx, root);
    return out;
}

PageInfo Pdf::info(int page) {
    PageInfo result;
    fz_page *p = nullptr;
    fz_link *links = nullptr;
    fz_rect bounds{};
    fz_var(p);
    fz_var(links);
    fz_var(bounds);
    fz_try(ctx) {
        p = fz_load_page(ctx, doc, page - 1);
        bounds = fz_bound_page(ctx, p);
        links = fz_load_links(ctx, p);
    }
    fz_always(ctx) {
        fz_drop_page(ctx, p);
    }
    fz_catch(ctx) {
        error = QString::fromUtf8(fz_caught_message(ctx));
    }
    result.size = box(bounds, bounds).size();
    for (auto l = links; l; l = l->next) {
        if (!l->uri) continue;
        auto uri = QString::fromUtf8(l->uri);
        int target = 0;
        fz_var(target);
        fz_try(ctx) {
            if (!fz_is_external_link(ctx, l->uri))
                target = fz_resolve_link(ctx, doc, l->uri, nullptr, nullptr).page + 1;
        }
        fz_catch(ctx) {
            target = 0;
        }
        if ((target > 0 && target <= count) || uri.startsWith("https://") || uri.startsWith("http://"))
            result.links.append({box(l->rect, bounds), target, uri});
    }
    fz_drop_link(ctx, links);
    return result;
}

QImage Pdf::render(int page, QSize size, QRect clip, bool dark) {
    auto &e = load(page, false);
    if (!e.list || clip.isEmpty() || !QRect({}, size).contains(clip)) return {};
    const auto b = e.bounds;
    if (b.x1 <= b.x0 || b.y1 <= b.y0) return {};
    auto transform = fz_concat(fz_translate(-b.x0, -b.y0),
                               fz_scale(size.width() / (b.x1 - b.x0), size.height() / (b.y1 - b.y0)));
    QImage image(clip.size(), QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) return {};
    image.fill(Qt::white);
    fz_irect area = {clip.x(), clip.y(), clip.right() + 1, clip.bottom() + 1};
    fz_pixmap *pix = nullptr;
    fz_device *device = nullptr;
    fz_var(pix);
    fz_var(device);
    fz_try(ctx) {
        pix = fz_new_pixmap_with_bbox_and_data(ctx, fz_device_rgb(ctx), area, nullptr, 1, image.bits());
        device = fz_new_draw_device(ctx, fz_identity, pix);
        fz_run_display_list(ctx, e.list, device, transform, fz_rect_from_irect(area), nullptr);
        fz_close_device(ctx, device);
    }
    fz_always(ctx) {
        fz_drop_device(ctx, device);
        fz_drop_pixmap(ctx, pix);
    }
    fz_catch(ctx) {
        error = QString::fromUtf8(fz_caught_message(ctx));
        return {};
    }
    if (dark) image.invertPixels(QImage::InvertRgb);
    return image;
}

Selection Pdf::select(int page, QPointF from, QPointF to, bool word) {
    auto &e = load(page, true);
    if (!e.text) return {};
    fz_point a = {float(from.x() + e.bounds.x0), float(from.y() + e.bounds.y0)};
    fz_point b = {float(to.x() + e.bounds.x0), float(to.y() + e.bounds.y0)};
    fz_quad quads[1024];
    char *text = nullptr;
    int n = 0;
    fz_var(text);
    fz_var(n);
    fz_try(ctx) {
        if (word) fz_snap_selection(ctx, e.text, &a, &b, FZ_SELECT_WORDS);
        n = fz_highlight_selection(ctx, e.text, a, b, quads, 1024);
        text = fz_copy_selection(ctx, e.text, a, b, 0);
    }
    fz_catch(ctx) {
        return {};
    }
    Selection result{QString::fromUtf8(text).trimmed(), {}};
    fz_free(ctx, text);
    for (int i = 0; i < n; i++)
        result.boxes.append(box(fz_rect_from_quad(quads[i]), e.bounds));
    return result;
}

QVector<QRectF> Pdf::find(int page, const QString &needle) {
    fz_stext_page *text = nullptr;
    fz_quad quads[4096];
    int marks[4096]{};
    int n = 0;
    fz_rect bounds{};
    auto q = needle.toUtf8();
    fz_var(text);
    fz_var(n);
    fz_var(bounds);
    fz_try(ctx) {
        text = fz_new_stext_page_from_page_number(ctx, doc, page - 1, nullptr);
        bounds = text->mediabox;
        n = fz_search_stext_page(ctx, text, q.constData(), marks, quads, 4096);
    }
    fz_always(ctx) {
        fz_drop_stext_page(ctx, text);
    }
    fz_catch(ctx) {
        return {};
    }
    QVector<QRectF> hits;
    for (int i = 0; i < n; i++) {
        auto r = box(fz_rect_from_quad(quads[i]), bounds);
        if (!marks[i] && !hits.isEmpty())
            hits.last() |= r;
        else
            hits.append(r);
    }
    return hits;
}
