#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QString>
#include <QTemporaryFile>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>
#include <shlobj.h>
#include <wrl/client.h>

namespace productivity {

struct StartupStatus {
    bool enabled=false;
    bool managed=true;
    QString error;
};

struct LaunchSpec {
    QString executable, arguments, workingDirectory, iconPath;
};

class StartupPreference {
public:
    explicit StartupPreference(LaunchSpec expected, QString linkPathOverride=QString{})
        : expected_(std::move(expected)) {
        if (!linkPathOverride.isEmpty()) {
            path_=QFileInfo(linkPathOverride).absoluteFilePath();
            return;
        }

        PWSTR startup=nullptr;
        const HRESULT hr=SHGetKnownFolderPath(FOLDERID_Startup,KF_FLAG_DONT_VERIFY,nullptr,&startup);
        if (SUCCEEDED(hr) && startup && *startup)
            path_=QDir(QString::fromWCharArray(startup)).filePath(QStringLiteral("AeroNest.lnk"));
        CoTaskMemFree(startup);
        if (path_.isEmpty())
            pathError_=hresult(QStringLiteral("无法确定当前用户的启动文件夹"),FAILED(hr)?hr:E_UNEXPECTED);
    }

    StartupStatus status() const { return inspect(path_).status; }
    QString linkPath() const { return path_; }

    bool setEnabled(bool enabled, QString* error) {
        if (error) error->clear();
        const auto fail=[error](const QString& message) {
            if (error) *error=message;
            return false;
        };

        auto current=inspect(path_);
        if (!current.status.managed) return fail(current.status.error);
        const auto target=native(path_);
        if (!enabled) {
            if (!current.status.enabled) return true;
            if (DeleteFileW(target.c_str())) return true;
            const DWORD code=GetLastError();
            return fail(winError(QStringLiteral("移除启动快捷方式失败"),code));
        }
        if (current.status.enabled && matchesIcon(current)) return true;
        if (!staReady()) return fail(apartmentError());
        if (!validLaunch()) return fail(QStringLiteral("启动目标、工作目录或参数无效。"));

        const QDir folder=QFileInfo(path_).absoluteDir();
        if (!folder.exists() && !QDir().mkpath(folder.absolutePath()))
            return fail(QStringLiteral("创建启动文件夹失败。"));

        // Use the same directory for an atomic rename, but never stage another .lnk.
        QString stagePath;
        const auto removeStage=qScopeGuard([&]{if (!stagePath.isEmpty()) QFile::remove(stagePath);});
        {
            QTemporaryFile stage(folder.filePath(QStringLiteral(".aeronest-XXXXXX.tmp")));
            if (!stage.open()) return fail(QStringLiteral("创建临时启动文件失败：%1").arg(stage.errorString()));
            stagePath=stage.fileName();
            stage.setAutoRemove(false);
            // QTemporaryFile::close alone can retain the Windows file handle.
        }
        const auto source=native(stagePath);
        const HRESULT saved=save(source);
        if (FAILED(saved)) return fail(hresult(QStringLiteral("保存临时启动快捷方式失败"),saved));
        const auto verified=inspect(stagePath);
        if (!verified.status.enabled || !verified.status.managed || !matchesIcon(verified)) {
            const QString reason=!verified.status.error.isEmpty()?verified.status.error:
                QStringLiteral("回读的启动图标与预期不符。");
            return fail(QStringLiteral("核对临时启动快捷方式失败：%1").arg(reason));
        }

        // Saving the temporary link can take time; recheck the destination directly
        // before replacement. For a previously absent file use non-replacing rename.
        current=inspect(path_);
        if (!current.status.managed) return fail(current.status.error);
        if (current.status.enabled && matchesIcon(current)) return true;
        const DWORD flags=MOVEFILE_WRITE_THROUGH|(current.status.enabled?MOVEFILE_REPLACE_EXISTING:0u);
        if (!MoveFileExW(source.c_str(),target.c_str(),flags))
            return fail(winError(QStringLiteral("替换启动快捷方式失败"),GetLastError()));
        return true;
    }

private:
    using ShellLink=Microsoft::WRL::ComPtr<IShellLinkW>;
    using PersistFile=Microsoft::WRL::ComPtr<IPersistFile>;
    struct Inspection {
        StartupStatus status;
        LaunchSpec launch;
        int iconIndex=0;
    };

    static constexpr wchar_t marker_[]=L"AeroNest startup";

    static std::wstring native(const QString& path) {
        return QDir::toNativeSeparators(path).toStdWString();
    }

    static QString hresult(const QString& operation, HRESULT status) {
        return QStringLiteral("%1（0x%2）").arg(operation).arg(static_cast<quint32>(status),8,16,QLatin1Char('0'));
    }

    static QString winError(const QString& operation, DWORD error) {
        return hresult(operation,HRESULT_FROM_WIN32(error));
    }

    static QString apartmentError() {
        return QStringLiteral("当前线程未初始化 OLE 单线程环境。");
    }

    static bool staReady() {
        // ShellLink requires COM; production already calls OleInitialize on
        // this STA. Check the actual calling apartment, without reinitializing it.
        APTTYPE type;
        APTTYPEQUALIFIER qualifier;
        return CoGetApartmentType(&type,&qualifier)==S_OK
            && (type==APTTYPE_STA || type==APTTYPE_MAINSTA);
    }

    static HRESULT createLink(ShellLink& link, PersistFile& file) {
        const HRESULT result=CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,
                                               IID_PPV_ARGS(link.GetAddressOf()));
        return FAILED(result)?result:link.As(&file);
    }

    static Inspection unconfirmed(const QString& error) { return {{false,false,error},{}}; }

    Inspection inspect(const QString& path) const {
        if (path.isEmpty()) return unconfirmed(pathError_);
        const auto name=native(path);
        const DWORD attributes=GetFileAttributesW(name.c_str());
        if (attributes==INVALID_FILE_ATTRIBUTES) {
            const DWORD code=GetLastError();
            if (code==ERROR_FILE_NOT_FOUND || code==ERROR_PATH_NOT_FOUND) return {};
            return unconfirmed(winError(QStringLiteral("无法读取启动快捷方式属性"),code));
        }
        if (attributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))
            return unconfirmed(QStringLiteral("启动位置已有目录或重解析项，未做修改。"));
        if (!staReady()) return unconfirmed(apartmentError());

        ShellLink link;
        PersistFile file;
        HRESULT hr=createLink(link,file);
        if (SUCCEEDED(hr)) hr=file->Load(name.c_str(),STGM_READ|STGM_SHARE_DENY_WRITE);
        if (FAILED(hr)) return unconfirmed(hresult(QStringLiteral("已有启动文件无法确认归属"),hr));

        // Shell Link StringData has at most 65,535 UTF-16 code units. Include
        // one extra code unit for the terminator; do not use a MAX_PATH buffer
        // for the description or the actual command arguments.
        constexpr int capacity=65536;
        std::vector<wchar_t> buffer(capacity);
        hr=link->GetDescription(buffer.data(),capacity);
        if (hr!=S_OK || QString::fromWCharArray(buffer.data())!=QString::fromWCharArray(marker_))
            return unconfirmed(QStringLiteral("已有启动快捷方式不属于桌面卡片，未做修改。"));

        Inspection result{{true,true,{}},{}};
        auto read=[&](QString& output, const auto& getter) {
            buffer[0]=0;
            const HRESULT value=getter(buffer.data(),capacity);
            if (SUCCEEDED(value)) output=QString::fromWCharArray(buffer.data());
            return SUCCEEDED(value);
        };
        if (!read(result.launch.executable,[&](auto* p,int n){return link->GetPath(p,n,nullptr,SLGP_RAWPATH);}) ||
            !read(result.launch.arguments,[&](auto* p,int n){return link->GetArguments(p,n);}) ||
            !read(result.launch.workingDirectory,[&](auto* p,int n){return link->GetWorkingDirectory(p,n);}) ||
            !read(result.launch.iconPath,[&](auto* p,int n){return link->GetIconLocation(p,n,&result.iconIndex);}) ||
            result.launch.executable.isEmpty())
            return unconfirmed(QStringLiteral("已有启动快捷方式内容不完整，未做修改。"));
        if (!matchesLaunch(result.launch))
            return unconfirmed(QStringLiteral("已有启动快捷方式的目标、启动参数或工作目录与当前程序不符，未做修改。"));
        return result;
    }

    HRESULT save(const std::wstring& path) const {
        ShellLink link;
        PersistFile file;
        HRESULT hr=createLink(link,file);
        if (SUCCEEDED(hr)) hr=link->SetPath(native(expected_.executable).c_str());
        if (SUCCEEDED(hr)) hr=link->SetDescription(marker_);
        if (SUCCEEDED(hr)) hr=link->SetArguments(expected_.arguments.toStdWString().c_str());
        if (SUCCEEDED(hr)) hr=link->SetWorkingDirectory(native(expected_.workingDirectory).c_str());
        if (SUCCEEDED(hr) && !expected_.iconPath.isEmpty())
            hr=link->SetIconLocation(native(expected_.iconPath).c_str(),0);
        return SUCCEEDED(hr)?file->Save(path.c_str(),FALSE):hr;
    }

    static bool samePath(const QString& left, const QString& right) {
        return QDir::cleanPath(QDir::fromNativeSeparators(left))
            .compare(QDir::cleanPath(QDir::fromNativeSeparators(right)),Qt::CaseInsensitive)==0;
    }

    bool matchesLaunch(const LaunchSpec& actual) const {
        return samePath(actual.executable,expected_.executable) && actual.arguments==expected_.arguments
            && samePath(actual.workingDirectory,expected_.workingDirectory);
    }

    bool matchesIcon(const Inspection& actual) const {
        return expected_.iconPath.isEmpty()
            || (actual.iconIndex==0 && samePath(actual.launch.iconPath,expected_.iconPath));
    }

    bool validLaunch() const {
        return QDir::isAbsolutePath(expected_.executable) && QDir::isAbsolutePath(expected_.workingDirectory)
            && (expected_.iconPath.isEmpty() || QDir::isAbsolutePath(expected_.iconPath))
            && !expected_.executable.contains(QChar::Null) && !expected_.workingDirectory.contains(QChar::Null)
            && !expected_.iconPath.contains(QChar::Null) && !expected_.arguments.contains(QChar::Null);
    }

    LaunchSpec expected_;
    QString path_;
    QString pathError_;
};

} // namespace productivity
