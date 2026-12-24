# 从源码构建 AeroNest

[返回首页](../README.md) · [使用指南](USAGE.md) · [更新记录](../CHANGELOG.md)

只想使用软件？从 [Releases](https://github.com/fu9-dotom/AeroNest/releases/latest) 下载 Windows 11 x64 自解压包即可。以下步骤用于构建完整的便携目录，不生成自解压外壳。

## 环境要求

| 组件 | 要求 |
| :--- | :--- |
| 系统 | Windows 11 原生 x64，使用系统自带的 Explorer 桌面 |
| 编译器 | Visual Studio 2022，安装「使用 C++ 的桌面开发」、MSVC x64 工具链、Windows 11 SDK（10.0.22621.0 或更新，含 C++/WinRT）和 x64 可再发行文件 |
| CMake | 3.21 或更新版本，确保在 PowerShell 中可以运行 `cmake` |
| Qt | **Qt 6.10.3 / MSVC 2022 64 位**，含 Core、Gui、Widgets、Network、Svg 和同版本的 WidgetsPrivate 开发头文件 |
| 可选 SDK | [Microsoft.Web.WebView2 1.0.4402.50](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.4402.50) 的原始 `.nupkg`，仅用于旧版网页渲染器 |
| 其他 | Git、Windows PowerShell。仓库已包含固定版本的 ElaWidgetTools |

Qt 版本需要与工程配置完全一致。将 `QT_ROOT` 设为 Qt SDK 中的 `msvc2022_64` 目录，不要指向 `bin` 或 MinGW 目录。

## 设置中心的构建选项

**磨砂材质**：`src/ui/studio/Frost.cpp` 通过 Windows.UI.Composition 创建背景画面和圆角裁剪，使用 SDK 提供的 CoreMessaging、Dwmapi、D2d1 和 WindowsApp。前景由 `FrostFilm.cpp` 与 Qt 绘制。无需另装 Win2D 或下载背景资源。

**默认构建**：设置中心和桌面共用 Qt 绘制的灵动岛。无需 WebView2 SDK、浏览器运行时或 Node.js。请直接使用下一节的构建命令。多组件面板和本机进度开关只在默认原生版本提供。旧网页渲染器保留单栏，不负责授权。Windows SDK 提供 IP Helper、Shell Link、WinSQLite3 及其导入库。会话索引使用系统自带的 `winsqlite3.dll`，无需另装 Qt SQL 驱动。翻译通过 Qt Network 和 Windows TLS 发出请求；默认构建还需要 Windows SDK 的 C++/WinRT 头文件、Windows OCR、SAPI、UI Automation 及 DPAPI 接口。OCR 和朗读语言由运行电脑上的 Windows 语言包提供，程序包不含模型、凭据或 CLI。Git 分支展示不依赖 Git 命令，详细状态需要用户本机安装 Git for Windows。

如需单独研究旧网页渲染器，请在不同的构建目录操作。将 NuGet 上的原始 SDK 包保存到可写的本地路径，不要解压或重打包。包的 SHA-256 必须为 `ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b`。构建时只解开头文件、x64 静态加载库和许可文本，不联网拉依赖，不需要 Node.js。

- 带 `-WebView2Package` 构建：HTML、CSS 和 JavaScript 编入 EXE，运行时使用电脑已有的 WebView2 Runtime。没有运行时时自动打开原版设置。
- 用 CMake 直接构建时，等价选项是 `-DAERONEST_WEBVIEW2_PACKAGE=<包的绝对路径>`。

## 编译、打包与预检

在 PowerShell 中运行。按实际安装位置修改 `$env:QT_ROOT`。打包脚本仅接受**尚不存在**的目标目录。

```powershell
# 在含 CMakeLists.txt 的 1.0.1 源码目录下运行

$env:QT_ROOT = 'D:\Qt\6.10.3\msvc2022_64'
$build = Join-Path $PWD 'build'
$out = Join-Path $PWD 'dist\AeroNest-1.0.1-win11-x64'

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
| `src/ui/studio/` | 顶部工作台、会话索引、本机计量、开发端口、五种 Agent 的本机进度和项目统计、原生设置中心、本地选项与可选的旧版网页渲染器 |
| `src/core/` | 布局、绘制、选择、拖放与运行环境检查 |
| `src/bridge/` | Windows 原生桌面会话及图标恢复 |
| `src/tools/` | 布局验证、迁移工具和可选的旧版事件中继。本机进度模式不使用中继 |
| `scripts/` | 构建、便携包部署和环境预检 |
| `third_party/` | 固定版本的 ElaWidgetTools、资源与兼容性修改 |

第三方组件的来源与授权见[第三方声明](../THIRD-PARTY-NOTICES.md)。
