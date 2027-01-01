#pragma once
#include "library.h"
#include "document.h"
#include <QtWidgets>
#include <atomic>

QFont readerFont();
class TagIndex;

// Retain the native tab model for accessibility and hit testing.
class DocumentBar final : public QTabBar {
  public:
    explicit DocumentBar(QWidget *parent);
    static constexpr int barHeight = 34, minTabWidth = 96;
    void revealCurrent();

  protected:
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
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
    void present(bool hasDocument, int tabCount);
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
    int tabCount = 0;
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
    Settings prefs;
    QSettings history;
    QTimer sessionDelay;
    bool sessionStarted = false;
    QString lastDocument;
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
    struct LibraryState {
        QString text, selectedPath;
        int first = 0, cursor = -1, anchor = -1;
    };
    struct Tab {
        const quint64 id;
        const QString path, password;
        bool isSearch() const { return id && path.isEmpty(); }
        LibraryState library;
        std::weak_ptr<Tab> opener;
        leaflet_Reader r{};
        bool needsOpen() const { return !path.isEmpty() && !r.pages; }
        QVector<int> back, forward;
        QMap<QString, int> marks;
        QVector<Chapter> chapters;
        bool chaptersReady = false;
        QHash<int, PageInfo> pages;
        Selection selection;
        QVector<Hit> hits;
        QHash<int, QPair<int, int>> hitRanges;
        int hit = -1;
        bool spread = false, scrolling = false;
        // The active layout lives in r. Swap these values when toggling layouts.
        int64_t otherZoom = 100, otherFitWidth = 0, otherX = 0;
        bool searching = false, pendingHit = false;
        std::atomic_uint query = 0;
        Tab(quint64 id = 0, QString path = {}, QString password = {})
            : id(id), path(std::move(path)), password(std::move(password)) {}
    };
    using TabPtr = std::shared_ptr<Tab>;
    struct OpenRequest {
        QString file;
        bool outline;
        TabPtr destination;
    };
    QQueue<OpenRequest> openQueue;
    QVector<TabPtr> tabs;
    TabPtr tab = std::make_shared<Tab>();
    quint64 nextID = 0;
    QWidget tabStrip{this};
    DocumentBar tabBar{&tabStrip};
    void setupTabs();
    void arrangeTabs();
    bool showBar() const;
    QRect viewport() const;
    void placeTab(const TabPtr &next, int index = -1);
    void newTab();
    void switchTab(int number);
    void cycleTabs(int step);
    void closeTab(int number);
    void closeCurrentTab();
    void openNext();
    void startOpen(OpenRequest request, QString secret = {});
    void readDocument(const QString &path, const QString &secret, bool outline, const TabPtr &destination);
    void activate(const TabPtr &next);
    void finishOpen(const TabPtr &next, int count, const TabPtr &destination);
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
    struct Tile {
        QRect rect, column, clip;
        std::shared_ptr<int> job;
        QSize size;
        QString key;
        QImage image;
        bool dark = false;
    };
    QMap<int, Tile> tiles, painted;
    bool missingRow = false;
    QSet<int> loading;
    void requestTile(int page, const leaflet_Reader &state, Tile &tile);
    void syncFrame();
    bool ensurePage(int page);
    int pageAt(QPoint point) const;
    bool activatePage(QPoint point);
    QSize frameSize;
    int framePage = 0;
    bool frameDark = false;
    QString requested;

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
    static constexpr int spreadGap = 1;
    int columnWidth() const { return tab->spread ? (width() - spreadGap) / 2 : width(); }
    double pinchRemainder = 0;
    bool event(QEvent *) override;
    QRect paper() const;
    QPointF position(QPointF point, int page = 0) const;
    int capacity() const;
    void save(const TabPtr &source);
    void restoreView(const TabPtr &source, int count, bool fromSession);
    void scheduleSessionSave();
    void saveSession();
    void openFile();
    void commandPalette();
    void runPaletteCommand(const QString &key);
    void downloadReference();
    void load(bool automatic = false);
    void tagBooks(unsigned id, TagIndex tags);
    void lights();
    void styleInterface();
    void notice(QString text, int duration = 3000);
    LibraryState libraryState() const;
    void list(Mode target, const LibraryState *restore = nullptr);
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
    void openLungCollapse(const QString &word);
    std::function<bool(const QUrl &)> launch = QDesktopServices::openUrl;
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
    void startSession(const QStringList &files = {});
    void open(QString file, QString secret = {}, bool showOutline = false);
    friend class Smoke;
    friend class ViewerBenchmark;
};
