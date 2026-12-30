#include "window.h"
#include <cmath>

static QString directory() {
    return qEnvironmentVariable("XDG_CONFIG_HOME",QDir::homePath()+"/.config");
}
static QString identity(const QString &path) {
    return QUrl::toPercentEncoding(QFileInfo(path).canonicalFilePath());
}
Window::Window():configDir(directory()),history(configDir+"/leaflet/state.ini",QSettings::IniFormat) {
    setWindowTitle("Leaflet");
    setWindowIcon(QIcon(logo));
    setMinimumSize(490,360);
    resize(960,760);
    setAcceptDrops(true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    renderer.setMaxThreadCount(1);
    renderer.setExpiryTimeout(-1);
    finder.setMaxThreadCount(1);
    files.setMaxThreadCount(1);
    input.installEventFilter(this);
    connect(&input,&QLineEdit::textChanged,this,[this]{ if(picker()) filter(); });
    connect(&input,&QLineEdit::returnPressed,this,[this]{ accept(); });
    toast.setSingleShot(true);
    connect(&toast,&QTimer::timeout,this,[this]{ message.clear(); update(); });
    renderDelay.setSingleShot(true);
    connect(&renderDelay,&QTimer::timeout,this,&Window::render);
    load();
    list(Library);
    connect(&refresh,&QTimer::timeout,this,[this]{
        if(mode==Library && isActiveWindow() && !scanning && input.text().isEmpty()) load();
    });
    refresh.start(120000);
}
Window::~Window() {
    save();
    ++generation; ++query; ++index; ++renderID; ++selectID;
    renderer.clear(); files.clear(); finder.clear();
    renderer.start([this]{pdf.reset();});
    renderer.waitForDone(); files.waitForDone(); finder.waitForDone();
}

void Window::save() {
    if(path.isEmpty()) return;
    history.beginGroup(identity(path));
    history.setValue("page",int(r.page));
    history.beginGroup("marks");
    for(auto it=marks.begin();it!=marks.end();++it) history.setValue(it.key(),it.value());
    history.endGroup(); history.endGroup();
    history.sync();
}

void Window::load() {
    auto s=Settings::load(configDir);
    if(!s.warning.isEmpty()) notice(s.warning);
    if(index==0 || sender()!=&refresh) {
        prefs=s;
        r.step=prefs.step;
        r.fit_width=prefs.width;
        r.zoom=prefs.zoom;
        images.setMaxCost(prefs.cache*1024);
        theme(); lights();
    }
    scanning=true;
    auto id=++index;
    files.clear();
    files.start([this,id,s]{
        auto result=scan(s);
        QMetaObject::invokeMethod(this,[this,id,result=std::move(result)]{
            if(index!=id) return;
            scanning=false;
            books=result;
            if(mode==Library) {
                auto q=input.text();
                list(Library);
                input.setText(q);
            }
        });
    });
}
void Window::notice(QString text) {
    message=text;
    toast.start(4500);
    update();
}

void Window::open(QString file,QString secret) {
    if(file.startsWith("~/")) file.replace(0,1,QDir::homePath());
    file=QFileInfo(file).absoluteFilePath();
    if(!QFileInfo(file).isFile()) { notice("File unavailable · "+file); return; }
    save();
    opening=true;
    pendingPath=file;
    ++renderID; ++query; ++selectID;
    searching=false;
    requested.clear();
    auto id=++generation;
    update();
    renderer.start([this,id,file,secret]{
        if(generation!=id) return;
        auto next=std::make_unique<Pdf>(file,secret);
        auto error=next->error;
        auto locked=next->locked;
        int count=next->count;
        if(generation!=id) return;
        if(error.isEmpty()) pdf=std::move(next);
        QMetaObject::invokeMethod(this,[this,id,error,locked,file,secret,count]{
            if(generation!=id) return;
            opening=false;
            if(locked) { prompt(Password); if(!secret.isEmpty()) notice("Incorrect password"); return; }
            if(!error.isEmpty()) { notice(error); render(); return; }
            path=file; password=secret;
            marks.clear(); back.clear(); forward.clear(); chapters.clear();
            hits.clear(); hit=-1; selection={}; frame={}; framePage=0;
            pages.clear(); images.clear(); requested.clear();
            r={}; r.pages=count; r.zoom=prefs.zoom; r.step=prefs.step; r.fit_width=prefs.width;
            history.beginGroup(identity(path));
            r.page=qBound(1,history.value("page",1).toInt(),count);
            history.beginGroup("marks");
            for(auto k:history.childKeys()) marks.insert(k,history.value(k).toInt());
            history.endGroup(); history.endGroup();
            message.clear();
            normal();
            renderer.start([this,id]{
                if(id!=generation || !pdf) return;
                auto items=pdf->chapters();
                QMetaObject::invokeMethod(this,[this,id,items]{
                    if(id==generation) { chapters=items; if(mode==Contents) list(Contents); }
                });
            });
        });
    });
}

QRect Window::paper() const {
    return {int(std::max<int64_t>(0,(r.width-r.paper_w)/2)-r.x),
            int(std::max<int64_t>(0,(r.height-r.paper_h)/2)-r.y),int(r.paper_w),int(r.paper_h)};
}
QPointF Window::position(QPointF point) const {
    auto delta=point-paper().topLeft();
    auto size=pages.value(r.page).size;
    return {delta.x()*size.width()/qMax(1,paper().width()),delta.y()*size.height()/qMax(1,paper().height())};
}
static QString cacheKey(int page,const leaflet_Raster &a,bool dark) {
    return QString("%1/%2/%3/%4/%5/%6/%7/%8").arg(page).arg(a.width).arg(a.height)
        .arg(a.left).arg(a.top).arg(a.right).arg(a.bottom).arg(dark);
}
static QRect region(const leaflet_Raster &a) {
    return {int(a.left),int(a.top),int(a.right-a.left),int(a.bottom-a.top)};
}

void Window::render() {
    if(path.isEmpty() || opening || picker()) return;
    r.width=width(); r.height=height()-32;
    auto page=int(r.page);
    auto id=generation.load();
    if(!pages.contains(page)) {
        auto token="info"+QString::number(page);
        if(requested==token) return;
        requested=token;
        auto seq=++renderID;
        renderer.start([this,page,id,seq]{
            if(id!=generation || seq!=renderID) return;
            auto meta=pdf->info(page);
            QMetaObject::invokeMethod(this,[this,page,id,meta]{
                if(id!=generation) return;
                pages.insert(page,meta);
                if(r.page==page) {
                    if(hit>=0 && hit<hits.size() && hits[hit].page==page) focusHit(hit);
                    else render();
                }
            });
        },1);
        return;
    }
    auto size=pages.value(page).size;
    if(!size.isValid() || size.isEmpty() || !std::isfinite(size.width()+size.height())) {
        notice("Invalid page dimensions"); return;
    }
    leaf_layout(&r,size.width(),size.height());
    auto ratio=devicePixelRatioF();
    auto a=leaf_raster(&r,ratio);
    bool dark=prefs.dark;
    auto key=cacheKey(page,a,dark);
    update();
    if(requested==key) return;
    requested=key;
    auto seq=++renderID;
    auto showFrame=[this,page,a,dark](const QImage &image){
        frame=image; framePage=page; frameDark=dark;
        frameSize={int(a.width),int(a.height)}; frameClip=region(a); update();
    };
    if(auto cached=images.object(key)) showFrame(*cached);
    else {
        renderer.start([this,id,seq,page,a,key,dark,showFrame]{
            if(id!=generation || seq!=renderID) return;
            auto image=pdf->render(page,QSize(a.width,a.height),region(a),dark);
            auto error=pdf->error;
            QMetaObject::invokeMethod(this,[this,id,seq,image,key,error,showFrame]{
                if(id!=generation || seq!=renderID) return;
                if(image.isNull()) { notice(error.isEmpty()?"Cannot render page":error); return; }
                showFrame(image);
                images.insert(key,new QImage(image),int(image.sizeInBytes()/1024)+1);
            });
        },1);
    }
    // Prefetch one neighbor in the direction of travel, at its own aspect ratio.
    int next=page+direction;
    if(next<1 || next>r.pages || r.zoom>150) return;
    auto state=r;
    state.x=state.y=0;
    if(pages.contains(next)) {
        auto sz=pages.value(next).size;
        if(sz.isEmpty()) return;
        leaf_layout(&state,sz.width(),sz.height());
        if(images.contains(cacheKey(next,leaf_raster(&state,ratio),dark))) return;
    }
    renderer.start([this,id,seq,next,state,ratio,dark]() mutable {
        if(id!=generation || seq!=renderID) return;
        auto meta=pdf->info(next);
        if(meta.size.isEmpty() || !std::isfinite(meta.size.width()+meta.size.height())) return;
        leaf_layout(&state,meta.size.width(),meta.size.height());
        auto plan=leaf_raster(&state,ratio);
        if(seq!=renderID || region(plan).size()!=QSize(plan.width,plan.height)) return;
        auto image=pdf->render(next,QSize(plan.width,plan.height),region(plan),dark);
        auto key=cacheKey(next,plan,dark);
        QMetaObject::invokeMethod(this,[this,id,next,meta,image,key]{
            if(id!=generation || image.isNull()) return;
            pages.insert(next,meta);
            images.insert(key,new QImage(image),int(image.sizeInBytes()/1024)+1);
        });
    },-1);
}

void Window::changed(int old) {
    if(r.page!=old) {
        direction=r.page>old?1:-1;
        ++selectID; selection={};
        dragging=false;
    }
    render();
    update();
}
void Window::jump(int page,bool record) {
    int old=r.page;
    r.page=qBound(1,page,int(r.pages));
    if(record && old!=r.page) { back<<old; forward.clear(); }
    r.x=r.y=0;
    changed(old);
}

void Window::search(QString needle) {
    if(path.isEmpty() || needle.isEmpty()) return;
    auto id=++query;
    searching=true;
    hits.clear(); hit=-1;
    finder.clear();
    finder.start([this,id,needle,file=path,secret=password,start=int(r.page)]{
        Pdf document(file,secret);
        for(int i=0;i<document.count && id==query;i++) {
            int page=(start+i-1)%document.count+1;
            auto results=document.find(page,needle);
            if(results.isEmpty()) continue;
            QMetaObject::invokeMethod(this,[this,page,id,results]{
                if(id!=query) return;
                bool firstHit=hits.isEmpty();
                for(auto box:results) hits.append({page,box});
                if(firstHit) focusHit(0);
                update();
            });
        }
        QMetaObject::invokeMethod(this,[this,id,error=document.error]{
            if(id!=query) return;
            searching=false;
            if(hits.isEmpty()) notice(error.isEmpty()?"No matches":error);
            update();
        });
    });
}
void Window::focusHit(int n) {
    if(hits.isEmpty()) return;
    hit=(n+hits.size())%hits.size();
    auto h=hits[hit];
    jump(h.page);
    if(!pages.contains(h.page)) return;
    auto size=pages.value(h.page).size;
    if(size.isEmpty()) return;
    r.y=qMax(0,int(h.box.center().y()*r.paper_h/size.height()-r.height/2));
    r.x=qMax(0,int(h.box.center().x()*r.paper_w/size.width()-r.width/2));
    render();
}

void Window::select(QPointF point,bool word) {
    auto id=++selectID;
    renderer.start([this,id,page=int(r.page),from=anchor,point,word]{
        if(id!=selectID) return;
        auto result=pdf->select(page,from,point,word);
        QMetaObject::invokeMethod(this,[this,id,result]{
            if(id==selectID) { selection=result; update(); }
        });
    },2);
}

void Window::define(QString word) {
    if(word.trimmed().isEmpty()) { prompt(Define); return; }
    auto dict=prefs.dictionary;
    files.start([this,word,dict]{
        auto text=lookup(word,dict);
        QMetaObject::invokeMethod(this,[this,word,text]{
            auto dialog=new QDialog(this);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->setWindowTitle("Dictionary");
            auto layout=new QVBoxLayout(dialog);
            auto title=new QLabel(word,dialog);
            title->setTextFormat(Qt::PlainText);
            auto f=font(); f.setPointSize(20); f.setBold(true); title->setFont(f);
            layout->addWidget(title);
            auto body=new QTextEdit(dialog);
            body->setReadOnly(true);
            body->setPlainText(text.isEmpty()?"No local definition found. Try a different form or configure a dictionary in config.toml.":text);
            layout->addWidget(body);
            dialog->resize(460,310);
            dialog->show();
        });
    },1);
}

int Window::capacity() const { return qMax(1,(height()-248)/56); }
void Window::filter() {
    matches=ranked(catalog,rows.size(),input.text());
    first=selected=0;
    update();
}
void Window::list(Mode target) {
    mode=target;
    rows.clear();
    if(target==Library) for(const auto &b:std::as_const(books)) rows.append({b.name,0});
    else if(target==Contents) rows=chapters;
    else for(auto i=marks.begin();i!=marks.end();++i) rows.append({"Mark "+i.key(),i.value()});
    catalog.clear();
    for(auto &item:std::as_const(rows)) {
        catalog+=item.title.normalized(QString::NormalizationForm_C).toCaseFolded().toUtf8();
        catalog+='\0';
    }
    input.clear();
    input.setEchoMode(QLineEdit::Normal);
    input.setPlaceholderText(target==Library?"Find a PDF…":target==Contents?"Find a chapter…":"Find a mark…");
    input.show(); input.setFocus();
    setWindowTitle("Leaflet");
    arrange(); filter();
}
void Window::choose() {
    if(selected<0 || selected>=matches.size()) return;
    auto idx=matches[selected];
    if(mode==Library) open(books[idx].path);
    else { int page=rows[idx].page; normal(); jump(page); }
}
void Window::normal() {
    if(path.isEmpty()) { list(Library); return; }
    mode=Reading;
    input.hide(); input.clear(); setFocus();
    setWindowTitle(QFileInfo(path).completeBaseName()+" — Leaflet");
    arrange(); render(); update();
}

void Window::prompt(Mode target) {
    origin=mode;
    mode=target;
    input.clear();
    input.setEchoMode(target==Password?QLineEdit::Password:QLineEdit::Normal);
    input.setPlaceholderText(target==Search?"Search document":target==Define?"Look up a word":target==Password?"Password":"Command");
    input.show(); input.setFocus(); arrange(); update();
}

void Window::accept() {
    if(picker()) { choose(); return; }
    auto text=input.text();
    auto target=mode;
    if(origin==Library) list(Library);
    else normal();
    if(target==Search) search(text);
    if(target==Command) action(":"+text);
    if(target==Define && !text.isEmpty()) define(text);
    if(target==Password) open(pendingPath,text);
}
void Window::escape() {
    if(picker() && !input.text().isEmpty()) { input.clear(); return; }
    if(!picker() && mode!=Reading && origin==Library) list(Library);
    else normal();
}
void Window::action(QString key) {
    if(opening) return;
    if(prefs.keys.contains(key)) key=prefs.keys.value(key);
    if(key==":") { prompt(Command); return; }
    int old=r.page;
    QByteArray output(16384,0);
    auto data=key.toUtf8();
    auto n=leaf_key(&r,reinterpret_cast<const uint8_t*>(data.constData()),data.size(),
        reinterpret_cast<uint8_t*>(output.data()),output.size());
    if(n>uint64_t(output.size())) { notice("Command too long"); return; }
    QString op=QString::fromUtf8(output.constData(),n);
    if(op=="pending") { pendingKeys+=key; update(); return; }
    pendingKeys.clear();
    if(op=="quit") close();
    else if(op=="library") list(Library);
    else if(op=="dark" || op=="set light" || op=="set dark") {
        prefs.dark=op=="dark"?!prefs.dark:op=="set dark";
        theme(); render();
    } else if(op=="lights") { prefs.lights=!prefs.lights; lights(); }
    else if(op=="reload" || op=="rescan") { load(); render(); }
    else if(op=="help") help();
    else if(op=="fullscreen") isFullScreen()?showNormal():showFullScreen();
    else if(op.startsWith("open ")) open(op.mid(5));
    else if(op.startsWith("define ")) define(op.mid(7));
    else if(op=="define") define(selection.text);
    else if(op=="config") QDesktopServices::openUrl(QUrl::fromLocalFile(configDir+"/leaflet/config.toml"));
    else if(op=="unknown") notice("Unknown command · :help");
    else if(!path.isEmpty()) {
        if(op=="jump" && old!=r.page) { back<<old; forward.clear(); }
        if(op=="jump" || op=="draw") changed(old);
        if(op=="toc") list(Contents);
        if(op=="marks") list(Marks);
        if(op=="search") prompt(Search);
        if(op=="next") focusHit(hit+1);
        if(op=="previous") focusHit(hit-1);
        if(op=="copy" && !selection.text.isEmpty()) {
            QApplication::clipboard()->setText(selection.text); notice("Copied");
        }
        if(op=="back" && !back.isEmpty()) { forward<<old; jump(back.takeLast(),false); }
        if(op=="forward" && !forward.isEmpty()) { back<<old; jump(forward.takeLast(),false); }
        if(op.startsWith("mark ") && op.size()==6 && op.back().isLetterOrNumber()) {
            marks[op.right(1)]=r.page;
            save(); notice("Saved mark "+op.right(1));
        }
        if(op.startsWith("recall ")) {
            if(marks.contains(op.mid(7))) jump(marks[op.mid(7)]);
            else notice("Mark not set");
        }
        if(op=="clear") {
            ++query; ++selectID; selection={}; searching=false; hits.clear(); hit=-1; message.clear();
        }
    }
    update();
}

void Window::lights() {
#ifdef Q_OS_MACOS
    if(isVisible()) trafficLights(this,prefs.lights);
#endif
}
void Window::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    lights(); QTimer::singleShot(0,this,&Window::lights);
}
void Window::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if(event->type()==QEvent::WindowStateChange || event->type()==QEvent::ActivationChange)
        QTimer::singleShot(0,this,&Window::lights);
}

void Window::theme() {
    QPalette pal=QApplication::palette();
    bool dark=prefs.dark;
    QColor bg(dark?"#19171a":"#fcfaf8"), fg(dark?"#f6f1ee":"#28232a");
    pal.setColor(QPalette::Window,bg);
    pal.setColor(QPalette::Base,dark?QColor("#282529"):QColor("#ffffff"));
    pal.setColor(QPalette::Text,fg);
    pal.setColor(QPalette::WindowText,fg);
    pal.setColor(QPalette::PlaceholderText,dark?QColor("#afa5ae"):QColor("#887e82"));
    pal.setColor(QPalette::Highlight,QColor("#a8143e"));
    pal.setColor(QPalette::HighlightedText,Qt::white);
    setPalette(pal);
    input.setFrame(false);
    input.setAttribute(Qt::WA_MacShowFocusRect,false);
    auto edit=pal;
    edit.setColor(QPalette::Base,Qt::transparent);
    input.setPalette(edit);
    update();
}
void Window::arrange() {
    int inset=qMax(28,(width()-780)/2);
    input.setGeometry(picker()?QRect(inset+46,104,width()-2*inset-62,46):QRect(34,height()-32,width()-52,32));
    QFont f=picker()?font():QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setPixelSize(picker()?17:14); input.setFont(f);
    first=qMax(0,qMin(first,selected));
    if(selected>=first+capacity()) first=selected-capacity()+1;
    update();
}
void Window::resizeEvent(QResizeEvent *) {
    arrange();
    if(!picker()) renderDelay.start(35);
}
bool Window::eventFilter(QObject *obj,QEvent *event) {
    if(obj==&input && event->type()==QEvent::KeyPress) {
        auto k=static_cast<QKeyEvent*>(event);
        bool ctrl=k->modifiers()&(Qt::ControlModifier|Qt::MetaModifier);
        int code=k->key();
        if(code==Qt::Key_Escape || (ctrl && code==Qt::Key_BracketLeft)) { escape(); return true; }
        if(picker()) {
            int move=0;
            if(code==Qt::Key_Down || (ctrl && (code==Qt::Key_N || code==Qt::Key_J))) move=1;
            if(code==Qt::Key_Up || (ctrl && (code==Qt::Key_P || code==Qt::Key_K))) move=-1;
            if(code==Qt::Key_PageDown) move=capacity();
            if(code==Qt::Key_PageUp) move=-capacity();
            if(move) { selected=qBound(0,selected+move,qMax(0,int(matches.size())-1)); arrange(); return true; }
            if(k->text()==":" && input.text().isEmpty()) { prompt(Command); return true; }
            if(k->text()=="?" && input.text().isEmpty()) { help(); return true; }
            if(ctrl && code==Qt::Key_R) { load(); return true; }
            if(ctrl && code==Qt::Key_D) { action("d"); return true; }
            if(ctrl && code==Qt::Key_O) {
                auto file=QFileDialog::getOpenFileName(this,"Open PDF",{},"PDF (*.pdf *.PDF)");
                if(!file.isEmpty()) open(file);
                return true;
            }
        }
    }
    return QWidget::eventFilter(obj,event);
}
void Window::keyPressEvent(QKeyEvent *e) {
    if(mode!=Reading) { input.setFocus(); return; }
    if(e->modifiers()&(Qt::ControlModifier|Qt::MetaModifier)) {
        if(e->key()==Qt::Key_C) { action("y"); return; }
        if(e->key()>=Qt::Key_A && e->key()<=Qt::Key_Z)
            action("C-"+QString(QChar(e->key())).toLower());
        else if(e->key()==Qt::Key_BracketLeft) action("Escape");
        return;
    }
    switch(e->key()) {
    case Qt::Key_Space: action("Space"); break;
    case Qt::Key_Escape: action("Escape"); break;
    case Qt::Key_PageUp: action("PageUp"); break;
    case Qt::Key_PageDown: action("PageDown"); break;
    case Qt::Key_Up: action("Up"); break;
    case Qt::Key_Down: action("Down"); break;
    case Qt::Key_Left: action("Left"); break;
    case Qt::Key_Right: action("Right"); break;
    case Qt::Key_Backspace: action("Backspace"); break;
    default: if(!e->text().isEmpty()) action(e->text());
    }
}
void Window::wheelEvent(QWheelEvent *e) {
    auto dy=e->pixelDelta().isNull()?e->angleDelta().y()/2:e->pixelDelta().y();
    if(!dy) return;
    if(picker()) {
        selected=qBound(0,selected+(dy>0?-1:1),qMax(0,int(matches.size())-1)); arrange(); return;
    }
    if(mode!=Reading || opening) return;
    if(e->modifiers()&Qt::ControlModifier) { action(dy>0?"+":"-"); return; }
    if((dy<0 && r.y>=r.paper_h-r.height) || (dy>0 && !r.y)) {
        if(e->phase()==Qt::ScrollMomentum) return;
        auto now=QDateTime::currentMSecsSinceEpoch();
        if(now-lastTurn<260) return;
        lastTurn=now;
    }
    auto step=r.step;
    r.step=qAbs(dy);
    action(dy<0?"j":"k");
    r.step=step;
}
void Window::mousePressEvent(QMouseEvent *e) {
    if(picker()) {
        int y=e->pos().y()-188;
        if(y>=0 && y<capacity()*56 && first+y/56<matches.size()) {
            selected=first+y/56; update();
        } else input.setFocus();
        return;
    }
    if(mode!=Reading || opening || framePage!=r.page || !paper().contains(e->pos())) return;
    anchor=position(e->position());
    if(e->button()==Qt::RightButton) { select(anchor,true); return; }
    dragging=true; selection={}; ++selectID; update();
}
void Window::mouseMoveEvent(QMouseEvent *e) {
    if(mode!=Reading || opening) return;
    auto point=position(e->position());
    if(dragging) { select(point,false); return; }
    for(auto &link:pages.value(r.page).links) if(link.box.contains(point)) {
        setCursor(Qt::PointingHandCursor); return;
    }
    setCursor(paper().contains(e->pos())?Qt::IBeamCursor:Qt::ArrowCursor);
}
void Window::mouseReleaseEvent(QMouseEvent *e) {
    if(!dragging || mode!=Reading || opening) return;
    dragging=false;
    auto pt=position(e->position());
    if(QLineF(anchor,pt).length()>1) { select(pt,false); return; }
    for(auto &link:pages.value(r.page).links) if(link.box.contains(pt)) {
        if(link.page) jump(link.page);
        else QDesktopServices::openUrl(QUrl(link.url));
        break;
    }
}
void Window::mouseDoubleClickEvent(QMouseEvent *e) {
    if(picker()) {
        if(e->pos().y()>=188 && e->pos().y()<188+capacity()*56) choose();
    } else if(mode==Reading && !opening && paper().contains(e->pos())) {
        dragging=false;
        anchor=position(e->position());
        select(anchor,true);
    }
}
void Window::dragEnterEvent(QDragEnterEvent *e) {
    if(e->mimeData()->hasUrls()) e->acceptProposedAction();
}
void Window::dropEvent(QDropEvent *e) {
    for(auto url:e->mimeData()->urls()) if(url.isLocalFile()) {
        open(url.toLocalFile()); e->acceptProposedAction(); return;
    }
}

void Window::help() {
    auto dialog=new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("Leaflet shortcuts");
    auto layout=new QFormLayout(dialog);
    layout->setContentsMargins(28,24,28,24);
    auto line=[&](QString keys,QString info){
        auto label=new QLabel(keys); label->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        layout->addRow(label,new QLabel(info));
    };
    line("o   t   M","Library, contents, marks");
    line("↑ ↓   Ctrl-n/p   ↵","Choose a result and open it");
    line("j k   h l","Scroll vertically or horizontally");
    line("J K   Space","Next or previous page, advance");
    line("Ctrl-d/u   Ctrl-f/b","Half screen, full page");
    line("gg   G   42G   :42","First, last, or numbered page");
    line("Ctrl-o/i","Jump back or forward");
    line("ma   'a","Set or visit mark a");
    line("/   n N   Esc","Search, next, previous, clear");
    line("+ −   f w   zz","Zoom, fit page or width, center");
    line("y   D","Copy selection or look up word");
    line("d   F   :lights","Dark mode, fullscreen, window buttons");
    line(":config   :reload","Edit or reload preferences");
    line(":open path   :rescan","Open a file or refresh library");
    line("?   q","Help or quit");
    dialog->show();
}

static void type(QPainter &p, int px, QColor color,QFont::Weight weight=QFont::Normal,bool mono=false) {
    auto font=mono?QFontDatabase::systemFont(QFontDatabase::FixedFont):QApplication::font();
    font.setPixelSize(px);
    font.setWeight(weight);
    p.setFont(font);
    p.setPen(color);
}
static void label(QPainter &p,QRect r,QString text,Qt::Alignment side=Qt::AlignLeft,Qt::TextElideMode cut=Qt::ElideRight) {
    p.drawText(r,side|Qt::AlignVCenter,p.fontMetrics().elidedText(text,cut,r.width()));
}
void Window::drawPicker(QPainter &p) {
    bool dark=prefs.dark;
    auto fg=palette().windowText().color();
    QColor muted(dark?"#aba2a9":"#796d74"),accent(dark?"#ff87a4":"#9a153b");
    QColor rule(dark?"#3e383c":"#e8e1df");
    int x=qMax(28,(width()-780)/2),w=width()-2*x;
    p.fillRect(rect(),palette().window());
    p.drawPixmap(QRect(x-6,29,62,62),logo);
    type(p,29,fg,QFont::DemiBold);
    label(p,{x+66,30,w-200,58},mode==Library?"Leaflet":mode==Contents?"Contents":"Marks");
    type(p,13,muted);
    label(p,{x+w-220,30,220,58},mode==Library && scanning?"Updating library…":
        mode==Library?QString("%1 PDFs").arg(books.size()):QFileInfo(path).completeBaseName(),Qt::AlignRight);
    p.setPen(QPen(rule,1)); p.setBrush(palette().base());
    p.drawRoundedRect(QRectF(x,103,w,48),11,11);
    p.setPen(QPen(accent,1.8,Qt::SolidLine,Qt::RoundCap)); p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(x+23,125),6.5,6.5);
    p.drawLine(x+28,130,x+33,135);
    type(p,11,muted,QFont::DemiBold);
    label(p,{x+12,155,w-130,32},input.text().isEmpty()?
        (mode==Library?"RECENTLY MODIFIED":mode==Contents?"CHAPTERS":"SAVED MARKS"):
        QString("%1 MATCHES").arg(matches.size()));
    if(!matches.isEmpty()) label(p,{x+w-120,155,108,32},QString("%1 / %2").arg(selected+1).arg(matches.size()),Qt::AlignRight);
    for(int i=first;i<qMin(int(matches.size()),first+capacity());i++) {
        int y=188+(i-first)*56;
        bool active=i==selected;
        int index=matches[i];
        const auto &item=rows[index];
        if(active) {
            p.setBrush(dark?QColor("#48242f"):QColor("#f6e7eb"));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(x,y,w,54),9,9);
        }
        if(mode==Library) {
            auto &b=books[index];
            p.setBrush(Qt::NoBrush); p.setPen(QPen(active?accent:muted,1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            QPainterPath icon;
            icon.moveTo(x+17,y+16); icon.lineTo(x+29,y+16); icon.lineTo(x+35,y+22); icon.lineTo(x+35,y+38);
            icon.lineTo(x+17,y+38); icon.closeSubpath(); icon.moveTo(x+29,y+16); icon.lineTo(x+29,y+22); icon.lineTo(x+35,y+22);
            icon.moveTo(x+21,y+28);icon.lineTo(x+31,y+28);icon.moveTo(x+21,y+32);icon.lineTo(x+28,y+32);
            p.drawPath(icon);
            type(p,15,active?accent:fg,QFont::DemiBold);
            label(p,{x+50,y+6,w-175,22},item.title);
            type(p,12,muted);
            QString parent=QFileInfo(b.path).absolutePath();
            if(parent.startsWith(QDir::homePath()+"/") || parent==QDir::homePath()) parent.replace(0,QDir::homePath().size(),"~");
            label(p,{x+50,y+27,w-175,20},parent,Qt::AlignLeft,Qt::ElideLeft);
            label(p,{x+w-119,y,101,54},QLocale().formattedDataSize(b.bytes,1,QLocale::DataSizeSIFormat),Qt::AlignRight);
        } else {
            type(p,15,active?accent:fg,QFont::Medium);
            label(p,{x+16,y,w-120,54},item.title);
            type(p,13,muted);
            label(p,{x+w-100,y,84,54},QString("p. %1").arg(item.page),Qt::AlignRight);
        }
    }
    if(matches.isEmpty()) {
        type(p,16,muted);
        label(p,{x,188,w,height()-240},!input.text().isEmpty()?"No matches":
            mode==Library?(scanning?"Looking for PDFs…":"Drop a PDF here or add a folder in :config"):
            mode==Contents?"This document has no outline":"Press m followed by a letter to save a page",Qt::AlignHCenter);
    }
    p.setPen(rule); p.drawLine(x,height()-51,x+w,height()-51);
    type(p,13,muted);
    auto status=opening?"Opening "+QFileInfo(pendingPath).fileName()+"…":message;
    if(status.isEmpty()) status="↑ ↓   Move       ↵   Open       :   Command       ?   Help";
    label(p,{x+6,height()-49,w-12,48},status);
}

void Window::drawPage(QPainter &p) {
    bool dark=prefs.dark;
    auto fg=palette().windowText().color();
    p.fillRect(rect(),dark?QColor("#151416"):QColor("#e8e6e5"));
    p.save();
    p.setClipRect(0,0,width(),height()-32);
    if(framePage==r.page && frameDark==dark && !frame.isNull()) {
        auto page=paper();
        p.fillRect(page.translated(0,2),QColor(0,0,0,24));
        p.fillRect(page,dark?Qt::black:Qt::white);
        double sx=double(page.width())/frameSize.width(),sy=double(page.height())/frameSize.height();
        p.drawImage(QRectF(page.x()+frameClip.x()*sx,page.y()+frameClip.y()*sy,frameClip.width()*sx,frameClip.height()*sy),frame);
        auto sz=pages.value(r.page).size;
        p.translate(page.topLeft()); p.scale(page.width()/sz.width(),page.height()/sz.height());
        for(int i=0;i<hits.size();i++) if(hits[i].page==r.page)
            p.fillRect(hits[i].box,i==hit?QColor(255,133,40,155):QColor(255,218,41,100));
        for(auto box:selection.boxes) p.fillRect(box,QColor(76,160,246,110));
    } else {
        type(p,16,fg); label(p,rect(),QString("Page %1").arg(r.page),Qt::AlignHCenter);
    }
    p.restore();
    int y=height()-32;
    p.fillRect(0,y,width(),32,palette().window());
    type(p,13,fg,QFont::Normal,true);
    if(mode!=Reading) {
        label(p,{12,y,22,32},mode==Command?":":mode==Search?"/":mode==Define?"D":"*");
        return;
    }
    auto status=opening?"Opening…":message;
    if(status.isEmpty()) status=pendingKeys;
    if(status.isEmpty() && (!hits.isEmpty() || searching))
        status=QString("%1/%2 %3").arg(hit+1).arg(hits.size()).arg(searching?"searching…":"matches");
    if(status.isEmpty()) status=QFileInfo(path).completeBaseName();
    label(p,{14,y,width()-258,32},status);
    label(p,{width()-240,y,226,32},QString("%1 %2%   %3 / %4").arg(r.fit_width?"width":"fit").arg(r.zoom).arg(r.page).arg(r.pages),Qt::AlignRight);
    if(r.pages>0) p.fillRect(0,y,width()*r.page/r.pages,2,QColor("#b21541"));
}
void Window::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if(picker()) drawPicker(p);
    else if(origin==Library && mode!=Reading) {
        auto current=mode;
        mode=Library;
        drawPicker(p);
        mode=current;
        p.fillRect(0,height()-50,width(),50,palette().window());
        type(p,14,palette().windowText().color(),QFont::Medium,true);
        label(p,{12,height()-32,22,32},mode==Command?":":mode==Password?"*":"D");
    } else drawPage(p);
}
