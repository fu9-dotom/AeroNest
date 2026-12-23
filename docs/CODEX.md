# AeroNest 顶部工作台

[首页](../README.md) · [使用指南](USAGE.md)

右键卡片 →「设置中心 → 灵动岛」，打开右上角的开关。开关只需打开一次。以后启动 AeroNest 时，胶囊会出现在屏幕上方；最小化或关闭设置窗口不会收走胶囊。

![单页工作台示例](images/island.png)

## 胶囊与工作台

- **位置**：默认比例下，顶端的小胶囊宽 78、高 36 个逻辑像素。在当前屏幕水平居中，右边放了文件卡也不偏移。打开「避开顶部性能栏」只会下移。
- **展开**：移到胶囊上直接展开，点击也能展开。鼠标在哪张卡片上，哪张就上浮、提亮。按 `Esc` 或点收起箭头回到胶囊。任务状态变化只更新图标，不会弹出摘要条。
- **收起**：移开约 0.14 秒后收起，移回、拖动、锁定或编辑时保持展开。在「灵动岛 → 悬停与位置」分别控制悬停展开、移开收起、动效和顶部留白。
- **缩放**：工作台从顶部中心展开或收起。中途移回会从当前尺寸继续；关闭动效或按键盘快捷键时直接切换。右键「大小」可选预设，Ctrl 加滚轮每格调 5%，设置中心可在 75% 到 150% 之间微调。
- **始终置顶**：默认开启，关闭后其他窗口可以覆盖灵动岛。它与「固定展开」是两个独立的开关。
- **外观**：在「灵动岛 → 外观与组件 → 颜色与透明度」点色板，或输入 `#RRGGBB` 后按回车。透明度为 0–85%，拖动时先预览，松手保存。为保留前景对比度，过亮的底色会压暗。Windows 关闭透明效果时改用实底。此项不修改桌面卡片和翻译窗。
- **组件**：点「＋」管理组件。拖动列表排序，也能选中行后点上移、下移，按空格切换显示。至少留一项，窄屏时自动换行。所有 Agent 共用一张卡，按第一个已选 Agent 的位置排列；其他标签在卡片底部居中。开启「Agent 接入 → 单栏模式」可切回旧的单栏模式并暂停其他来源。

![管理组件](images/components.png)

## AI 编队

在「设置中心 → Agent 接入」分别开启 Codex 或 Claude Code 本机状态，并在工作台保留对应组件。Antigravity、Hermes、DSH 默认不读取；在「Agent 接入」打开对应开关，或在「管理组件」勾选相应标签，即可启用该来源。移除标签即暂停该来源。原有的 Codex Hook 仍可单独使用；它只报告事件和项目简称，可能没有会话标题、上下文或用量。

1. **筛选 Agent**。选择多个 Agent 后，四格图标显示所有来源，点其他图标可单独查看。待确认或待输入的会话优先。列表一次显示三行，滚轮或左右箭头逐行翻看。鼠标停在会话上可看项目、模型和统计；点击只在岛内选中，不会跳转。
2. **查看用量**。右上角显示当前会话的上下文占用，不代表任务完成度。混排时，如果有缓存统计，下方细条显示缓存命中占输入的比例，旁边的时间是本轮用时。没有缓存数据时，按实际读数显示账号额度或上下文占用。
3. **查看项目明细**。点用量条上的柱状图或「项目用量」，按工作目录查看当前 Agent 的统计。点项目看输入、缓存命中和输出。点左箭头返回，再点「返回会话」。账号额度由各项目共享，鼠标停留可看重置时间。下图展示同一张卡的三种状态。

![会话、项目用量与明细示例](images/usage.png)

统计范围为**最近 30 分钟内有活动的会话**，取每条会话最近一次报告的累计 Token，既不是过去 30 分钟的增量，也不是全历史账单。按会话去重。若只有最近一次读数或部分会话缺数据，用「≥」标出已知部分；没有数据时显示「—」，不猜测费用。不同 Agent 的账本互相独立。

「待确认」「待输入」取决于最近可识别的信号。「已完成」表示这一轮结束，而非整个项目完成。中断、失败、缺少可靠状态会分开标注。

## 会话

卡片显示最近两条记录，项目名在上、会话标题在下。点一条可在列表里选中它。选择「全部 … 条会话」后，可以用标题、项目名或 Agent 名筛选，比如 `Codex 布局`。同项目不同会话分别保留；没有标题时显示「未命名会话」。

![会话搜索示例](images/history.png)

默认看近 30 天。读取较慢时会显示“读取中”；如果索引被占用，会保留上次成功读取的记录，可以点击「刷新」重试。顶部可按时间、Agent、项目并列筛选，搜索还支持模型名。列表只取已开启的来源，最多 512 条。Codex 先排除归档和子任务，再按最近更新时间排序；没有兼容的线程库时退回标题索引。Claude Code 优先使用项目的 `sessions-index.json`，缺失时读取该项目主会话文件首尾的元数据。仅启用 Hook 时不读取本地 Codex 历史。标题不取自首条聊天内容。

## 配额与费用

点「… → 配额与费用」、右键胶囊，或从会话窗口切到同名页。本机记录里有未过期的配额时，也会同步到配额卡片。要常驻工作台，在「灵动岛 → 外观与组件」里勾选「配额与费用」。

![配额与费用示例](images/costs.png)

- **订阅配额**取 Codex 本机报告的有效剩余比例与重置时间，按账号共享。缺失或过期时不推算。
- **模型和项目**按发生活动的本地日期统计。近 7 天和近 30 天包含今天，最近 1 小时为滚动窗口。点击上方时间卡切换。项目按工作目录末级名称归类。
- **等价费用**按[OpenAI](https://developers.openai.com/api/docs/pricing/)及[Anthropic](https://platform.claude.com/docs/en/about-claude/pricing) 的标准 API 价格换算为美元。输入中的缓存读取、缓存写入与输出分别计价，不重复加上推理 Token。未知单价只显示 Token；有缺项的合计以「≥」开头。没有记录时显示「—」，不代表用量为零。实际付费以服务商为准。
- **读取时机**：只有打开费用页才在后台处理已启用的 Codex、Claude Code 本机主会话计量事件。首次统计大日志需要一些时间，后续复用内存中的增量计数，关闭时取消未完成的读取。不联网查询账号。文件缺失、日志轮换、模型切换、限额或折扣都可能造成差异。

## 端口

展开工作台时每 5 秒刷新，也可以点刷新图标。点击一行复制本机地址，例如 `127.0.0.1:5173`；超过四行时用滚轮浏览。此操作不访问服务，也不结束进程。

列表只显示当前 Windows 会话中可从本机访问的常见开发运行时（如 Node.js、Python、Java、.NET）的 TCP 监听项。按进程和端口合并 IPv4/IPv6。只绑定特定网卡、系统保留范围、常见数据库及动态高端口不列出。没有匹配结果时显示「暂无开发端口」。

## Git 和系统

**Git**：跟随项目时只读本地分支，不对自动发现的目录运行 Git。点文件夹选择你信任的工作目录后，调用本机 Git for Windows 查询暂存、未暂存、未跟踪或冲突项，以及相对上游的领先和落后数。没有上游时不能据此判断远端最新状态。不拉取、不提交。约每 12 秒刷新，或点右上角刷新；「恢复跟随」解除当次选择。仅安装在非常规目录时可能只能显示分支。

**系统**：从 Windows 读取 CPU、物理内存和活动硬件网卡总上传、下载速度。仅在组件可见且工作台展开时采样，约每 1.2 秒更新。初次采样或切换网络时，短暂显示「—」是正常的。

## 翻译

![机器翻译实际界面](images/tools.png)

- 右上角的箭头只打开窗口。点「粘贴并翻译」会读取剪贴板文字；图片先在本机识字，再把文字交给当前引擎。
- 在输入框里按 `Enter` 或 `Ctrl+Enter` 翻译，`Shift+Enter` 换行。交叉箭头交换语言和现有译文。点右侧译文可复制，拖选部分文字时不会覆盖剪贴板。
- 默认 Google 翻译。AI 可选本地服务、云端或指定的 CLI。提交前请留意窗口下方显示的服务。划词、截图等全局快捷键需自行启用。
- [语言、引擎和快捷键设置](TRANSLATION.md)

## 专注计时

25 分钟专注、5 分钟休息或正计时。可暂停、继续和重置。收起工作台时继续，切换计时模式、移除组件、切回单栏或退出程序会重置。提醒受 Windows 通知设置影响。

## 本机读取范围

AI 编队约每 5 秒更新一次，仅显示最近 30 分钟有活动的会话。10 分钟无信号的未结束会话会转为未知。每个来源最多显示 64 个近期候选。目录未发现、文件被锁、版本不兼容或仅在云端运行时，可能暂时没有读数。

| 来源 | 使用的本机元数据 |
| --- | --- |
| Codex | `CODEX_HOME`（默认 `~/.codex`）的 `sessions` 下近期 rollout 事件。按会话 ID 从 `session_index.jsonl` 获取标题，缺少标题时查本地 `state_*.sqlite` 的 threads 元数据。 |
| Claude Code | `CLAUDE_CONFIG_DIR/projects/<项目>/*.jsonl`（默认 `~/.claude/projects`），读取自定义或自动标题及最近一次用量。忽略子代理目录。 |
| Antigravity | `ANTIGRAVITY_HOME`，默认 `~/.gemini/antigravity`。只查 `conversation_summaries.db` 的会话摘要索引，不推算未公布的 Token。 |
| Hermes | `HERMES_HOME`，或从桌面「Hermes Agent」快捷方式只读定位便携版，另支持 `~/.hermes` 和本地应用目录。查看 `state.db` 的 sessions 和活动标志，使用 `desktop-ui.sqlite` 中的自定义标题。 |
| DeepSeek Harness（DSH） | `DSH_HOME`（默认 `~/.dsh`）下的 `storages/session_projcache`，仅使用近期结构化缓存，不解压原始对话事件流。 |

记录文件本身可能含正文。AI 编队实时状态初次扫描 Codex 和 Claude Code 大文件最多取首尾各 256 KiB，之后按变化增量处理。超长单行、未写完的事件或缺失字段可能影响识别。工作台仅展示会话标题、项目、状态和统计等信息，不用首条消息补标题，不保存会话副本，不上传记录，不修改客户端配置。工作目录只用于本地分组和 Git 跟随。

组件顺序、进度开关、颜色和透明度保存在布局旁的 `*.rail-v1.json`；总开关和卡片外观保存在 `*.studio-v1.json`。升级前备份程序旁的 `data/`；降级时用原版数据副本。

参考 [Toprail 的费用面板](https://github.com/CuO-kokomi/toprail/blob/main/apps/desktop/src/views/CostDashboardView.tsx)、[Toprail 的会话](https://github.com/CuO-kokomi/toprail/blob/main/apps/desktop/src/widgets/SessionHistoryWidget.tsx)、[端口](https://github.com/CuO-kokomi/toprail/blob/main/apps/desktop/src/widgets/PortMonitorWidget.tsx)、[用量视图](https://github.com/CuO-kokomi/toprail/blob/main/apps/desktop/src/views/CostDashboardView.tsx)、[Agent 标签](https://github.com/CuO-kokomi/toprail/blob/main/apps/desktop/src/widgets/AgentStatusWidget.tsx)、[翻译视图](https://github.com/CuO-kokomi/toprail/blob/main/apps/desktop/src/views/TranslatorView.tsx)、[组件清单](https://github.com/CuO-kokomi/toprail/blob/main/apps/desktop/src/widgets/index.ts)、[面板结构](https://github.com/CuO-kokomi/toprail/blob/main/apps/desktop/src/components/HudShell.tsx)、[Codex](https://github.com/CuO-kokomi/toprail/blob/main/crates/toprail-adapters/src/codex.rs)、[Claude Code](https://github.com/CuO-kokomi/toprail/blob/main/crates/toprail-adapters/src/claude_code.rs) 的交互和数据格式。AeroNest 用 C++ / Qt 单独实现，无需安装 Toprail。
