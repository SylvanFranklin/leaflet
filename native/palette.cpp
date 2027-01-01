#include "window.h"

namespace {
enum class Scope { Global, Tab, MultipleTabs, Document };
struct Entry {
    QString label, key;
    Scope scope = Scope::Document;
};
const QVector<Entry> entries{
    {"Download reference paper…", "download", Scope::Global},
    {"Open PDF or DjVu file…", "file", Scope::Global},
    {"Search library", "o", Scope::Global},
    {"New Search tab", ":tabnew", Scope::Global},
    {"Close tab", ":tabclose", Scope::Tab},
    {"Next tab", ":tabnext", Scope::MultipleTabs},
    {"Previous tab", ":tabprevious", Scope::MultipleTabs},
    {"Browse papers", "papers", Scope::Global},
    {"Browse textbooks", "textbooks", Scope::Global},
    {"Go to page…", "page"},
    {"Table of contents · chapters", "t"},
    {"Show bookmarks", "M"},
    {"Set bookmark…", "mark"},
    {"Recall bookmark…", "recall"},
    {"Search document", "/"},
    {"Next search result", "n"},
    {"Previous search result", "N"},
    {"Define selection or word", ":define", Scope::Global},
    {"Open Lung Collapse", "D", Scope::Global},
    {"Copy selection", "y"},
    {"Follow link", "f"},
    {"Preview link", "p"},
    {"Document information", "C-g"},
    {"Next chapter", "]"},
    {"Previous chapter", "["},
    {"Jump back", "C-o"},
    {"Jump forward", "C-i"},
    {"First page", "gg"},
    {"Last page", "G"},
    {"Next page", "Right"},
    {"Previous page", "Left"},
    {"Fit page", "S"},
    {"Fit width", "s"},
    {"Set zoom percentage…", "zoom"},
    {"Zoom in", "+"},
    {"Zoom out", "-"},
    {"Center page", "zz"},
    {"Top of page", "0"},
    {"Scroll up", "k"},
    {"Scroll down", "j"},
    {"Scroll left", "h"},
    {"Scroll right", "l"},
    {"Half page up", "C-u"},
    {"Half page down", "C-d"},
    {"Toggle dark pages", ":dark", Scope::Global},
    {"Use original page colors (light)", ":set light", Scope::Global},
    {"Use inverted page colors (dark)", ":set dark", Scope::Global},
    {"Toggle fullscreen", "F", Scope::Global},
    {"Toggle window buttons", ":lights", Scope::Global},
    {"Open preferences", ":config", Scope::Global},
    {"Reload preferences", ":reload", Scope::Global},
    {"Rescan library", ":rescan", Scope::Global},
    {"Keyboard shortcuts and help", "?", Scope::Global},
    {"Quit Leaflet", "q", Scope::Global},
};

class CommandRow final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override {
        return {0, Navigator::row};
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        auto group = index.flags() & Qt::ItemIsEnabled ? QPalette::Active : QPalette::Disabled;
        Navigator::drawRow(*p, option.rect, option.state & QStyle::State_Selected,
                           option.palette.color(group, QPalette::Text), index.data().toString(),
                           index.data(Qt::UserRole + 1).toString());
    }
};

QString binding(const QString &key) {
    const auto native = [](const char *s) { return QKeySequence(s).toString(QKeySequence::NativeText); };
    if (key == "download") return native("Ctrl+Shift+D");
    if (key == "file") return native("Ctrl+O");
    if (key == ":tabnew") return native("Ctrl+T");
    if (key == ":tabclose") return native("Ctrl+W");
    if (key == ":tabnext") return "gt";
    if (key == ":tabprevious") return "gT";
    if (key == ":dark") return "I";
    if (key == "mark") return "m…";
    if (key == "recall") return "'…";
    if (key.startsWith("C-")) return "Ctrl-" + key.mid(2);
    return key.size() <= 2 ? key : QString();
}
} // namespace

CommandPanel::CommandPanel(QWidget *parent) : QWidget(parent) {
    hide();
    setObjectName("commands");
    setAccessibleName("Leaflet commands");
    setAttribute(Qt::WA_NoMousePropagation);
    setCursor(Qt::ArrowCursor);
    auto face = readerFont();
    face.setPixelSize(15);
    field.setFont(face);
    field.setFrame(false);
    field.setAccessibleName("Search commands");
    field.setPlaceholderText("Search commands…");
    field.setAttribute(Qt::WA_MacShowFocusRect, false);
    field.installEventFilter(this);
    results.setAccessibleName("Commands");
    results.setFrameShape(QFrame::NoFrame);
    results.setFocusPolicy(Qt::NoFocus);
    results.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results.setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
    results.setUniformItemSizes(true);
    results.setItemDelegate(new CommandRow(&results));
    for (const auto &entry : entries) {
        names += entry.label.toCaseFolded().toUtf8();
        names += '\0';
    }
    connect(&field, &QLineEdit::textChanged, this, &CommandPanel::filter);
    connect(&results, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (item == results.currentItem()) accept();
    });
}

void CommandPanel::present(bool available, int tabs) {
    previousFocus = parentWidget()->focusWidget();
    hasDocument = available;
    tabCount = tabs;
    {
        QSignalBlocker block(field);
        field.clear();
    }
    filter();
    raise();
    show();
    field.setFocus();
}

void CommandPanel::dismiss() {
    if (isHidden()) return;
    hide();
    if (previousFocus && previousFocus->isVisible()) previousFocus->setFocus();
    previousFocus.clear();
}

void CommandPanel::filter() {
    results.clear();
    for (int index : ranked(names, entries.size(), field.text())) {
        const auto &entry = entries[index];
        auto item = new QListWidgetItem(entry.label, &results);
        item->setData(Qt::UserRole, entry.key);
        item->setData(Qt::UserRole + 1, binding(entry.key));
        if (entry.scope == Scope::Document && !hasDocument) {
            item->setFlags(Qt::NoItemFlags);
            item->setToolTip("Open a document first");
        } else if ((entry.scope == Scope::Tab && !tabCount) ||
                   (entry.scope == Scope::MultipleTabs && tabCount < 2)) {
            item->setFlags(Qt::NoItemFlags);
            item->setToolTip("Open another tab first");
        } else if (results.currentRow() < 0)
            results.setCurrentItem(item);
    }
    arrange();
    results.scrollToTop();
}

void CommandPanel::arrange() {
    box = Navigator::box(rect(), results.count(), Navigator::capacity(rect(), 13), 720);
    field.setGeometry(Navigator::field(box));
    results.setGeometry(
        box.adjusted(Navigator::inset, Navigator::header, -Navigator::inset, -Navigator::inset));
    results.setVisible(results.count() > 0);
    if (results.currentItem()) results.scrollToItem(results.currentItem());
    update();
}

void CommandPanel::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    Navigator::drawPanel(p, box, palette(), results.count() ? QString() : "No matching commands");
}

void CommandPanel::moveSelection(int step) {
    int row = results.currentRow();
    for (int i = 0; i < results.count(); ++i) {
        row = (row + step + results.count()) % results.count();
        if (results.item(row)->flags() & Qt::ItemIsEnabled) {
            results.setCurrentRow(row);
            return;
        }
    }
}

void CommandPanel::accept() {
    auto item = results.currentItem();
    if (!item || !(item->flags() & Qt::ItemIsEnabled)) return;
    const auto key = item->data(Qt::UserRole).toString();
    dismiss();
    run(key);
}

bool CommandPanel::eventFilter(QObject *obj, QEvent *event) {
    if (obj != &field || event->type() != QEvent::KeyPress) return QWidget::eventFilter(obj, event);
    auto k = static_cast<QKeyEvent *>(event);
    const auto key = k->key();
    const bool ctrl = k->modifiers() == Qt::ControlModifier || k->modifiers() == Qt::MetaModifier;
    if (key == Qt::Key_Escape || (ctrl && key == Qt::Key_BracketLeft))
        dismiss();
    else if (key == Qt::Key_Down || key == Qt::Key_Tab || (ctrl && key == Qt::Key_N))
        moveSelection(1);
    else if (key == Qt::Key_Up || key == Qt::Key_Backtab || (ctrl && key == Qt::Key_P))
        moveSelection(-1);
    else if (key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
        const int step = key == Qt::Key_PageDown ? 1 : -1;
        for (int i = 0; i < results.height() / Navigator::row; ++i)
            moveSelection(step);
    } else if (key == Qt::Key_Enter || key == Qt::Key_Return)
        accept();
    else
        return QWidget::eventFilter(obj, event);
    return true;
}

void CommandPanel::mousePressEvent(QMouseEvent *event) {
    if (!box.contains(event->pos()))
        dismiss();
    else
        field.setFocus();
}

void CommandPanel::wheelEvent(QWheelEvent *event) {
    event->accept();
}

void Window::commandPalette() {
    if (opening || mode == Password) return;
    if (!commands.isHidden()) return commands.dismiss();
    dragging = false;
    commands.setGeometry(viewport());
    commands.present(!tab->path.isEmpty(), tabs.size());
}

void Window::runPaletteCommand(const QString &key) {
    if (!dictionary.isHidden()) closeDictionary();
    tab->r.prefix = tab->r.count = 0;
    if (key == "download") {
        downloadReference();
        return;
    }
    if (key == "file") {
        openFile();
        return;
    }
    if (key == "papers" || key == "textbooks") {
        list(Library);
        input.setText("@" + key + " ");
        return;
    }
    if (key == "page" || key == "zoom") {
        bool ok;
        bool page = key == "page";
        int value =
            QInputDialog::getInt(this, "Leaflet", page ? "Page" : "Zoom (%)",
                                 page ? tab->r.page : tab->r.zoom, 1, page ? tab->r.pages : 800, 1, &ok);
        if (ok) {
            normal();
            action((page ? ":" : ":zoom ") + QString::number(value));
        }
        return;
    }
    if (key == "mark" || key == "recall") {
        auto name = QInputDialog::getText(this, "Bookmark", "Letter or number");
        if (name.size() == 1 && name[0].isLetterOrNumber()) {
            normal();
            action(key == "mark" ? "m" : "'");
            action(name);
        }
        return;
    }
    const bool pageColors = key == ":dark" || key == ":set dark" || key == ":set light";
    if (!tab->path.isEmpty() && mode != Reading && key != "o" && !pageColors) normal();
    resetHints();
    if (key == "gg" || key == "zz") {
        action(key.left(1));
        action(key.left(1));
    } else
        action(key);
}
