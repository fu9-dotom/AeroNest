#pragma once
#include "Progress.hpp"

namespace studio::rail {
// The history surface holds metadata only. It never exposes a filesystem
// path, raw message, model response or a launch target.
struct SessionNote {
    QChar agent;
    QString chat,project,title;
    qint64 updated=0;
    QString model;
    qint64 tokens=-1;
    QString identity()const{return QString(agent)+":"+chat;}
    bool operator==(const SessionNote& b)const{
        return agent==b.agent&&chat==b.chat&&project==b.project&&title==b.title&&updated==b.updated&&model==b.model&&tokens==b.tokens;
    }
};
using History=QVector<SessionNote>;
inline constexpr qint64 dayMs=86400000LL,weekMs=7*dayMs,monthMs=30*dayMs;
inline constexpr int maxHistory=512;
// `unavailable` distinguishes an interrupted/locked index from a valid empty result.
History titleHistory(QString providers,qint64 now,const std::atomic_bool& cancelled,bool* unavailable=nullptr);
History mergeTitles(const History& live,const History& titles,qint64 now);
QString relativeTime(qint64 stamp,qint64 now);

// Worker-confined. Retains only the titles of conversations in the current snapshot.
struct SessionCatalog {
    QString signature,completeIndex;
    qint64 refreshAt=0;
    QHash<QString,QString> names;
    QHash<QString,Row> extras;
    void titles(const QString& sessions,QHash<QString,Row>& rows);
    void collect(Format format,const QString& root,qint64 now,ProgressBatch& out,
                 QHash<QString,Row>& rows,const std::atomic_bool& cancelled);
};
} // namespace studio::rail
