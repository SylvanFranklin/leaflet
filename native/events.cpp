#include "window.h"
#include <cmath>

bool Window::event(QEvent *e) {
    if (e->type() != QEvent::NativeGesture) return QWidget::event(e);
    auto *gesture = static_cast<QNativeGestureEvent *>(e);
    if (gesture->gestureType() == Qt::BeginNativeGesture || gesture->gestureType() == Qt::EndNativeGesture)
        pinchRemainder = 0;
    if (gesture->gestureType() != Qt::ZoomNativeGesture || mode != Reading || opening || previewPage ||
        !dictionary.isHidden() || !commands.isHidden() || !tab->r.pages ||
        !viewport().contains(gesture->position().toPoint()))
        return QWidget::event(e);

    const auto point = gesture->position();
    const int page = pageAt(point.toPoint());
    const auto tile = tiles.value(page ? page : tab->r.page);
    if (tile.rect.isEmpty()) return QWidget::event(e);
    gesture->accept();
    auto &r = tab->r;
    // Native magnification is incremental. Retain movement below one percent.
    double zoom = qBound(20.0, (r.zoom + pinchRemainder) * (1.0 + gesture->value()), 800.0);
    int next = qRound(zoom);
    pinchRemainder = zoom - next;
    if (next == r.zoom) return true;

    int old = r.page;
    if (page) r.page = page;
    if (!hints.isEmpty()) resetHints();
    auto size = tab->pages.value(r.page).size;
    auto local = point - tile.rect.topLeft();
    r.zoom = next;
    leaf_layout(&r, size.width(), size.height());
    // Keep the document point under the gesture fixed, within the pan limits.
    r.x = qRound64(local.x() * r.paper_w / tile.rect.width() - (point.x() - tile.column.left()));
    r.y = qRound64(local.y() * r.paper_h / tile.rect.height() - (point.y() - viewport().top()));
    tab->scrolling = false;
    changed(old);
    return true;
}

bool Window::eventFilter(QObject *obj, QEvent *event) {
    if (obj == &dictionary && event->type() == QEvent::MouseButtonPress) {
        if (!dictionary.box.contains(static_cast<QMouseEvent *>(event)->pos())) closeDictionary();
        return true;
    }
    // QLineEdit propagates Return after emitting returnPressed. Handle it only
    // on the original control so it cannot immediately re-enter edit mode.
    if (obj != &dictionary && event->type() == QEvent::KeyPress) {
        auto k = static_cast<QKeyEvent *>(event);
        bool ctrl = k->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
        int code = k->key();
        if (code == Qt::Key_Escape || (ctrl && code == Qt::Key_BracketLeft)) {
            escape();
            return true;
        }
        if (!dictionary.isHidden()) {
            const bool editing = obj == &dictionary.word;
            if (code == Qt::Key_Tab || code == Qt::Key_Backtab) {
                if (editing && !dictionary.result.isHidden())
                    dictionary.result.setFocus();
                else
                    dictionary.word.setFocus();
                return true;
            }
            if (code == Qt::Key_D &&
                (ctrl || !editing || (k->text() == "D" && dictionary.word.text().isEmpty()))) {
                if (!ctrl && k->text() == "D")
                    openLungCollapse(dictionary.word.text());
                else
                    closeDictionary();
                return true;
            }
            if (!editing && (code == Qt::Key_Return || code == Qt::Key_Enter)) {
                dictionary.word.setFocus();
                dictionary.word.selectAll();
                return true;
            }
            if (!editing && !ctrl && code == Qt::Key_I) {
                action(":dark");
                return true;
            }
            if (!editing && !ctrl && (code == Qt::Key_J || code == Qt::Key_K)) {
                auto scroll = dictionary.result.verticalScrollBar();
                scroll->setValue(scroll->value() + (code == Qt::Key_J ? 1 : -1) * scroll->singleStep());
                return true;
            }
        } else if (obj == &input && picker()) {
            int move = 0;
            if (code == Qt::Key_Down || (ctrl && (code == Qt::Key_N || code == Qt::Key_J))) move = 1;
            if (code == Qt::Key_Up || (ctrl && (code == Qt::Key_P || code == Qt::Key_K))) move = -1;
            if (code == Qt::Key_PageDown) move = capacity();
            if (code == Qt::Key_PageUp) move = -capacity();
            if (move) {
                if (mode == Library) librarySelectionMoved = true;
                selected = qBound(0, selected + move, qMax(0, int(matches.size()) - 1));
                arrange();
                return true;
            }
            if (k->text() == "?" && input.text().isEmpty()) {
                help();
                return true;
            }
            if (ctrl && code == Qt::Key_R) {
                load();
                return true;
            }
            bool outline = ctrl && (code == Qt::Key_Return || code == Qt::Key_Enter);
#ifdef Q_OS_MACOS
            // Physical Control-T still opens chapters. Command-T always opens a tab.
            outline |= k->modifiers() == Qt::MetaModifier && code == Qt::Key_T;
#endif
            if (outline && mode == Library) {
                choose(true);
                return true;
            }
            if (ctrl && code == Qt::Key_I) {
                action(":dark");
                return true;
            }
            if (ctrl && code == Qt::Key_D) {
                define(input.selectedText());
                return true;
            }
            if (ctrl && code == Qt::Key_O) {
                openFile();
                return true;
            }
        }
    }
    return QWidget::eventFilter(obj, event);
}
void Window::keyPressEvent(QKeyEvent *e) {
    // AppKit can deliver key presses before Qt has an active shortcut
    // window. Accept tab shortcuts here, including from child editors.
    if ((e->modifiers() & ~Qt::KeypadModifier) == Qt::ControlModifier) {
        if (e->key() == Qt::Key_T) return newTab();
        if (e->key() == Qt::Key_W) return closeCurrentTab();
        if (e->key() >= Qt::Key_1 && e->key() <= Qt::Key_9) return switchTab(e->key() - Qt::Key_1);
    }
    if (!commands.isHidden()) return;
    if (!dictionary.isHidden()) {
        if (e->text() == "D")
            openLungCollapse(dictionary.word.text());
        else if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_D)
            closeDictionary();
        return;
    }
    if (mode != Reading) {
        input.setFocus();
        return;
    }
    if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
        if (e->key() == Qt::Key_C) {
            action("y");
            return;
        }
        if (e->key() >= Qt::Key_A && e->key() <= Qt::Key_Z)
            action("C-" + QString(QChar(e->key())).toLower());
        else if (e->key() == Qt::Key_BracketLeft)
            action("Escape");
        return;
    }
    switch (e->key()) {
    case Qt::Key_Enter:
    case Qt::Key_Return:
        action("Enter");
        break;
    case Qt::Key_Space:
        action("Space");
        break;
    case Qt::Key_Escape:
        action("Escape");
        break;
    case Qt::Key_PageUp:
        action("PageUp");
        break;
    case Qt::Key_PageDown:
        action("PageDown");
        break;
    case Qt::Key_Up:
        action("Up");
        break;
    case Qt::Key_Down:
        action("Down");
        break;
    case Qt::Key_Left:
        action("Left");
        break;
    case Qt::Key_Right:
        action("Right");
        break;
    case Qt::Key_Backspace:
        action("Backspace");
        break;
    default:
        if (!e->text().isEmpty()) action(e->text());
    }
}
void Window::wheelEvent(QWheelEvent *e) {
    if (!dictionary.isHidden()) return;
    auto dy = e->pixelDelta().isNull() ? e->angleDelta().y() / 2 : e->pixelDelta().y();
    if (!dy) return;
    if (picker()) {
        if (mode == Library) librarySelectionMoved = true;
        selected = qBound(0, selected + (dy > 0 ? -1 : 1), qMax(0, int(matches.size()) - 1));
        arrange();
        return;
    }
    if (mode != Reading || opening || previewPage) return;
    if (e->modifiers() & Qt::ControlModifier) {
        action(dy > 0 ? "+" : "-");
        return;
    }
    if (!hints.isEmpty()) resetHints();
    tab->r.y -= dy;
    tab->scrolling = true;
    changed(tab->r.page);
}
void Window::mousePressEvent(QMouseEvent *e) {
    if (!dictionary.isHidden()) return;
    if (picker()) {
        if (navigator() && !navigatorBox().contains(e->pos())) {
            normal();
            return;
        }
        int index = indexAt(e->pos());
        if (index >= 0) {
            if (mode == Library) librarySelectionMoved = true;
            selected = index;
            if (navigator() && e->button() == Qt::LeftButton)
                choose();
            else
                update();
        } else
            input.setFocus();
        return;
    }
    if (mode != Reading || opening) return;
    if (previewPage || !hints.isEmpty()) {
        resetHints();
        return;
    }
    if (!activatePage(e->pos())) return;
    anchor = position(e->position());
    if (e->button() == Qt::RightButton) {
        for (auto &l : tab->pages.value(tab->r.page).links)
            if (l.page && l.box.contains(anchor)) {
                follow(l, true);
                return;
            }
        select(anchor, true);
        return;
    }
    dragging = true;
    tab->selection = {};
    ++selectID;
    update();
}
void Window::mouseMoveEvent(QMouseEvent *e) {
    if (!dictionary.isHidden() || mode != Reading || opening || previewPage) return;
    if (dragging) {
        select(position(e->position()), false);
        return;
    }
    int page = pageAt(e->pos());
    if (!page) {
        setCursor(Qt::ArrowCursor);
        return;
    }
    auto point = position(e->position(), page);
    for (auto &link : tab->pages.value(page).links)
        if (link.box.contains(point)) {
            setCursor(Qt::PointingHandCursor);
            return;
        }
    setCursor(Qt::IBeamCursor);
}
void Window::mouseReleaseEvent(QMouseEvent *e) {
    if (!dragging || mode != Reading || opening) return;
    dragging = false;
    auto pt = position(e->position());
    if (QLineF(anchor, pt).length() > 1) {
        select(pt, false);
        return;
    }
    for (auto &link : tab->pages.value(tab->r.page).links)
        if (link.box.contains(pt)) {
            if (link.page)
                jump(link.page);
            else
                QDesktopServices::openUrl(QUrl(link.url));
            break;
        }
}
void Window::mouseDoubleClickEvent(QMouseEvent *e) {
    if (!dictionary.isHidden()) return;
    if (picker()) {
        int index = indexAt(e->pos());
        if (index >= 0) {
            selected = index;
            choose();
        }
    } else if (mode == Reading && !opening && activatePage(e->pos())) {
        dragging = false;
        anchor = position(e->position());
        select(anchor, true);
    }
}
void Window::dragEnterEvent(QDragEnterEvent *e) {
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}
void Window::dropEvent(QDropEvent *e) {
    for (auto url : e->mimeData()->urls())
        if (url.isLocalFile() && !Document::title(url.fileName()).isEmpty()) {
            open(url.toLocalFile());
            e->acceptProposedAction();
        }
}
