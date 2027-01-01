#include "window.h"

namespace {
QFont tabFont() {
    auto face = readerFont();
    face.setPixelSize(12);
    return face;
}
} // namespace

DocumentBar::DocumentBar(QWidget *parent) : QTabBar(parent) {
    setAccessibleName("Tabs");
    setFocusPolicy(Qt::NoFocus);
    setDocumentMode(true);
    setDrawBase(false);
    setExpanding(false);
    setElideMode(Qt::ElideMiddle);
    setUsesScrollButtons(false);
    setCursor(Qt::PointingHandCursor);
    setFont(tabFont());
}

QSize DocumentBar::tabSizeHint(int index) const {
    return {qBound(minTabWidth, QFontMetrics(tabFont()).horizontalAdvance(tabText(index)) + 46, 264),
            barHeight};
}

QSize DocumentBar::minimumTabSizeHint(int) const {
    return {minTabWidth, barHeight};
}

void DocumentBar::revealCurrent() {
    // The parent clips overflow. Slide just far enough to show the selected tab.
    const int space = parentWidget()->width();
    resize(qMax(space, count() * minTabWidth), barHeight);
    const auto active = tabRect(currentIndex());
    const int offset = qBound(0, -x(), width() - space);
    move(-qBound(active.right() + 1 - space, offset, active.left()), 0);
}

void DocumentBar::wheelEvent(QWheelEvent *event) {
    const auto pixels = event->pixelDelta();
    const auto delta = pixels.isNull() ? event->angleDelta() * minTabWidth / 120 : pixels;
    const int step = qAbs(delta.x()) > qAbs(delta.y()) ? delta.x() : delta.y();
    move(qBound(parentWidget()->width() - width(), x() + step, 0), 0);
    event->accept();
}

void DocumentBar::paintEvent(QPaintEvent *event) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto exposed = event->rect();
    p.fillRect(exposed, Qt::black);
    for (int i = 0; i < count(); ++i) {
        auto box = tabRect(i);
        if (!box.intersects(exposed)) continue;
        const bool active = i == currentIndex();
        p.save();
        p.setClipRect(box);
        if (active) {
            p.fillRect(box, QColor("#200a11"));
            p.fillRect(box.left(), box.bottom() - 1, box.width(), 2, QColor("#e12858"));
        } else {
            p.fillRect(box.right(), 8, 1, barHeight - 16, QColor("#393939"));
        }
        const auto number = QString::number(i + 1);
        auto face = tabFont();
        face.setPixelSize(11);
        face.setWeight(QFont::DemiBold);
        p.setFont(face);
        const int width = qMax(18, p.fontMetrics().horizontalAdvance(number) + 6);
        const QRect badge(box.left() + 8, (barHeight - 18) / 2, width, 18);
        p.setPen(Qt::NoPen);
        p.setBrush(active ? QColor("#af1741") : QColor("#222222"));
        p.drawRoundedRect(badge, 4, 4);
        p.setPen(Qt::white);
        p.drawText(badge, Qt::AlignCenter, number);
        p.setFont(tabFont());
        p.setPen(active ? Qt::white : QColor("#c7c7c7"));
        auto title = box.adjusted(width + 15, 0, -10, 0);
        p.drawText(title, Qt::AlignVCenter | Qt::AlignLeft,
                   p.fontMetrics().elidedText(tabText(i), Qt::ElideMiddle, title.width()));
        p.restore();
    }
}

void DocumentBar::mouseReleaseEvent(QMouseEvent *event) {
    const int index = tabAt(event->pos());
    if (event->button() == Qt::MiddleButton && index >= 0) {
        emit tabCloseRequested(index);
        return;
    }
    QTabBar::mouseReleaseEvent(event);
}

void Window::setupTabs() {
    connect(&tabBar, &QTabBar::currentChanged, this, &Window::switchTab);
    connect(&tabBar, &QTabBar::tabBarClicked, this, [this](int i) {
        // Clicking the selected tab also dismisses the library or an overlay.
        if (i == tabBar.currentIndex() && (mode != Reading || !dictionary.isHidden() || !commands.isHidden()))
            switchTab(i);
    });
    connect(&tabBar, &QTabBar::tabCloseRequested, this, &Window::closeTab);
    connect(new QShortcut(QKeySequence::Close, this), &QShortcut::activated, this, &Window::closeCurrentTab);
    connect(new QShortcut(QKeySequence("Ctrl+T"), this), &QShortcut::activated, this, &Window::newTab);
#ifdef Q_OS_MACOS
    const auto control = Qt::META;
#else
    const auto control = Qt::CTRL;
#endif
    connect(new QShortcut(QKeySequence(control | Qt::Key_Tab), this), &QShortcut::activated, this,
            [this] { cycleTabs(1); });
    connect(new QShortcut(QKeySequence(control | Qt::SHIFT | Qt::Key_Tab), this), &QShortcut::activated, this,
            [this] { cycleTabs(-1); });
}

bool Window::showBar() const {
    return !tabs.isEmpty() && (tabs.size() > 1 || prefs.showSingleTab || libraryVisible());
}

QRect Window::viewport() const {
    return rect().adjusted(0, showBar() ? DocumentBar::barHeight : 0, 0, 0);
}

void Window::arrangeTabs() {
    const bool visible = showBar();
    tabStrip.setVisible(visible);
    tabBar.setVisible(visible);
    if (!visible) return;
    int left = 0;
#ifdef Q_OS_MACOS
    if (prefs.lights && !isFullScreen()) left = 80;
#endif
    tabStrip.setGeometry(left, 0, width() - left, DocumentBar::barHeight);
    tabBar.revealCurrent();
}

void Window::placeTab(const TabPtr &next, int index) {
    QSignalBlocker block(tabBar);
    const auto title = next->isSearch() ? QStringLiteral("Search") : QFileInfo(next->path).completeBaseName();
    if (index < 0) {
        tabs.append(next);
        index = tabBar.addTab(title);
    } else {
        tabs[index] = next;
        tabBar.setTabText(index, title);
    }
    tabBar.setTabToolTip(index, next->path);
    scheduleSessionSave();
}

void Window::newTab() {
    auto next = std::make_shared<Tab>(++nextID);
    next->library.text = prefs.query;
    next->opener = tab;
    placeTab(next);
    activate(next);
    input.selectAll();
    openNext();
}

void Window::activate(const TabPtr &next) {
    commands.dismiss();
    closeDictionary();
    resetHints();
    dragging = false;
    message.clear();
    unsetCursor();
    ++selectID;
    if (mode == Library && tab->isSearch()) tab->library = libraryState();
    if (tab != next) {
        ++renderID;
        tiles.clear();
        painted.clear();
        missingRow = false;
        loading.clear();
        frame = {};
        framePage = 0;
        requested.clear();
        tab = next;
    }
    tab->r.prefix = tab->r.count = 0;
    {
        QSignalBlocker block(tabBar);
        tabBar.setCurrentIndex(tabs.indexOf(tab));
    }
    if (tab->path.isEmpty()) {
        if (!tab->id) tab->library.text = prefs.query;
        list(Library, &tab->library);
    } else {
        lastDocument = tab->path;
        normal();
    }
    scheduleSessionSave();
    if (tab->pendingHit) focusHit(0);
}

void Window::switchTab(int number) {
    if (number < 0 || number >= tabs.size()) return;
    activate(tabs[number]);
    openNext();
}

void Window::cycleTabs(int step) {
    if (!tabs.isEmpty()) switchTab((tabs.indexOf(tab) + step + tabs.size()) % tabs.size());
}

void Window::closeCurrentTab() {
    if (tabs.isEmpty())
        close();
    else
        closeTab(tabBar.currentIndex());
}

void Window::closeTab(int number) {
    if (number < 0 || number >= tabs.size()) return;
    const auto removed = tabs.takeAt(number);
    scheduleSessionSave();
    ++removed->query;
    save(removed);
    {
        QSignalBlocker block(tabBar);
        tabBar.removeTab(number);
    }
    if (removed->r.pages) {
        const auto prefix = QString::number(removed->id) + '/';
        for (const auto &key : images.keys())
            if (key.startsWith(prefix)) images.remove(key);
        renderer.start([this, id = removed->id] { engines.remove(id); });
    }

    if (tab == removed) {
        const auto previous = removed->opener.lock();
        if (previous && tabs.contains(previous))
            activate(previous);
        else
            activate(tabs.isEmpty() ? std::make_shared<Tab>() : tabs[qMin(number, int(tabs.size()) - 1)]);
    } else {
        arrange();
        render();
    }
    openNext();
}
