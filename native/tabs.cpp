#include "window.h"

namespace {
QFont tabFont() {
    auto face = readerFont();
    face.setPixelSize(12);
    return face;
}

QString shortcutName(const QString &key) {
    return QKeySequence(key).toString(QKeySequence::NativeText);
}

void styleButton(QToolButton *button, const QString &label, int size) {
    button->setText(label);
    button->setFixedSize(size, size);
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::PointingHandCursor);
    button->setStyleSheet("QToolButton {color:#a9a9a9; background:transparent; border:none;"
                          "border-radius:4px; font-size:16px;}"
                          "QToolButton:hover {color:white; background:#393939;}"
                          "QToolButton:pressed {background:#861236;}");
}
} // namespace

DocumentBar::DocumentBar(QWidget *parent) : QTabBar(parent) {
    setAccessibleName("Open documents");
    setFocusPolicy(Qt::NoFocus);
    setDocumentMode(true);
    setDrawBase(false);
    setExpanding(false);
    setElideMode(Qt::ElideMiddle);
    setUsesScrollButtons(true);
    setCursor(Qt::PointingHandCursor);
    setStyleSheet("QTabBar QToolButton {background:black; color:white; border:none;}");
    setFont(tabFont());
}

void DocumentBar::append(const QString &path) {
    const auto title = QFileInfo(path).completeBaseName();
    const int i = addTab(title);
    setTabToolTip(i, path);
    auto button = new QToolButton;
    styleButton(button, "×", 18);
    button->setToolTip("Close tab");
    button->setAccessibleName("Close " + title);
    setTabButton(i, RightSide, button);
    connect(button, &QToolButton::clicked, this, [this, button] {
        for (int j = 0; j < count(); ++j)
            if (tabButton(j, RightSide) == button) {
                emit tabCloseRequested(j);
                return;
            }
    });
}

QSize DocumentBar::tabSizeHint(int index) const {
    return {qBound(140, QFontMetrics(tabFont()).horizontalAdvance(tabText(index)) + 72, 280), barHeight};
}

QSize DocumentBar::minimumTabSizeHint(int) const {
    return {124, barHeight};
}

void DocumentBar::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), Qt::black);
    for (int i = 0; i < count(); ++i) {
        auto box = tabRect(i);
        if (!box.intersects(rect())) continue;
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
        auto title = box.adjusted(width + 15, 0, -30, 0);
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
    styleButton(&addButton, "+", 26);
    addButton.setAccessibleName("New tab");
    addButton.setToolTip("New tab · " + shortcutName("Ctrl+T"));
    connect(&addButton, &QToolButton::clicked, this, &Window::newTab);
    connect(&tabBar, &QTabBar::currentChanged, this, &Window::switchTab);
    connect(&tabBar, &QTabBar::tabBarClicked, this, [this](int i) {
        // Clicking the selected tab also dismisses the library or an overlay.
        if (i == tabBar.currentIndex() && (mode != Reading || !dictionary.isHidden() || !commands.isHidden()))
            switchTab(i);
    });
    connect(&tabBar, &QTabBar::tabCloseRequested, this, &Window::closeTab);
    for (int i = 0; i < 9; ++i) {
        auto key = QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + i));
        connect(new QShortcut(key, this), &QShortcut::activated, this, [this, i] { switchTab(i); });
    }
    connect(new QShortcut(QKeySequence::Close, this), &QShortcut::activated, this, [this] {
        if (tabs.isEmpty())
            close();
        else
            closeTab(tabBar.currentIndex());
    });
    connect(new QShortcut(QKeySequence("Ctrl+T"), this), &QShortcut::activated, this, [this] {
#ifndef Q_OS_MACOS
        if (mode == Library) return choose(true);
#endif
        newTab();
    });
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
    tabBar.setVisible(showBar());
    addButton.setVisible(showBar());
    if (!showBar()) return;
    int left = 0;
#ifdef Q_OS_MACOS
    if (prefs.lights && !isFullScreen()) left = 80;
#endif
    tabBar.setGeometry(left, 0, width() - left - 38, DocumentBar::barHeight);
    addButton.move(width() - 32, 4);
}

void Window::newTab() {
    commands.dismiss();
    closeDictionary();
    resetHints();
    tab->r.prefix = tab->r.count = 0;
    dragging = false;
    message.clear();
    list(Library);
    input.selectAll();
    openNext();
}

void Window::activate(const TabPtr &next) {
    commands.dismiss();
    closeDictionary();
    resetHints();
    dragging = false;
    lastTurn = 0;
    message.clear();
    unsetCursor();
    ++selectID;
    if (tab != next) {
        ++renderID;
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
    normal();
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

void Window::closeTab(int number) {
    if (number < 0 || number >= tabs.size()) return;
    const auto removed = tabs.takeAt(number);
    ++removed->query;
    save(removed);
    {
        QSignalBlocker block(tabBar);
        tabBar.removeTab(number);
    }
    const auto prefix = QString::number(removed->id) + '/';
    for (const auto &key : images.keys())
        if (key.startsWith(prefix)) images.remove(key);
    renderer.start([this, id = removed->id] { engines.remove(id); });

    if (tab == removed) {
        activate(tabs.isEmpty() ? std::make_shared<Tab>() : tabs[qMin(number, int(tabs.size()) - 1)]);
    } else {
        arrange();
        render();
    }
    openNext();
}
