#include "window.h"

namespace {
class PaletteField final : public QLineEdit {
  public:
    using QLineEdit::QLineEdit;
    std::function<void(int)> moveSelection;

  protected:
    void keyPressEvent(QKeyEvent *event) override {
        const auto mods = event->modifiers();
        const auto key = event->key();
        // On macOS Qt maps physical Control to Meta and Command to Control.
        const bool control = mods == Qt::ControlModifier || mods == Qt::MetaModifier;
        if (control && (key == Qt::Key_N || key == Qt::Key_P)) {
            moveSelection(key == Qt::Key_N ? 1 : -1);
            return;
        }
        QLineEdit::keyPressEvent(event);
    }
};

struct Entry {
    QString label, key;
    bool document = true;
};
const QVector<Entry> entries{
    {"Download reference paper…", "download", false},
    {"Open PDF or DjVu file…", "file", false},
    {"Search library", "o", false},
    {"New tab…", ":tabnew", false},
    {"Close tab", ":tabclose"},
    {"Next tab", ":tabnext"},
    {"Previous tab", ":tabprevious"},
    {"Browse papers", "papers", false},
    {"Browse textbooks", "textbooks", false},
    {"Go to page…", "page"},
    {"Table of contents · chapters", "t"},
    {"Show bookmarks", "M"},
    {"Set bookmark…", "mark"},
    {"Recall bookmark…", "recall"},
    {"Search document", "/"},
    {"Next search result", "n"},
    {"Previous search result", "N"},
    {"Define selection or word", "D", false},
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
    {"Next page", "J"},
    {"Previous page", "K"},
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
    {"Toggle dark pages", ":dark", false},
    {"Use original page colors (light)", ":set light", false},
    {"Use inverted page colors (dark)", ":set dark", false},
    {"Toggle fullscreen", "F", false},
    {"Toggle window buttons", ":lights", false},
    {"Open preferences", ":config", false},
    {"Reload preferences", ":reload", false},
    {"Rescan library", ":rescan", false},
    {"Keyboard shortcuts and help", "?", false},
    {"Quit Leaflet", "q", false},
};
} // namespace

void Window::commandPalette() {
    if (opening || mode == Password) return;
    auto dialog = new QDialog(this, Qt::Dialog | Qt::FramelessWindowHint);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("commands");
    dialog->setWindowTitle("Leaflet commands");
    dialog->setPalette(palette());
    dialog->setFont(readerFont());
    dialog->setStyleSheet("QDialog#commands { border: 1px solid #806470; }"
                          "QLineEdit, QListWidget { border: none; }"
                          "QListWidget::item { padding: 8px; border-radius: 5px; }"
                          "QListWidget::item:selected { background: #a8143e; color: white; }");
    auto layout = new QVBoxLayout(dialog);
    auto field = new PaletteField(dialog);
    field->setPlaceholderText("Search commands…");
    field->setClearButtonEnabled(true);
    field->setMinimumHeight(40);
    field->setAttribute(Qt::WA_MacShowFocusRect, false);
    auto list = new QListWidget(dialog);
    list->setFocusPolicy(Qt::NoFocus);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto status = new QLabel(dialog);
    layout->addWidget(field);
    layout->addWidget(list);
    layout->addWidget(status);
    QByteArray names;
    for (const auto &entry : entries) {
        names += entry.label.toCaseFolded().toUtf8();
        names += '\0';
    }
    auto filter = [this, names, list, status](QString text) {
        list->clear();
        for (int index : ranked(names, entries.size(), text)) {
            const auto &entry = entries[index];
            auto item = new QListWidgetItem(entry.label, list);
            item->setData(Qt::UserRole, entry.key);
            if (entry.document && tab->path.isEmpty()) {
                item->setFlags(Qt::NoItemFlags);
                item->setText(entry.label + "   ·   Open a document first");
            } else if (list->currentRow() < 0)
                list->setCurrentItem(item);
        }
        status->setText(list->count()
                            ? QString(" %1    ↑ ↓ or Ctrl-N/P    ↵ Run    Esc Close").arg(list->count())
                            : " No matching commands");
    };
    connect(field, &QLineEdit::textChanged, dialog, filter);
    filter("");
    auto move = [list](int step) {
        if (!list->count()) return;
        int row = list->currentRow();
        for (int i = 0; i < list->count(); ++i) {
            row = (row + step + list->count()) % list->count();
            if (list->item(row)->flags() & Qt::ItemIsEnabled) {
                list->setCurrentRow(row);
                return;
            }
        }
    };
    field->moveSelection = move;
    for (auto key : {"Up", "Down"}) {
        auto binding = new QShortcut(QKeySequence(key), dialog);
        connect(binding, &QShortcut::activated, dialog, [move, key] { move(QString(key) == "Up" ? -1 : 1); });
    }
    auto run = [this, dialog, list] {
        auto item = list->currentItem();
        if (!item || !(item->flags() & Qt::ItemIsEnabled)) return;
        QString key = item->data(Qt::UserRole).toString();
        dialog->accept();
        runPaletteCommand(key);
    };
    connect(field, &QLineEdit::returnPressed, dialog, run);
    connect(list, &QListWidget::itemClicked, dialog, run);
    connect(new QShortcut(QKeySequence("Ctrl+K"), dialog), &QShortcut::activated, dialog, &QDialog::reject);
    dialog->resize(qMin(width() - 36, 560), qMin(height() - 36, 468));
    dialog->move(mapToGlobal(rect().center()) - dialog->rect().center());
    // AppKit restores the standard window buttons when a sheet closes.
    connect(dialog, &QDialog::finished, this, &Window::lights);
    dialog->open();
    field->setFocus();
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
