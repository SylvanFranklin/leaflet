#pragma once
#include "library.h"
#include "document.h"
#include <QtWidgets>
#include <atomic>

QFont readerFont();
class TagIndex;

// Use the native tab model for accessibility, hit testing and overflow.
class DocumentBar final : public QTabBar {
  public:
    explicit DocumentBar(QWidget *parent);
    void append(const QString &path);
    static constexpr int barHeight = 34;

  protected:
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
};

// A transparent child covers the current view, including any live picker controls.
class DictionaryPanel : public QWidget {
  public:
    explicit DictionaryPanel(QWidget *parent);
    QLineEdit word{this};
    QTextEdit result{this};
    QRect box;
    void arrange();

  protected:
    void resizeEvent(QResizeEvent *) override { arrange(); }
    void paintEvent(QPaintEvent *) override;
};

// Shared layout and painting for commands, chapters and marks.
namespace Navigator {
constexpr int header = 52, row = 36, inset = 7;
int capacity(const QRect &area, int limit);
QRect box(const QRect &area, int count, int rows, int maxWidth);
QRect field(const QRect &box);
void drawPanel(QPainter &p, const QRect &box, const QPalette &colors, const QString &emptyText);
void drawRow(QPainter &p, const QRect &area, bool selected, QColor foreground, const QString &name,
             const QString &detail, int depth = 0);
} // namespace Navigator

class CommandPanel final : public QWidget {
  public:
    explicit CommandPanel(QWidget *parent);
    QLineEdit field{this};
    QListWidget results{this};
    QRect box;
    std::function<void(const QString &)> run;
    void present(bool hasDocument);
    void dismiss();

  protected:
    bool eventFilter(QObject *, QEvent *) override;
    void resizeEvent(QResizeEvent *) override { arrange(); }
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;

  private:
    QPointer<QWidget> previousFocus;
    QByteArray names;
    bool hasDocument = false;
    void arrange();
    void filter();
    void moveSelection(int step);
    void accept();
};

class Window : public QWidget {
    static constexpr int pickerInset = 12, pickerRow = 34, promptHeight = 36;
    QRect librarySearchBox() const;
    int pickerTop() const { return librarySearchBox().bottom() + 7; }
    enum Mode { Library, Contents, Marks, Reading, Search, Password };
    Mode mode = Library, origin = Library;
    QString configDir, pendingPath;
    bool pendingOutline = false;
    struct OpenRequest {
        QString file;
        bool outline;
    };
    QQueue<OpenRequest> openQueue;
    Settings prefs;
    QSettings history;
    QLineEdit input{this};
    QPushButton onlyPapers{"#paper", this}, onlyTypst{"#typst", this}, onlyOutline{"#outline", this};
    DictionaryPanel dictionary{this};
    CommandPanel commands{this};
    std::atomic_uint lookupID = 0;
    int filterTags = 0;
    bool tagging = false, librarySelectionMoved = false;
    QVector<Book> books;
    QVector<Chapter> rows;
    QByteArray catalog;
    QVector<int> matches;
    int selected = 0, first = 0;
    bool scanning = false, opening = false, dragging = false;
    QString message;
    QTimer toast, refresh, renderDelay;
    struct Hit {
        int page;
        QRectF box;
    };
    struct Tab {
        const quint64 id;
        const QString path, password;
        leaflet_Reader r{};
        QVector<int> back, forward;
        QMap<QString, int> marks;
        QVector<Chapter> chapters;
        bool chaptersReady = false;
        QHash<int, PageInfo> pages;
        Selection selection;
        QVector<Hit> hits;
        QHash<int, QPair<int, int>> hitRanges;
        int hit = -1, direction = 1;
        bool searching = false, pendingHit = false;
        std::atomic_uint query = 0;
        Tab(quint64 id = 0, QString path = {}, QString password = {})
            : id(id), path(std::move(path)), password(std::move(password)) {}
    };
    using TabPtr = std::shared_ptr<Tab>;
    QVector<TabPtr> tabs;
    TabPtr tab = std::make_shared<Tab>();
    quint64 nextID = 0;
    DocumentBar tabBar{this};
    QToolButton addButton{this};
    void setupTabs();
    void arrangeTabs();
    bool showBar() const;
    QRect viewport() const;
    void newTab();
    void switchTab(int number);
    void cycleTabs(int step);
    void closeTab(int number);
    void openNext();
    void activate(const TabPtr &next);
    void finishOpen(const TabPtr &next, int count);
    struct Hint {
        QString code;
        Link link;
    };
    QVector<Hint> hints;
    QString hintPrefix;
    bool previewMode = false;
    QImage preview;
    int previewPage = 0;
    void resetHints();
    void beginHints(bool peek);
    void follow(Link link, bool peek);
    void drawHints(QPainter &p);
    std::atomic_uint previewID = 0;
    QPointF anchor;
    QCache<QString, QImage> images;
    QImage frame;
    QRect frameClip;
    QSize frameSize;
    int framePage = 0;
    bool frameDark = false;
    QString requested;
    qint64 lastTurn = 0;
    // Only the serial renderer touches native handles. Share a bounded working
    // set across tabs, independent of how many files the user has open.
    QCache<quint64, Document> engines{3};
    Document *engine(const TabPtr &source);
    QThreadPool renderer, finder, files, tagger;
    std::atomic_uint index = 0, renderID = 0, selectID = 0;
    bool navigator() const { return mode == Contents || mode == Marks; }
    bool picker() const { return mode == Library || navigator(); }
    bool prompting() const { return mode > Reading; }
    bool libraryVisible() const { return mode == Library || (prompting() && origin == Library); }
    QRect navigatorBox() const;
    QRect promptBox() const;
    int indexAt(QPoint point) const;
    QRect paper() const;
    QPointF position(QPointF point) const;
    int capacity() const;
    void save(const TabPtr &source);
    void openFile();
    void commandPalette();
    void runPaletteCommand(const QString &key);
    void downloadReference();
    void load(bool automatic = false);
    void tagBooks(unsigned id, TagIndex tags);
    void lights();
    void styleInterface();
    void notice(QString text, int duration = 3000);
    void list(Mode target);
    void filter(bool keepSelection = false);
    void choose(bool showOutline = false);
    void normal();
    void prompt(Mode target);
    void accept();
    void escape();
    void action(QString key);
    void jump(int page, bool record = true);
    void changed(int old);
    void render();
    void search(QString needle);
    void focusHit(int n);
    void select(QPointF point, bool word);
    void define(QString word);
    void closeDictionary();
    void help();
    void drawPicker(QPainter &p);
    void drawPage(QPainter &p);
    void drawNavigator(QPainter &p);
    void drawPrompt(QPainter &p);
    void arrange();

  protected:
    bool eventFilter(QObject *, QEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;
    void changeEvent(QEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;

  public:
    Window();
    ~Window();
    void open(QString file, QString secret = {}, bool showOutline = false);
    friend class Smoke;
    friend class ViewerBenchmark;
};
