#pragma once

// Pure reference/ownership policy. The inventory is authoritative; this layer
// never probes, opens, moves or edits the desktop object behind a reference.
#include <QDir>
#include <QString>
#include <QVector>
#include <algorithm>
#include <exception>
#include <utility>

namespace desktop_item_policy {
inline QString reference(const QString &path,const QString &parsingName) {
    return path.isEmpty()?parsingName:path;
}
inline QString referenceKey(const QString &reference) {
    // Do not apply filesystem cleanup to Shell parsing names (which may contain
    // meaningful separators). Prefix the domains instead of using display names.
    return QDir::isAbsolutePath(reference)?
        QStringLiteral("file:")+QDir::cleanPath(QDir::fromNativeSeparators(reference)).toCaseFolded():
        QStringLiteral("shell:")+reference.normalized(QString::NormalizationForm_C).toCaseFolded();
}
template<typename Items>
qsizetype find(const Items &items,const QString &key) {
    if(key.isEmpty())return -1;
    const auto wanted=referenceKey(key);
    qsizetype match=-1;
    for(qsizetype i=0;i<items.size();++i) {
        const auto &item=items[i];
        const auto candidate=reference(item.path,item.parsingName);
        if(!candidate.isEmpty()&&referenceKey(candidate)==wanted) {
            // Ambiguous input never chooses a lookalike by enumeration order.
            if(match>=0)return -1;
            match=i;
        }
    }
    return match;
}
inline bool canJoin(qsizetype index,int card,qsizetype inventorySize,
                    const QVector<qsizetype> (&assigned)[2]) {
    return card>=0&&card<2&&index>=0&&index<inventorySize&&!assigned[card].contains(index);
}
template<typename Render>
bool transfer(qsizetype index,int card,bool insert,qsizetype inventorySize,
              QVector<qsizetype> (&assigned)[2],Render &&render) {
    if(card<0||card>=2||index<0||index>=inventorySize)return false;
    const auto first=assigned[0],second=assigned[1];
    if(insert) {
        if(!canJoin(index,card,inventorySize,assigned))return false;
        assigned[1-card].removeOne(index);
        assigned[card].append(index);
    } else if(!assigned[card].removeOne(index))return false;
    std::exception_ptr failure;
    try{if(render())return true;}catch(...){failure=std::current_exception();}
    assigned[0]=first;assigned[1]=second;
    try{(void)render();}catch(...){} // Restoration repaint is best-effort.
    if(failure)std::rethrow_exception(failure);
    return false;
}
template<typename Render>
bool reorder(qsizetype index,int card,int destination,qsizetype inventorySize,
             QVector<qsizetype> (&assigned)[2],Render &&render) {
    if(card<0||card>=2||index<0||index>=inventorySize)return false;
    const auto old=assigned[card].indexOf(index);
    if(old<0)return false;
    const auto saved=assigned[card];
    assigned[card].move(old,std::clamp<qsizetype>(destination,0,assigned[card].size()-1));
    std::exception_ptr failure;
    try{if(render())return true;}catch(...){failure=std::current_exception();}
    assigned[card]=saved;
    try{(void)render();}catch(...){}
    if(failure)std::rethrow_exception(failure);
    return false;
}
}
