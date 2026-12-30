#include "window.h"
#include <cmath>

bool Window::eventFilter(QObject *obj, QEvent *event) {
    if (obj == &input && event->type() == QEvent::KeyPress) {
        auto k = static_cast<QKeyEvent *>(event);
        bool ctrl = k->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
        int code = k->key();
        if (code == Qt::Key_Escape || (ctrl && code == Qt::Key_BracketLeft)) {
            escape();
            return true;
        }
        if (picker()) {
            int move = 0;
            if (code == Qt::Key_Down || (ctrl && (code == Qt::Key_N || code == Qt::Key_J))) move = 1;
            if (code == Qt::Key_Up || (ctrl && (code == Qt::Key_P || code == Qt::Key_K))) move = -1;
            if (code == Qt::Key_PageDown) move = capacity();
            if (code == Qt::Key_PageUp) move = -capacity();
            if (move) {
                selected = qBound(0, selected + move, qMax(0, int(matches.size()) - 1));
                arrange();
                return true;
            }
            if (k->text() == ":" && input.text().isEmpty()) {
                prompt(Command);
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
            if (ctrl && code == Qt::Key_D) {
                action("d");
                return true;
            }
            if (ctrl && code == Qt::Key_O) {
                auto file = QFileDialog::getOpenFileName(this, "Open PDF", {}, "PDF (*.pdf *.PDF)");
                if (!file.isEmpty()) open(file);
                return true;
            }
        }
    }
    return QWidget::eventFilter(obj, event);
}
void Window::keyPressEvent(QKeyEvent *e) {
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
    auto dy = e->pixelDelta().isNull() ? e->angleDelta().y() / 2 : e->pixelDelta().y();
    if (!dy) return;
    if (picker()) {
        selected = qBound(0, selected + (dy > 0 ? -1 : 1), qMax(0, int(matches.size()) - 1));
        arrange();
        return;
    }
    if (mode != Reading || opening || previewPage) return;
    if (e->modifiers() & Qt::ControlModifier) {
        action(dy > 0 ? "+" : "-");
        return;
    }
    if ((dy < 0 && r.y >= r.paper_h - r.height) || (dy > 0 && !r.y)) {
        if (e->phase() == Qt::ScrollMomentum) return;
        auto now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastTurn < 260) return;
        lastTurn = now;
    }
    auto step = r.step;
    r.step = qAbs(dy);
    action(dy < 0 ? "j" : "k");
    r.step = step;
}
void Window::mousePressEvent(QMouseEvent *e) {
    if (picker()) {
        if (navigator() && !navigatorBox().contains(e->pos())) {
            normal();
            return;
        }
        int index = indexAt(e->pos());
        if (index >= 0) {
            selected = index;
            if (navigator() && e->button() == Qt::LeftButton)
                choose();
            else
                update();
        } else
            input.setFocus();
        return;
    }
    if (mode != Reading || opening || framePage != r.page || !paper().contains(e->pos())) return;
    if (previewPage || !hints.isEmpty()) {
        resetHints();
        return;
    }
    anchor = position(e->position());
    if (e->button() == Qt::RightButton) {
        for (auto &l : pages.value(r.page).links)
            if (l.page && l.box.contains(anchor)) {
                follow(l, true);
                return;
            }
        select(anchor, true);
        return;
    }
    dragging = true;
    selection = {};
    ++selectID;
    update();
}
void Window::mouseMoveEvent(QMouseEvent *e) {
    if (mode != Reading || opening || previewPage) return;
    auto point = position(e->position());
    if (dragging) {
        select(point, false);
        return;
    }
    for (auto &link : pages.value(r.page).links)
        if (link.box.contains(point)) {
            setCursor(Qt::PointingHandCursor);
            return;
        }
    setCursor(paper().contains(e->pos()) ? Qt::IBeamCursor : Qt::ArrowCursor);
}
void Window::mouseReleaseEvent(QMouseEvent *e) {
    if (!dragging || mode != Reading || opening) return;
    dragging = false;
    auto pt = position(e->position());
    if (QLineF(anchor, pt).length() > 1) {
        select(pt, false);
        return;
    }
    for (auto &link : pages.value(r.page).links)
        if (link.box.contains(pt)) {
            if (link.page)
                jump(link.page);
            else
                QDesktopServices::openUrl(QUrl(link.url));
            break;
        }
}
void Window::mouseDoubleClickEvent(QMouseEvent *e) {
    if (picker()) {
        int index = indexAt(e->pos());
        if (index >= 0) {
            selected = index;
            choose();
        }
    } else if (mode == Reading && !opening && paper().contains(e->pos())) {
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
        if (url.isLocalFile()) {
            open(url.toLocalFile());
            e->acceptProposedAction();
            return;
        }
}
