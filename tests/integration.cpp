#include "window.h"
#include <QTest>
#include <QPdfWriter>
#include <stdexcept>
#ifdef Q_OS_MACOS
bool checkLights(QWidget *widget, bool visible);
#endif
#define CHECK(x) do { if(!(x)) qFatal("Failed at line %d: %s",__LINE__,#x); } while(0)
#define WAIT(x) CHECK(QTest::qWaitFor([&]{return (x);},10000))

static void put(QString path,QByteArray text) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly));
    CHECK(f.write(text)==text.size());
}
static void makePdf(QString path) {
    QPdfWriter out(path);
    out.setResolution(72);
    QPainter p(&out);
    p.setFont(QFont("Arial",18));
    for(int i=1;i<=5;i++) {
        if(i>1) CHECK(out.newPage());
        p.drawText(65,90,QString("A field guide to trees · %1").arg(i));
        if(i==3) p.drawText(80,705,"maple");
    }
}

class Smoke {
public:
    static void run(QString root) {
        auto base=root+"/Books";
        auto path=base+"/Forest.PDF";
        put(base+"/sub/Distant.pdf","sample");
        put(base+"/.hidden/no.pdf","sample");
        put(base+"/node_modules/x/no.pdf","sample");
        put(base+"/excluded/no.pdf","sample");
        put(base+"/node_modules_notes/Field.pdf","sample");
        CHECK(QFile::link(base+"/node_modules/x",root+"/alias"));
        makePdf(path);
        put(root+"/raymarch/config.toml",("[extensions.pdf]\npaths=['"+base+"','"+base+"/sub','"+base+"/node_modules/x','"+root+"/alias']\nexclude=['excluded']").toUtf8());
        put(root+"/leaflet/config.toml","[reader]\ntraffic_lights=false\nscroll_step=80\n[keys]\nx='J'");
        auto settings=Settings::load(root);
        CHECK(settings.warning.isEmpty() && settings.roots.size()==4 && settings.step==80);
        auto books=scan(settings);
        CHECK(books.size()==3);
        CHECK(ranked(QByteArray("first\0forest\0",13),2,"FoR")==QVector<int>{1});
        put(root+"/dict.tsv","maple\ta tree\n");
        CHECK(lookup("Maple",root+"/dict.tsv")=="a tree");
        Pdf doc(path);
        CHECK(doc.count==5);
        auto size=doc.info(1).size.toSize();
        auto page=doc.render(1,size,QRect({},size),false);
        CHECK(!page.isNull());
        QRect clip(62,70,170,60);
        auto part=doc.render(1,size,clip,false);
        CHECK(part==page.copy(clip));
        auto inverted=doc.render(1,size,clip,true);
        part.invertPixels();
        CHECK(part==inverted);
        auto boxes=doc.find(3,"maple");
        CHECK(boxes.size()==1);
        auto center=boxes[0].center();
        CHECK(doc.select(3,center,center,true).text.contains("maple"));
        {
            Window w;
            w.show();
            WAIT(!w.scanning && w.matches.size()==3);
            w.grab().save("dashboard.png");
#ifdef Q_OS_MACOS
            if(qApp->platformName()=="cocoa") {
                CHECK(checkLights(&w,false));
                w.action(":lights");
                CHECK(checkLights(&w,true));
                w.action(":lights");
            }
#endif
            QTest::keyClicks(&w.input,"frst");
            CHECK(w.matches.size()==1);
            QTest::keyClick(&w.input,Qt::Key_Return);
            WAIT(w.framePage==1 && !w.frame.isNull());
            CHECK(w.r.pages==5 && w.r.step==80);
            w.grab().save("reader.png");
            QTest::keyClicks(&w,"xmaG");
            CHECK(w.r.page==5 && w.marks["a"]==2);
            QTest::keyClicks(&w,"'a");
            CHECK(w.r.page==2);
            QTest::keyClicks(&w,"gg");
            CHECK(w.r.page==1);
            w.action(":zoom 250");
            w.action("/");
            QTest::keyClicks(&w.input,"maple");
            QTest::keyClick(&w.input,Qt::Key_Return);
            WAIT(!w.searching && w.framePage==3 && w.hit==0);
            CHECK(w.r.y>0);
            w.action("d");
            WAIT(w.frameDark);
            w.grab().save("dark.png");
            for(int i=0;i<32;i++) { w.action("G"); w.action("gg"); }
            w.action(":4");
            WAIT(w.framePage==4 && w.frameDark);
            w.action("o");
            CHECK(w.matches.size()==3);
            w.escape();
            CHECK(w.mode==Window::Reading);
        }
        {
            Window w;
            w.open(path);
            WAIT(w.framePage==4);
            CHECK(w.marks["a"]==2);
            w.open(root+"/missing.pdf");
            CHECK(w.framePage==4 && !w.message.isEmpty());
        }
    }
};
int main(int argc,char **argv) {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    qputenv("XDG_CONFIG_HOME",tmp.path().toUtf8());
    QApplication app(argc,argv);
    Smoke::run(tmp.path());
}
