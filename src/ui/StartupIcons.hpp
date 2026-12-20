#pragma once
#include <QSet>
#include "ShellGlyph.hpp"
#include <QByteArray>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QThread>
#include <algorithm>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace startup_icons {
using Images = QHash<QByteArray,QImage>;
// IDs are canonical case-folded desktop_item_policy::referenceKey values.
// Never classify a virtual Shell item or a target executable by display name.
inline bool isShortcut(const std::string& id) {
    return id.size()>9&&id.compare(0,5,"file:")==0&&id.compare(id.size()-4,4,".lnk")==0;
}
constexpr int MaxCount=512, Edge=shell_glyph::CacheEdge;
constexpr qint64 MaxBytes=12 + MaxCount*(36+4*Edge*Edge) + 32;

// Local, disposable sidecars only. Never fall back to AppData or a temp drive.
inline QString localBase(const QString& config) {
    if(config.isEmpty()||!QDir::isAbsolutePath(config))return {};
    const QFileInfo f(config);
    const QString dir=QDir::fromNativeSeparators(f.absoluteDir().canonicalPath());
    if(dir.size()<3||dir.mid(1,2)!=u":/"||dir.front().toUpper()==u'C')return {};
    const QString root=QDir::toNativeSeparators(dir.left(3));
    if(GetDriveTypeW(reinterpret_cast<LPCWSTR>(root.utf16()))!=DRIVE_FIXED)return {};
    return QDir(dir).filePath(f.fileName());
}

// Neither names, paths, nor serialized Shell objects are written to disk.
// The cache is not authoritative for membership, position, or launching.
inline QByteArray fingerprint(const std::string& id,quint64 volume,const void* fileId,
                              quint64 lastWrite,quint64 length,UINT dpi) {
    if(!fileId||!lastWrite)return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArrayView(id.data(),qsizetype(id.size())));
    hash.addData(QByteArrayView(static_cast<const char*>(fileId),16));
    const quint64 stamp[]={volume,lastWrite,length,dpi};
    hash.addData(QByteArrayView(reinterpret_cast<const char*>(stamp),sizeof stamp));
    return hash.result();
}

inline Images readCache(const QString& path) {
    if(path.isEmpty()||QFileInfo(path).isSymLink())return {};
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)||f.size()<44||f.size()>MaxBytes)return {};
    auto data=f.read(MaxBytes+1);
    if(data.size()!=f.size()||data.size()<44||data.size()>MaxBytes)return {};
    auto digest=data.right(32);data.chop(32);
    if(!data.startsWith("ANICON01")||QCryptographicHash::hash(data,QCryptographicHash::Sha256)!=digest)return {};
    QDataStream in(data);
    quint32 n=0;in.skipRawData(8);in>>n;
    if(n>MaxCount||in.status()!=QDataStream::Ok)return {};
    Images out;
    for(quint32 i=0;i<n;i++){
        QByteArray key(32,0);quint16 width=0,height=0;
        if(in.readRawData(key.data(),32)!=32||out.contains(key))return {};
        in>>width>>height;
        if(!width||!height||width>Edge||height>Edge)return {};
        QImage pixels(width,height,QImage::Format_ARGB32);
        const int bytes=int(width)*int(height)*4;
        if(pixels.isNull()||pixels.sizeInBytes()!=bytes||
           in.readRawData(reinterpret_cast<char*>(pixels.bits()),bytes)!=bytes)return {};
        out.insert(key,std::move(pixels));
    }
    if(!in.atEnd()||in.status()!=QDataStream::Ok)return {};
    return out;
}

inline bool writeCache(const QString& path,const Images& images) {
    if(path.isEmpty()||QFileInfo(path).isSymLink()||images.size()>MaxCount)return false;
    QByteArray data;
    {
        QDataStream out(&data,QIODevice::WriteOnly);
        out.writeRawData("ANICON01",8);out<<quint32(images.size());
        for(auto it=images.cbegin();it!=images.cend();++it){
            const QImage& glyph=it.value();
            if(it.key().size()!=32||glyph.isNull()||glyph.width()>Edge||glyph.height()>Edge)return false;
            const QImage pixels=glyph.convertToFormat(QImage::Format_ARGB32);
            if(pixels.isNull())return false;
            out.writeRawData(it.key().constData(),32);
            out<<quint16(pixels.width())<<quint16(pixels.height());
            out.writeRawData(reinterpret_cast<const char*>(pixels.constBits()),int(pixels.sizeInBytes()));
        }
        if(out.status()!=QDataStream::Ok)return false;
    }
    data.append(QCryptographicHash::hash(data,QCryptographicHash::Sha256));
    QSaveFile f(path);f.setDirectWriteFallback(false);
    return f.open(QIODevice::WriteOnly)&&f.write(data)==data.size()&&f.commit();
}

struct Job {
    std::string id;
    QByteArray absolutePidl; // Value copy; no live Shell interfaces cross threads.
    QByteArray key;
};
struct Glyph {std::string id;QByteArray key;QImage image;};
struct Stats {int hits=0,decoded=0,unavailable=0; qint64 elapsed=0;bool saved=false;};
struct Batch {std::vector<Glyph> ready; Stats stats; bool done=true;};

// This short-lived STA only reads pixels. It owns no desktop view, GUI window,
// or native client. Slow icon handlers cannot starve the desktop lease or a drop.
class Pass final:public QThread {
    std::vector<Job> jobs_;
    QString path_;
    UINT dpi_;
    std::mutex mutex_;
    Batch pending_;
    void publish(const Job& job,const QImage& image){
        std::lock_guard<std::mutex> lock(mutex_);
        pending_.ready.push_back({job.id,job.key,image});
    }
    void load(Stats& stats) {
        Images old=readCache(path_),next;
        // Cache the leading working set, not the whole collection. Uncached
        // entries still receive their real icon through the same publish path.
        QSet<QByteArray> workingSet;
        for(const auto& job:jobs_){
            if(workingSet.size()>=MaxCount)break;
            if(!job.key.isEmpty())workingSet.insert(job.key);
        }
        std::vector<const Job*> misses,refresh;
        const auto age=old.isEmpty()?0:QFileInfo(path_).lastModified().secsTo(QDateTime::currentDateTime());
        const bool expired=age<0||age>=86400;
        for(const auto& j:jobs_){
            if(isInterruptionRequested())return;
            const auto hit=old.constFind(j.key);
            if(hit==old.cend()){misses.push_back(&j);continue;}
            ++stats.hits;if(workingSet.contains(j.key))next.insert(j.key,hit.value());publish(j,hit.value());
            // A shortcut target or file association may change without a write
            // to the desktop entry. Revalidate old pixels off the display path.
            if(expired||isShortcut(j.id))refresh.push_back(&j);
        }
        if(misses.empty()&&refresh.empty()&&old.size()==next.size())return;
        misses.insert(misses.end(),refresh.cbegin(),refresh.cend());
        if(!misses.empty()){
            const HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
            if(FAILED(hr)){stats.unavailable=int(misses.size()-refresh.size());return;}
            struct Uninit{~Uninit(){CoUninitialize();}} uninit;
            QHash<int,QImage> indices;
            for(const auto* j:misses){
                if(isInterruptionRequested())return;
                QImage image;
                try{
                    if(!j->absolutePidl.isEmpty()){
                        const auto absolute=reinterpret_cast<PCIDLIST_ABSOLUTE>(j->absolutePidl.constData());
                        // Immediate hits were published above. Check external
                        // ICOs only after processing the visible cache misses.
                        if(!expired&&old.contains(j->key)&&!shell_glyph::hasStandaloneIcon(absolute))continue;
                        image=shell_glyph::extract(absolute,dpi_,&indices);
                    }
                }catch(...){image=QImage();}
                if(isInterruptionRequested())return;
                if(image.isNull()){if(!next.contains(j->key))++stats.unavailable;continue;}
                ++stats.decoded;
                if(!next.contains(j->key)||next.value(j->key)!=image)publish(*j,image);
                if(workingSet.contains(j->key))next.insert(j->key,image);
            }
        }
        if(!path_.isEmpty()&&!isInterruptionRequested()&&(!next.isEmpty()||!old.isEmpty())&&
           (expired||old!=next))stats.saved=writeCache(path_,next);
    }
    void run() override {
        QElapsedTimer timer;timer.start();Stats stats;
        try{load(stats);}catch(...){stats.unavailable=int(jobs_.size());}
        stats.elapsed=timer.elapsed();
        std::lock_guard<std::mutex> lock(mutex_);pending_.stats=stats;pending_.done=true;
    }
public:
    Pass(std::vector<Job> jobs,QString path,UINT dpi)
        :jobs_(std::move(jobs)),path_(std::move(path)),dpi_(dpi){pending_.done=false;}
    ~Pass() override {requestInterruption();wait();}
    Batch take(){
        std::lock_guard<std::mutex> lock(mutex_);Batch result;
        result.ready.swap(pending_.ready);result.stats=pending_.stats;result.done=pending_.done;
        return result;
    }
};
}
