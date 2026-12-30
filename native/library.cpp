#include "library.h"
#include <algorithm>
#include <numeric>

static QString expand(QString path) {
    if(path=="~" || path.startsWith("~/")) path.replace(0,1,QDir::homePath());
    return QDir::cleanPath(path);
}

static QJsonObject readToml(const QString &path,QString &warning) {
    QFile f(path);
    if (!f.exists()) return {};
    if (!f.open(QIODevice::ReadOnly)) { warning=f.errorString(); return {}; }
    auto src=f.readAll();
    QByteArray buf(4096,0);
    auto parse=[&]{ return leaf_toml(reinterpret_cast<const uint8_t*>(src.constData()),src.size(),
        reinterpret_cast<uint8_t*>(buf.data()),buf.size()); };
    auto n=parse();
    if(n>uint64_t(buf.size())) { buf.resize(n); n=parse(); }
    if(!n) { warning="Invalid TOML in "+path; return {}; }
    return QJsonDocument::fromJson(QByteArray::fromRawData(buf.constData(),n)).object();
}

Settings Settings::load(const QString &directory) {
    Settings s;
    auto ray=readToml(directory+"/raymarch/config.toml",s.warning)["extensions"].toObject()["pdf"].toObject();
    auto config=readToml(directory+"/leaflet/config.toml",s.warning);
    auto library=config["library"].toObject();
    auto reader=config["reader"].toObject();
    auto keys=config["keys"].toObject();
    if(library["raymarch"].toBool(true)) {
        if(!ray["paths"].isArray()) s.roots<<"~";
        for(auto v:ray["paths"].toArray()) s.roots<<v.toString();
        for(auto v:ray["exclude"].toArray()) s.skip.insert(v.toString());
    }
    for(auto v:library["paths"].toArray()) s.roots<<v.toString();
    for(auto v:library["exclude"].toArray()) s.skip.insert(v.toString());
    s.roots.removeAll("");
    for(auto &path:s.roots) path=expand(path);
    s.roots.removeDuplicates();
    s.dark=reader["dark"].toBool();
    s.lights=reader["traffic_lights"].toBool(true);
    s.width=reader["fit"].toString()=="width";
    s.step=qBound(1,reader["scroll_step"].toInt(60),2000);
    s.zoom=qBound(20,reader["zoom"].toInt(100),800);
    s.cache=qBound(32,reader["cache_mib"].toInt(128),2048);
    s.dictionary=expand(reader["dictionary"].toString());
    for(auto it=keys.begin();it!=keys.end();++it)
        if(it.value().isString()) s.keys.insert(it.key(),it.value().toString());
    return s;
}

bool excludedRoot(const QString &path) {
    return QDir::fromNativeSeparators(path).split('/').contains("node_modules") ||
        QFileInfo(path).canonicalFilePath().split('/').contains("node_modules");
}

#ifdef Q_OS_MACOS
QVector<Book> appleScan(const Settings &settings);
#endif
QVector<Book> scan(const Settings &s) {
#ifdef Q_OS_MACOS
    auto books=appleScan(s);
#else
    QVector<Book> books;
    QStringList todo=s.roots;
    QSet<QString> visited;
    while(!todo.isEmpty()) {
        auto dir=todo.takeLast();
        if(excludedRoot(dir) || visited.contains(dir)) continue;
        visited.insert(dir);
        for (auto f: QDir(dir).entryInfoList(QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks,QDir::NoSort)) {
            if(s.skip.contains(f.fileName())) continue;
            if(f.isDir()) todo<<f.absoluteFilePath();
            else if(f.isFile() && f.suffix().compare("pdf",Qt::CaseInsensitive)==0)
                books.append({f.completeBaseName(),f.absoluteFilePath(),f.lastModified().toMSecsSinceEpoch()/1000.,f.size()});
        }
    }
#endif
    std::sort(books.begin(),books.end(),[](const Book &a,const Book &b){
        if(a.modified!=b.modified) return a.modified>b.modified;
        return a.path.toUtf8()<b.path.toUtf8();
    });
    QSet<QString> seen;
    books.removeIf([&](const Book &b){
        auto key=b.path.normalized(QString::NormalizationForm_C);
        if(seen.contains(key)) return true;
        seen.insert(key);
        return false;
    });
    return books;
}

QVector<int> ranked(const QByteArray &catalog,int count,QString query) {
    QVector<int> order(count);
    std::iota(order.begin(),order.end(),0);
    if(query.simplified().isEmpty()) return order;
    auto q=query.simplified().normalized(QString::NormalizationForm_C).toCaseFolded().toUtf8();
    QVector<int64_t> scores(count);
    auto n=leaf_rank(reinterpret_cast<const uint8_t*>(q.constData()),q.size(),
        reinterpret_cast<const uint8_t*>(catalog.constData()),catalog.size(),scores.data(),count);
    order.resize(n);
    order.removeIf([&](int i){return scores[i]<0;});
    std::stable_sort(order.begin(),order.end(),[&](int a,int b){return scores[a]>scores[b];});
    return order;
}

QString lookup(QString word,QString dictionary) {
    word=word.trimmed().toLower();
    if(word.isEmpty()) return {};
    if(!dictionary.isEmpty()) {
        QFile file(dictionary);
        if(file.open(QIODevice::ReadOnly)) {
            while(!file.atEnd()) {
                auto line=QString::fromUtf8(file.readLine()).trimmed();
                if(line.section('\t',0,0).toLower()==word) return line.section('\t',1);
            }
        }
    }
#ifdef Q_OS_MACOS
    if(auto d=appleDefinition(word); !d.isEmpty()) return d;
#endif
    // WordNet data files are installed by wordnet-base on Debian/Ubuntu.
    QStringList definitions;
    for(auto type: {"noun","verb","adj","adv"}) {
        for(auto base:{"/usr/share/wordnet/","/usr/local/share/wordnet/","/opt/homebrew/share/wordnet/"}) {
            QFile file(QString(base)+"data."+type);
            if(!file.open(QIODevice::ReadOnly)) continue;
            auto token=" "+word.replace(' ','_').toUtf8()+" ";
            while(!file.atEnd() && definitions.size()<6) {
                auto line=file.readLine();
                auto sep=line.indexOf('|');
                if(sep>0 && line.left(sep).contains(token))
                    definitions<<QString(type)+" · "+QString::fromUtf8(line.mid(sep+1)).trimmed();
            }
            break;
        }
    }
    return definitions.join("\n\n");
}
