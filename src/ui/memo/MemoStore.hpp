#pragma once
#include "MemoTypes.hpp"
#include <QByteArray>
namespace memo {
struct DiskToken {bool missing=true;quint64 revision=0;QByteArray sha256;};
struct LoadResult {Outcome status;Snapshot value;DiskToken token;bool missing=false;};
struct SaveResult {Outcome status;DiskToken token;};
QString pathForConfig(const QString&);
LoadResult load(const QString&);
SaveResult save(const QString&,const Snapshot&,const DiskToken&);
}
