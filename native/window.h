#pragma once
#include "library.h"
#include "document.h"
#include <QtWidgets>
#include <atomic>

QFont readerFont();
class TagIndex;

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

class Window : public QWidget {
    static constexpr int pickerInset = 12, pickerSearch = 50, pickerSearchHeight = 40;
    static constexpr int pickerTop = pickerSearch + pickerSearchHeight + 28, pickerRow = 34,
                         pickerFooter = 36;
    static constexpr int navigatorHeader = 52, navigatorRow = 36, navigatorInset = 7;
    enum Mode { Library, Contents, Marks, Reading, Search, Password };
    Mode mode = Library, origin = Library;
    QString configDir, path, password, pendingPath, queuedFile;
    bool pendingOutline = false, queuedOutline = false;
    Settings prefs;
    leaflet_Reader r{};
    QSettings history;
    QLineEdit input{this};
    QPushButton onlyPapers{"#paper", this}, onlyTypst{"#typst", this}, onlyOutline{"#outline", this};
    DictionaryPanel dictionary{this};
    std::atomic_uint lookupID = 0;
    int filterTags = 0;
    bool tagging = false;
    QPixmap logo{":/assets/leaflet.png"};
    QVector<Book> books;
    QVector<Chapter> chapters, rows;
    QByteArray catalog;
    QVector<int> matches;
    int selected = 0, first = 0;
    bool scanning = false, opening = false, searching = false, dragging = false;
    bool chaptersReady = false;
    QString message;
    QTimer toast, refresh, renderDelay;
    QVector<int> back, forward;
    QMap<QString, int> marks;
    struct Hit {
        int page;
        QRectF box;
    };
    QVector<Hit> hits;
    QHash<int, QPair<int, int>> hitRanges;
    int hit = -1;
    Selection selection;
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
    QHash<int, PageInfo> pages;
    QCache<QString, QImage> images;
    QImage frame;
    QRect frameClip;
    QSize frameSize;
    int framePage = 0;
    bool frameDark = false;
    QString requested;
    int direction = 1;
    qint64 lastTurn = 0;
    // Only the render worker owns this document. Search has an independent context.
    std::unique_ptr<Document> document;
    QThreadPool renderer, finder, files, tagger;
    std::atomic_uint generation = 0, query = 0, index = 0, renderID = 0, selectID = 0;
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
    void save();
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
