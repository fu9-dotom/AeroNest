<p align="center">
  <img src="resources/AeroNest.svg" width="84" alt="AeroNest 图标">
</p>
<h1 align="center">AeroNest</h1>
<p align="center">在 Windows 11 原生桌面上，用卡片整理应用、文件和待办。</p>
<p align="center">
  <strong><a href="https://github.com/fu9-dotom/AeroNest/releases/download/v0.8.9/AeroNest-0.8.9-Win11-x64.exe">下载 v0.8.9 · Windows 11 x64</a></strong>
  &nbsp;·&nbsp; <a href="docs/USAGE.md">使用指南</a>
  &nbsp;·&nbsp; <a href="CHANGELOG.md">更新记录</a>
  &nbsp;·&nbsp; <a href="docs/BUILD.md">从源码构建</a>
</p>

![AeroNest 桌面预览：左侧是常用应用与项目文件，右侧是时钟、周历和备忘录](docs/images/desktop.png)

**整理图标，不搬动文件。** 把桌面项目拖入卡片，原生桌面上的对应图标会暂时隐藏。拖回桌面、删除卡片或正常退出时，图标重新出现，文件路径不变。上图使用示例数据，首次启动不会自动收纳你的文件。

## 快速开始

适用于 **Windows 11 x64** 和系统自带的 Explorer 桌面。便携版已包含 Qt 和运行库，使用普通用户账户即可。

1. 在 [Releases](https://github.com/fu9-dotom/AeroNest/releases/latest) 的 **Assets** 中下载 `AeroNest-0.8.9-Win11-x64.exe`。`Source code` 是源码，不是运行包。
2. 双击自解压包，选择可写位置，点击「开始解压」。保留生成的 `AeroNest-0.8.9` 文件夹内的全部文件。
3. 打开文件夹，运行 `AeroNest.exe`。先试着把一个快捷方式拖进右侧栏，再双击打开。想改成网格，右键选择「切换为快捷方式网格」。

> **从旧版升级**：从托盘正常退出旧版，备份程序旁的 `data/` 文件夹。将新版解压到新目录，在首次启动前复制旧版 `data/` 到新版 `AeroNest.exe` 旁。若已设置桌面快捷方式或开机启动，请一并更新入口。不要混用两版的 EXE 和 DLL。

## 桌面布局

### 用标签页切换工作区

右键卡片选择「合并为标签页」，再选择另一张卡片。文件和快捷方式可以混合分组，备忘录和时钟独立显示。下图上排是左右两组竖向标签，下排是它们收起后的状态。

![两组卡片的展开与收起状态：应用标签靠左，文件标签靠右，收起后保留标签名称](docs/images/tabs.png)

| 想做什么 | 操作 |
| :--- | :--- |
| 左边放应用，右边放文件 | 把两组卡片拖到屏幕两侧，在「标签位置」中分别选择左侧、右侧 |
| 腾出桌面空间 | 把独立的文件卡或快捷方式卡切换为侧边栏，拖动顶部手柄贴靠屏幕边缘 |
| 固定布局 | 拖动边缘调整大小，再点图钉锁定位置与尺寸；卡片内容仍可操作 |
| 快速找到项目 | 右键「搜索」，输入名称，选择「定位」跳到所在卡片和标签页 |

### 待办、提醒与外观

在备忘录左下角点「写一条」，添加任务、备注、截止时间和提醒。收起后仍能看到最近的截止时间或逾期数。**定时提醒需要 AeroNest 保持运行。**

![备忘录外观设置和示例：调节透明度、任务字号，预览冰蓝与深色纸张](docs/images/appearance.png)

右键卡片打开「外观」，可以单独调整颜色和透明度。文件列表与备忘录可以分别设置字号。时钟显示本地时间和本周日期；天气默认关闭，不自动定位。

## 常用操作

| 操作 | 鼠标或键盘 |
| :--- | :--- |
| 选择多项 | 在卡片空白处拖框，或按住 `Ctrl` 点选、`Shift` 连选 |
| 全选 / 取消选择 | `Ctrl+A` / `Esc` |
| 批量移入或拖回桌面 | 从选中的任意一项开始拖动。卡片内重排和跨卡片移动按单项操作 |
| 切换标签页 | 在标题栏滚动滚轮，或聚焦卡片后按 `Ctrl+Tab` / `Ctrl+Shift+Tab` |

## 数据与排查

- **本地数据**：布局、外观、备忘录和城市设置默认保存在程序旁的 `data/`。更换电脑时，原来的文件路径和快捷方式目标也需要在新电脑上可用。
- **环境检查**：运行 `Check-AeroNest.cmd` 检查运行库和桌面环境。预检不会整理桌面。详细步骤见[使用指南](docs/USAGE.md)。
- **合盖唤醒**：v0.8.9 会复核桌面状态，自动收回身份确认无误的重复图标。若显示「桌面同步已暂停」，请从托盘正常退出后重新打开，无需重新拖入。
- **可选天气**：主动搜索和选择城市后，天气服务会使用城市名和城市中心坐标。详见[第三方声明](THIRD-PARTY-NOTICES.md)。

## 开发与许可

AeroNest 使用 C++17、Qt 6.10.3 和 MSVC 2022。构建要求、PowerShell 命令和源码结构见[构建指南](docs/BUILD.md)。

AeroNest 目前未指定项目许可证。第三方组件按各自的许可条款使用，见[第三方许可](LICENSES/)和 [ElaWidgetTools 来源与修改](https://github.com/fu9-dotom/AeroNest/blob/main/third_party/ElaWidgetTools/UPSTREAM.md)。
