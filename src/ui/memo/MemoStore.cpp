#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "MemoStore.hpp"
#include "MemoCodec.hpp"
#include "MemoRules.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <limits>
namespace memo {
namespace detail {
static bool plainPath(QString at){if(at.isEmpty()||!QFileInfo(at).isAbsolute()||at.contains(QChar::Null))return false;at=QDir::cleanPath(QDir::fromNativeSeparators(at));for(;;){const auto native=QDir::toNativeSeparators(at).toStdWString();auto attr=GetFileAttributesW(native.c_str());if(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_REPARSE_POINT))return false;auto parent=QFileInfo(at).absolutePath();if(parent==at||parent.isEmpty())break;at=parent;}return true;}
static bool same(const DiskToken&a,const DiskToken&b){return a.missing==b.missing&&a.revision==b.revision&&a.sha256==b.sha256;}
static Outcome io(QString s){return failure(ErrorCode::Io,std::move(s));}
}
QString pathForConfig(const QString&config){if(config.isEmpty()||config.contains(QChar::Null)||!QFileInfo(config).isAbsolute())return {};QFileInfo f(config);return f.dir().filePath(f.completeBaseName()+QStringLiteral(".memo.json"));}
LoadResult load(const QString&path){LoadResult out;if(!detail::plainPath(path)){out.status=detail::io(QStringLiteral("备忘录路径无效或经过重解析项。"));return out;}
 QFileInfo info(path);if(!info.exists()){out.missing=true;return out;}out.token.missing=false;
 if(!info.isFile()||info.size()>MaxBytes){out.status=detail::io(QStringLiteral("备忘录文件类型或大小无效，原件已保留。"));return out;}
 QFile f(path);if(!f.open(QIODevice::ReadOnly)){out.status=detail::io(QStringLiteral("读取备忘录失败：%1").arg(f.errorString()));return out;}auto raw=f.read(MaxBytes+1);if(f.error()!=QFileDevice::NoError||raw.size()>MaxBytes){out.status=detail::io(QStringLiteral("读取备忘录文件失败。"));return out;}
 out.token.sha256=QCryptographicHash::hash(raw,QCryptographicHash::Sha256);auto decoded=decode(raw);out.status=decoded.status;if(out.status.ok()){out.value=std::move(decoded.value);out.token.revision=out.value.revision;}return out;
}
SaveResult save(const QString&path,const Snapshot&next,const DiskToken&expected){
 if(!detail::plainPath(path))return {detail::io(QStringLiteral("备忘录保存路径无效。")),expected};
 auto valid=validate(next);if(!valid.ok())return {valid,expected};
 if(expected.revision==std::numeric_limits<quint64>::max()||next.revision!=expected.revision+1)return {failure(ErrorCode::Invalid,QStringLiteral("备忘录保存版本无效。")),expected};
 auto dir=QFileInfo(path).absoluteDir();if(!dir.exists()&&!QDir().mkpath(dir.absolutePath()))return {detail::io(QStringLiteral("创建备忘录目录失败。")),expected};
 QLockFile lock(path+QStringLiteral(".lock"));lock.setStaleLockTime(0);if(!lock.tryLock(0))return {failure(ErrorCode::Busy,QStringLiteral("备忘录正由其他实例保存，请稍后重试。")),expected};
 auto current=load(path);if(!current.status.ok())return {current.status,current.token};if(!detail::same(current.token,expected))return {failure(ErrorCode::Stale,QStringLiteral("备忘录已被其他实例修改，请重新打开后查看最新内容。")),current.token};
 const auto raw=encode(next);if(raw.isEmpty()||raw.size()>MaxBytes)return {detail::io(QStringLiteral("备忘录数据超出保存限制。")),expected};
 QSaveFile file(path);file.setDirectWriteFallback(false);if(!file.open(QIODevice::WriteOnly))return {detail::io(QStringLiteral("打开备忘录保存文件失败：%1").arg(file.errorString())),expected};
 const qint64 written=file.write(raw);
 if(written!=raw.size()){file.cancelWriting();return {detail::io(QStringLiteral("备忘录写入不完整，原件已保留。")),expected};}
 auto beforeCommit=load(path);if(!beforeCommit.status.ok()||!detail::same(beforeCommit.token,expected)){file.cancelWriting();return {failure(ErrorCode::Stale,QStringLiteral("保存期间文件发生变化，未覆盖新内容。")),beforeCommit.token};}
 if(!file.commit())return {detail::io(QStringLiteral("提交备忘录失败，原件已保留：%1").arg(file.errorString())),expected};
 auto after=load(path);if(!after.status.ok()||after.token.sha256!=QCryptographicHash::hash(raw,QCryptographicHash::Sha256))return {failure(ErrorCode::Stale,QStringLiteral("保存后的文件发生变化，请重新载入。")),after.token};return {{},after.token};
}
}
