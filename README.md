<p align="center">
  <img src="resources/AeroNest.svg" width="76" alt="AeroNest">
</p>

<h1 align="center">AeroNest</h1>

<p align="center">Windows 11 桌面整理工具。把图标拖进卡片，文件留在原处。</p>

<p align="center">
  <strong><a href="https://github.com/fu9-dotom/AeroNest/releases/download/v1.0.0/AeroNest-1.0.0-Win11-x64.exe">下载 1.0.0 · Windows 11 x64</a></strong>
  &nbsp; · &nbsp; <a href="docs/USAGE.md">使用指南</a>
  &nbsp; · &nbsp; <a href="CHANGELOG.md">更新记录</a>
  &nbsp; · &nbsp; <a href="docs/BUILD.md">从源码构建</a>
</p>

<p align="center">
  <img src="docs/images/desktop.png" width="780" alt="桌面布局示例：左侧放常用应用和项目资料，右侧放周历和备忘录">
</p>

## 开始使用

1. 在 [Releases](https://github.com/fu9-dotom/AeroNest/releases/tag/v1.0.0) 下载 `.exe` 自解压包。双击运行，选好位置，点「开始解压」。
2. 点「启动 AeroNest」。以后直接打开解压目录里的 `AeroNest.exe`。
3. 从桌面拖一个快捷方式到右侧栏，双击就能打开。想用网格，右键选「切换为快捷方式网格」。

首次启动时卡片是空的。拖进卡片的图标会在桌面上暂时隐藏，拖出来或正常退出后就会重新显示。原文件的路径不变。

**从旧版升级**：先从托盘退出旧版，备份旧目录下的 `data/`。将新版解压到新目录，首次启动前把 `data/` 复制到新版 `AeroNest.exe` 旁。如果用了桌面快捷方式或开机启动，记得把入口也换成新版。

## 桌面卡片

下图左边是常用应用，右边是项目文件。每组只展开一页，收起后也能看见标签名。

![应用的标签靠左，文件的标签靠右。下方是两组卡片收起后的样子](docs/images/tabs.png)

右键卡片，选「标签页 → 合并为标签页」，再选另一张卡片。文件和快捷方式可以放在同一组。

| 操作 | 方法 |
| --- | --- |
| 批量整理 | 在空白处拖框，或按住 `Ctrl` 逐个选中，再一起拖入或拖出 |
| 固定卡片 | 点标题栏的图钉，锁住位置和大小 |
| 切换标签 | 在标题栏滚动滚轮，或按 `Ctrl + Tab` |
| 找文件 | 右键选「搜索」，输入文件名，点「定位」 |

在备忘录左下角点「写一条」，可以加备注、设截止时间和提醒。收起后也能看到最近的截止时间或逾期数。定时提醒需要 AeroNest 保持运行。

## 灵动岛

右键卡片，在「设置中心 → 灵动岛」打开开关。鼠标移到屏幕顶部的胶囊上，工作台就会展开，移开后自动收起。点左下角的锁可保持展开。要让灵动岛始终显示在其他窗口上方，右键勾选「始终置顶」。

![展开的灵动岛：AI 编队、Git、会话、端口、系统、翻译和专注计时](docs/images/island.png)

点右下角的「＋」选择组件、拖动排序。鼠标放在灵动岛上，按住 `Ctrl` 滚动滚轮即可[调整大小](docs/images/island-scale.png)（75%～150%）。

### 会话与用量

在「设置中心 → Agent 接入」按需开启 Codex、Claude Code、Antigravity、Hermes 或 DeepSeek Harness。点「AI 编队」底部的图标切换来源。在「会话」里，可以按项目查找近 30 天的本机记录。

| 会话记录 | 配额与费用 |
| --- | --- |
| ![按标题、项目或 Agent 查找会话](docs/images/history.png) | ![按模型和项目查看用量，订阅配额单独显示](docs/images/costs.png) |

图中使用示例数据。上下文占用不代表任务进度，按 API 单价估算的费用也不是实际账单。[数据来源与统计方式](docs/CODEX.md)

### 翻译

点「翻译」右上角的箭头打开双栏窗口，按 `Enter` 翻译，`Shift + Enter` 换行。中间的箭头用来交换语言。

<p align="center">
  <img src="docs/images/tools.png" width="740" alt="翻译窗口：左侧输入英文，右侧显示中文译文">
</p>

默认使用 Google 翻译，也能接入本机的 Ollama 或 LM Studio。划词、截图和「粘贴并翻译」会把文字提交给所选服务。[配置与快捷键](docs/TRANSLATION.md)

## 参考与致谢

灵动岛的悬停展开、组件布局和 Agent 状态展示参考了 [Toprail](https://github.com/CuO-kokomi/toprail)。感谢作者分享设计与源码。

AeroNest 使用 C++17 和 Qt 6 开发。第三方组件及许可见[第三方声明](THIRD-PARTY-NOTICES.md)。
