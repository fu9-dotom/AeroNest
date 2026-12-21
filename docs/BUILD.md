# 从源码构建 AeroNest

[返回首页](../README.md) · [使用指南](USAGE.md) · [更新记录](../CHANGELOG.md)

只想使用软件？从 [Releases](https://github.com/fu9-dotom/AeroNest/releases/latest) 下载 Windows 11 x64 自解压包即可。以下步骤用于构建完整的便携目录，不生成自解压外壳。

## 环境要求

| 组件 | 要求 |
| :--- | :--- |
| 系统 | Windows 11 原生 x64，使用系统自带的 Explorer 桌面 |
| 编译器 | Visual Studio 2022，安装「使用 C++ 的桌面开发」、MSVC x64 工具链、Windows SDK 和 x64 可再发行文件 |
| CMake | 3.21 或更新版本，确保在 PowerShell 中可以运行 `cmake` |
| Qt | **Qt 6.10.3 / MSVC 2022 64 位**，含 Core、Gui、Widgets、Network 和同版本的 WidgetsPrivate 开发头文件 |
| 其他 | Git、Windows PowerShell。仓库已包含固定版本的 ElaWidgetTools |

Qt 版本需要与工程配置完全一致。将 `QT_ROOT` 设为 Qt SDK 中的 `msvc2022_64` 目录，不要指向 `bin` 或 MinGW 目录。

## 编译、打包与预检

在 PowerShell 中运行。按实际安装位置修改 `$env:QT_ROOT`。打包脚本仅接受**尚不存在**的目标目录。

```powershell
git clone https://github.com/fu9-dotom/AeroNest.git
if ($LASTEXITCODE) { throw "Clone failed" }
Set-Location AeroNest

# 如需复现 0.8.9，请先执行：git switch --detach v0.8.9
$env:QT_ROOT = 'D:\Qt\6.10.3\msvc2022_64'
$build = Join-Path $PWD 'build'
$out = Join-Path $PWD 'dist\AeroNest-0.8.9-win11-x64'

powershell -NoProfile -File .\scripts\Build.ps1 -QtRoot "$env:QT_ROOT" -BuildDirectory "$build"
if ($LASTEXITCODE) { throw "Build failed" }

powershell -NoProfile -File .\scripts\Package.ps1 -QtRoot "$env:QT_ROOT" -BuildDirectory "$build" -Destination "$out"
if ($LASTEXITCODE) { throw "Packaging failed" }

powershell -NoProfile -File "$out\Check-AeroNest.ps1"
if ($LASTEXITCODE) { throw "Preflight failed" }
```

看到 `AERONEST_PREFLIGHT=PASS` 后，在 `$out` 目录中启动 `AeroNest.exe`。预检不会收纳图标或连接桌面后端。请保留整个运行目录中的 DLL、插件、文档和清单，不要只复制主程序。

重新打包时换一个新的 `$out` 路径，避免覆盖正在使用的版本或 `data/`。

## 工程结构

| 目录 | 内容 |
| :--- | :--- |
| `src/ui/` | 卡片窗口、标签页、侧边栏、备忘录、时钟、托盘与设置 |
| `src/core/` | 布局、绘制、选择、拖放与运行环境检查 |
| `src/bridge/` | Windows 原生桌面会话及图标恢复 |
| `src/tools/` | 布局验证和迁移工具 |
| `scripts/` | 构建、便携包部署和环境预检 |
| `third_party/` | 固定版本的 ElaWidgetTools、资源与兼容性修改 |

第三方组件的来源与授权见[第三方声明](../THIRD-PARTY-NOTICES.md)。
