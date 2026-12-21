<p align="center">
  <img src="resources/AeroNest.svg" width="92" alt="AeroNest">
</p>
<h1 align="center">AeroNest</h1>
<p align="center">把常用文件、应用和待办放在 Windows 原生桌面上。</p>
<p align="center"><b>0.8.6</b> · Windows 11 x64 · C++17 · Qt 6.10.3</p>

把桌面上的文档拖进文件卡片，把应用收进一列侧边栏，再把今天要交的作业记在便笺上。**卡片保存的是引用，不移动原文件。** 拖入后，桌面临时隐藏对应图标；拖出、删除卡片或正常退出时，图标回到原生桌面。

## 四种桌面组件

| 组件 | 怎么用 |
| --- | --- |
| 文件 | 长条列表展示文件名，也能切换成左侧或右侧的单列侧边栏。悬停读完整名称，按名称或类型排序。 |
| 快捷方式 | 在网格和侧边栏之间切换。拖侧栏顶部手柄可贴靠屏幕左侧或右侧，收起后同时显示卡片名和应用图标。 |
| 备忘录 | 写下任务和备注，设置截止时间与提醒。收起后仍能看到最近的截止时间或逾期数。提醒需要 AeroNest 运行。 |
| 时钟与周历 | 查看本地时间和本周日期。天气默认关闭，选择城市后才会查询。 |

右键卡片可新建、重命名或调整外观。图钉锁定位置和尺寸，仍然可以操作内容。快捷方式和文件都支持框选、Ctrl 点选、Shift 连选以及整组拖入、拖出。

## 文件侧边栏

右键独立文件卡 → **切换为侧边栏** → **左侧停靠** 或 **右侧停靠**。想换边，右键 **侧边栏位置**；想看长文件名，选 **切换为文件列表**。两种视图共享内容和顺序，各自记住位置、大小、折叠和滚动进度。

## 一个位置，多个标签

右键「常用软件」→ **合并为标签页** →「课程资料」。两个卡片现在共用一个窗口，点标签名就能在快捷方式网格和文件列表之间切换。也可以右键直接 **新建标签页**，或用 **拆出当前页** 恢复为独立卡片。备忘录和时钟仍独立显示。

从文件侧边栏新建标签页，默认类型为「文件」。从停靠在右侧的文件栏合并或新建第一页时，组内标签默认在右侧，文件以列表显示。拆出时恢复原来的侧边栏。

**左边放软件，右边放文件**：把快捷方式卡和文件卡分别合并成两组，自己拖动、调整大小。右键软件组 →「标签位置」→「左侧（竖向）」，文件组选择「右侧（竖向）」。名称仍横着读，切换标签位置不移动卡片。

文件和快捷方式不再共用 512 项的收纳上限。每个桌面项目只记录一次；拖出后可以再次收纳。折叠不隐藏名字，标签放不下时点「…」查看全部。

## 开始使用

**已有便携包**：把整个文件夹解压到可写位置，先运行 `Check-AeroNest.cmd`，再双击 `AeroNest.exe`。请保留同目录的 DLL 和插件。GitHub 的 **Code → Download ZIP** 下载的是源码，不是可执行程序。

**从源码构建**：在 Windows 11 原生 x64 电脑上安装 Visual Studio 2022（使用 C++ 的桌面开发、Windows SDK、x64 运行库）、CMake 3.21 或更高版本，以及 **Qt 6.10.3 MSVC 2022 64 位**。Qt 需要 Core、Gui、Widgets、Network 和匹配的 WidgetsPrivate 开发头文件。仓库内已包含固定版本的 ElaWidgetTools，无需另外获取。

在能找到 `cmake` 的 PowerShell 中，将环境变量 `QT_ROOT` 设为 Qt SDK 的 `msvc2022_64` 目录，再执行：

```powershell
git clone https://github.com/fu9-dotom/AeroNest.git
cd AeroNest
$qt = $env:QT_ROOT
$build = Join-Path $PWD 'build'
$out = Join-Path $PWD 'dist/AeroNest-0.8.6-win11-x64'

powershell -NoProfile -File .\scripts\Build.ps1 -QtRoot "$qt" -BuildDirectory "$build"
if ($LASTEXITCODE) { throw "Build failed" }
powershell -NoProfile -File .\scripts\Package.ps1 -QtRoot "$qt" -BuildDirectory "$build" -Destination "$out"
if ($LASTEXITCODE) { throw "Packaging failed" }
powershell -NoProfile -File "$out\Check-AeroNest.ps1"
```

打包目录必须是新目录。预检会校验包内文件、运行库和桌面环境，并在本地生成报告，不连接桌面后端或整理图标。通过后，从 `$out` 目录运行 `AeroNest.exe`。使用普通用户账号即可。

## 数据与升级

- 使用系统自带的 Explorer 桌面。首次启动不自动收纳桌面文件。退出请使用托盘菜单中的「退出 AeroNest」。
- 布局、外观、任务和城市设置默认保存在程序旁的 `data/`。升级前正常退出并备份该目录，完整部署新版本，再复制数据。使用标签组后布局会升级，退回旧版请用原先的备份。不要混用不同版本的 EXE 和 DLL，也不要同时启动两份。
- 天气不自动定位。手动搜索城市会把关键词发给 Open-Meteo；选定后使用城市中心坐标查询天气。可在时钟菜单中关闭并清除城市。
- 同一卡片内可以整组选中并拖回桌面，跨卡片移动和重排按单项操作。若系统开启自动排列或桌面空位不足，先检查桌面布局。

## 项目结构

| 目录 | 内容 |
| --- | --- |
| [src/ui](src/ui) | 卡片交互、侧边栏、备忘录、设置与托盘 |
| [src/core](src/core) | 布局、绘制、拖放和运行环境检查 |
| [src/bridge](src/bridge) · [src/tools](src/tools) | 原生桌面交互与布局迁移工具 |
| [scripts](scripts) | Release 构建、便携包部署和预检 |
| [third_party](third_party) | 固定版本的 ElaWidgetTools、资源与兼容性补丁 |

[使用指南](docs/USAGE.md) · [更新记录](CHANGELOG.md) · [第三方声明](THIRD-PARTY-NOTICES.md) · [第三方许可](LICENSES/)

AeroNest 本身暂未指定开源许可证。第三方组件按各自的许可条款使用；ElaWidgetTools 的版本与修改见 [UPSTREAM.md](third_party/ElaWidgetTools/UPSTREAM.md)。
