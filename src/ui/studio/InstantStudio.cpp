#include "StudioWindow.hpp"
#include "StudioControls.hpp"
#include "Dashboard.hpp"
#include "StudioPreview.hpp"
#include "StudioGlass.hpp"
#include "rail/StatusTemplates.hpp"
#include <QFileInfo>
#include <QGridLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QApplication>
#include <QJsonArray>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTimer>
#include <QWindow>
#include <array>
#include <utility>

namespace studio {
namespace {
using ui::horizontal;
using ui::label;
using ui::vertical;
const QColor muted("#5a718d");
const QStringList materials{"classic","mist","crystal"};
constexpr std::array<int,3> scales={85,100,115};

QFrame* panel(){
    auto* frame=new QFrame;
    frame->setProperty("kind","panel");
    auto* stack=vertical(frame);
    stack->setContentsMargins(20,1,20,1);
    return frame;
}

QPixmap providerBadge(QChar id){
    QPixmap badge(40,40);badge.setDevicePixelRatio(2.);
    badge.fill(Qt::transparent);
    QPainter painter(&badge);painter.setRenderHint(QPainter::Antialiasing);
    if(id=='c'){
        painter.setPen(Qt::NoPen);painter.setBrush(QColor("#17263b"));
        painter.drawRoundedRect(QRectF(0,0,20,20),6,6);
    }
    board::symbol(painter,id,{10.,10.},board::accent(id),id=='c'?.91:1.1);
    return badge;
}
QWidget* row(ui::Art& art,QFrame* frame,const QString& icon,const QString& title,
            const QString& detail,QWidget* control){
    auto* stack=static_cast<QVBoxLayout*>(frame->layout());
    if(stack->count()){
        auto* rule=new QFrame;
        rule->setProperty("kind","rule");rule->setFixedHeight(1);
        stack->addWidget(rule);
    }
    auto* content=new QWidget;
    auto* layout=horizontal(content,15);
    content->setMinimumHeight(62);
    layout->setContentsMargins(2,11,0,11);
    if(icon.size()==1&&rail::Options::agent(icon.front())){
        auto* badge=new QLabel;badge->setFixedSize(20,20);badge->setObjectName("badge_"+icon);
        badge->setPixmap(providerBadge(icon.front()));layout->addWidget(badge);
    }else layout->addWidget(new ui::Glyph(art,icon));
    auto* name=label(title,15,QColor("#152d49"),QFont::DemiBold);
    name->setWordWrap(true);
    content->setToolTip(detail);control->setAccessibleDescription(detail);
    layout->addWidget(name,1);
    layout->addWidget(control,0,Qt::AlignVCenter);
    stack->addWidget(content);
    return content;
}
} // namespace

// The dialog is created on the first settings request. It has no WebView, profile,
// native child surface, desktop hooks or page-load handshake. Only this widget
// tree survives a close. Page content is always re-read from the application.
struct StudioWindow::Bridge {
    StudioWindow& host;
    ui::Art art;
    QScrollArea* scroll=new QScrollArea;
    QFrame* bar=new QFrame;
    QVBoxLayout* nav=nullptr;
    QVBoxLayout* main=nullptr;
    QWidget* canvas=new QWidget;
    QWidget* brand=new QWidget;
    QLabel* brandText=nullptr;
    QLabel* version=label("",12,muted,QFont::Normal,true);
    QLabel* saved=label(QStringLiteral("设置已保存"),12,QColor("#06795e"));
    QLabel* notice=label("",13,QColor("#854917"));
    QLabel* title=label("",26,QColor("#142942"),QFont::Bold);
    QWidget* bootHelp=nullptr;
    QWidget* cityHelp=nullptr;
    QWidget* railHelp=nullptr;
    QWidget* moduleHelp=nullptr;
    QPushButton* manage=nullptr;
    ui::IslandGlass* palette=new ui::IslandGlass;
    QSlider* islandScale=new ui::OpacitySlider;
    QLabel* scaleValue=label("",14,QColor("#1366ac"),QFont::DemiBold,true);
    QPushButton* resetScale=ui::action("resetIslandScale",QStringLiteral("重置"));
    QHash<QChar,ui::Switch*> newAgents;
    QHash<QChar,QPushButton*> components;
    ui::Preview* preview=new ui::Preview(art);
    QButtonGroup* tabs=new QButtonGroup(&host);
    ui::NavButton* classic=nullptr;
    QHash<QString,ui::Switch*> switches;
    ui::Choice* cards=nullptr;
    ui::Options* glass=nullptr;
    ui::Options* sizes=nullptr;
    QPushButton* edit=nullptr;
    QPushButton* city=nullptr;
    QWidget* picker=nullptr;
    QBoxLayout* pickerLine=nullptr;
    QDialog* question=nullptr;
    QTimer toast;
    QJsonArray choices;
    QJsonObject state;
    std::array<QWidget*,4> pages{};
    int tab=0;

    explicit Bridge(StudioWindow& window):host(window){
        host.setFont(ui::fontFor(14));
        host.setStyleSheet(QString::fromLatin1(ui::sheet()));
        auto* layout=horizontal(&host);
        bar->setObjectName("sidebar");nav=vertical(bar,5);
        layout->addWidget(bar);
        auto* mark=horizontal(brand,10);
        mark->addWidget(new ui::Glyph(art,"brand",40));
        brandText=label("AeroNest",22,QColor("#112b47"),QFont::Bold,true);
        mark->addWidget(brandText);
        nav->addWidget(brand,0,Qt::AlignHCenter);nav->addSpacing(32);
        auto navigation=[&](int id,QString icon,QString name){
            auto* b=new ui::NavButton(art,icon,name);
            b->setObjectName("nav"+QString::number(id));tabs->addButton(b,id);nav->addWidget(b);
        };
        navigation(0,"island",QStringLiteral("灵动岛"));
        navigation(3,"monitor",QStringLiteral("Agent 接入"));
        navigation(1,"layout",QStringLiteral("卡片外观"));
        navigation(2,"sliders",QStringLiteral("通用设置"));
        nav->addStretch();
        saved->hide();nav->addWidget(saved,0,Qt::AlignHCenter);
        toast.setSingleShot(true);toast.setInterval(1150);
        QObject::connect(&toast,&QTimer::timeout,saved,&QWidget::hide);
        classic=new ui::NavButton(art,"back",QStringLiteral("原版设置"));
        classic->setCheckable(false);classic->setObjectName("classicSettings");nav->addWidget(classic);
        version->setContentsMargins(14,4,0,0);nav->addWidget(version);
        QObject::connect(classic,&QAbstractButton::clicked,&host,[this]{host.fallback();});

        scroll->setObjectName("body");scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        layout->addWidget(scroll,1);
        canvas->setObjectName("canvas");
        main=vertical(canvas,0);
        // Let the viewport own the empty canvas before adding word-wrapped
        // rows. Installing a populated widget measures it at a throwaway width.
        scroll->setWidget(canvas);
        auto* header=new QHBoxLayout;header->setSpacing(11);
        header->addWidget(title,1);
        header->addWidget(toggle("island",QStringLiteral("顶部灵动岛")));
        main->addLayout(header);main->addSpacing(24);
        notice->setObjectName("notice");notice->setWordWrap(true);notice->hide();
        main->addWidget(notice);
        main->addWidget(preview);
        buildIsland();
        main->addWidget(pages[0]);
        main->addWidget(pages[3]);
        main->addStretch();
        QObject::connect(tabs,&QButtonGroup::idClicked,&host,[this](int i){select(i);});
        select(0);
    }

    ui::Switch* toggle(const QString& key,const QString& name){
        auto* b=new ui::Switch(key,name);switches.insert(key,b);
        QObject::connect(b,&QAbstractButton::clicked,&host,[this,key,b](bool value){
            if(key==u"startup"){
                b->setChecked(state["startup"].toBool());
                confirmStartup(value);
            }else set(key,value);
        });
        return b;
    }

    void buildIsland(){
        pages[0]=new QWidget;
        auto* stack=vertical(pages[0],13);
        stack->setContentsMargins(0,17,0,0);
        auto* line=new QHBoxLayout;stack->addLayout(line);
        auto* modes=new ui::Options("islandMode",{"外观与组件","悬停与位置"},QStringLiteral("灵动岛设置"));
        modes->choose(0);modes->setFixedWidth(228);
        line->addWidget(modes);line->addStretch();
        manage=ui::action("manageWidgets",QStringLiteral("管理与排序"));
        QObject::connect(manage,&QPushButton::clicked,&host,[this]{showManager();});
        line->addWidget(manage);
        auto* look=panel();stack->addWidget(look);
        auto* sample=new QWidget;sample->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
        auto* options=new QGridLayout(sample);options->setContentsMargins(0,16,0,15);options->setSpacing(8);
        auto* body=static_cast<QVBoxLayout*>(look->layout());body->addWidget(sample);
        moduleHelp=sample;
        int n=0;
        for(const auto id:QStringLiteral("mrbgspft")){
            const auto name=board::label(id);
            auto* b=ui::action("part_"+QString(id),id=='m'?name+QStringLiteral("  ›"):name);
            const auto onStyle=QStringLiteral(
                "QPushButton[role]{padding:0 4px;border-radius:11px;background:#f4f7fb;color:#536881;border:1px solid #ecf0f5;}"
                "QPushButton[role]:checked{background:#e4f1ff;color:#075cb0;border:1px solid #b5d8fc;}"
                "QPushButton[role]:hover{border-color:#66abee;}"
                "QPushButton[role]:disabled{color:#8391a6;background:#eff3f6;}");
            b->setStyleSheet(onStyle);
            QPixmap image(40,40);image.fill(Qt::transparent);image.setDevicePixelRatio(2.);
            QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);
            board::symbol(p,id=='m'?QChar('*'):id,{10.,10.},QColor("#2178c8"));p.end();
            b->setIcon(QIcon(image));b->setIconSize({18,18});
            b->setCheckable(true);b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            b->setAccessibleName(name);
            b->setToolTip(id=='m'?QStringLiteral("选择 Agent 与排列顺序"):name);
            options->addWidget(b,n/4,n%4);++n;components.insert(id,b);
            QObject::connect(b,&QPushButton::clicked,&host,[this,id](bool on){
                if(id=='m'){
                    components[id]->setChecked(!rail::Options::agents(state["widgets"].toString(rail::Options::defaults())).isEmpty());
                    showManager();return;
                }
                auto order=state["widgets"].toString(rail::Options::defaults());
                if(on&&!order.contains(id))order+=id;else if(!on)order.remove(id);
                set("widgets",order);
            });
        }
        palette->sample=[this](const QString& tint,int amount){preview->tint(tint,amount);};
        palette->save=[this](QJsonObject value){set("islandGlass",value);};
        row(art,look,"brush",QStringLiteral("颜色与透明度"),QStringLiteral("输入色值后按回车保存。"),palette);
        auto* behavior=panel();stack->addWidget(behavior);behavior->hide();
        QObject::connect(modes->buttons(),&QButtonGroup::idClicked,&host,[this,look,behavior](int i){
            look->setVisible(i==0);manage->setVisible(i==0);behavior->setVisible(i==1);
        });
        auto* sizing=new QWidget;
        auto* sizingLine=horizontal(sizing,10);
        islandScale->setObjectName("islandScale");
        islandScale->setAccessibleName(QStringLiteral("灵动岛大小（百分比）"));
        islandScale->setRange(rail::Options::minScale,rail::Options::maxScale);
        islandScale->setPageStep(5);islandScale->setTracking(false);
        islandScale->setMinimumWidth(118);islandScale->setMaximumWidth(206);
        scaleValue->setFixedWidth(46);scaleValue->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        resetScale->setAccessibleName(QStringLiteral("恢复灵动岛默认大小"));
        resetScale->setFixedWidth(62);
        sizingLine->addWidget(islandScale,1);sizingLine->addWidget(scaleValue);sizingLine->addWidget(resetScale);
        QObject::connect(islandScale,&QSlider::sliderMoved,&host,[this](int percent){
            scaleValue->setText(QString::number(percent)+'%');preview->islandScale(percent);
        });
        QObject::connect(islandScale,&QSlider::valueChanged,&host,[this](int percent){
            set("islandScale",percent);
        });
        QObject::connect(resetScale,&QPushButton::clicked,&host,[this]{set("islandScale",100);});
        row(art,behavior,"scale",QStringLiteral("灵动岛大小"),QStringLiteral("按住 Ctrl 滚动滚轮可微调，Ctrl+0 恢复默认大小。"),sizing);
        row(art,behavior,"pin",QStringLiteral("始终置顶"),QStringLiteral("在其他普通窗口上方显示，不影响自动收起。"),
            toggle("alwaysOnTop",QStringLiteral("始终置顶")));
        row(art,behavior,"hover",QStringLiteral("悬停展开"),QStringLiteral("鼠标移到胶囊上，直接打开工作台。"),
            toggle("hover",QStringLiteral("悬停展开")));
        row(art,behavior,"island",QStringLiteral("移开后收起"),QStringLiteral("点击锁形图标可保持展开。"),
            toggle("autoFocus",QStringLiteral("移开后收起")));
        row(art,behavior,"move",QStringLiteral("悬停动效"),QStringLiteral("平滑展开与收起，同时控制组件和桌面卡片动效。"),
            toggle("motion",QStringLiteral("悬停动效")));
        row(art,behavior,"monitor",QStringLiteral("避开顶部性能栏"),QStringLiteral("在屏幕上方留出空间。"),
            toggle("avoidFps",QStringLiteral("避开顶部性能栏")));

        pages[3]=new QWidget;
        auto* agentStack=vertical(pages[3],12);
        agentStack->addWidget(label(QStringLiteral("本机会话"),15,QColor("#162d48"),QFont::Bold));
        auto* box=panel();agentStack->addWidget(box);
        railHelp=row(art,box,"c",QStringLiteral("Codex"),QStringLiteral("读取已启用的本机状态、会话和用量。"),
            toggle("localProgress",QStringLiteral("读取本机 Codex 进度")));
        row(art,box,"a",QStringLiteral("Claude Code"),
            QStringLiteral("读取本机状态、近 30 天会话和用量。"),
            toggle("localClaude",QStringLiteral("读取本机 Claude Code 进度")));
        for(const auto id:QStringLiteral("ihd")){
            const auto name=board::label(id);
            auto* b=new ui::Switch("agent_"+QString(id),name+QStringLiteral(" 本机进度"));
            row(art,box,QString(id),name,QStringLiteral("显示本机状态和近 30 天会话。"),b);
            newAgents.insert(id,b);
            QObject::connect(b,&QAbstractButton::clicked,&host,[this,id](bool on){
                auto order=state["widgets"].toString(rail::Options::defaults());
                if(on&&!order.contains(id)){
                    int insert=0;
                    for(int n=0;n<order.size();++n)if(rail::Options::agent(order.at(n)))insert=n+1;
                    order.insert(insert,id);
                }else if(!on)order.remove(id);
                set("widgets",order);
            });
        }
        auto* access=new QWidget;auto* tools=horizontal(access,12);
        auto* guide=ui::action("railGuide",QStringLiteral("配置说明"));
        guide->setAutoDefault(false);
        QObject::connect(guide,&QPushButton::clicked,&host,[this]{showRailGuide();});
        tools->addWidget(guide);tools->addWidget(toggle("consent",QStringLiteral("仅用 Hook 提示")));
        agentStack->addSpacing(6);
        agentStack->addWidget(label(QStringLiteral("Codex 高级选项"),15,QColor("#162d48"),QFont::Bold));
        auto* advanced=panel();agentStack->addWidget(advanced);
        row(art,advanced,"island",QStringLiteral("仅使用 Hook"),
            QStringLiteral("仅接收事件提示，不读取本机索引。与本机进度二选一。"),access);
        row(art,advanced,"layout",QStringLiteral("单栏模式"),QStringLiteral("仅显示 Codex，其他组件保留设置。"),
            toggle("classic",QStringLiteral("仅显示 Codex")));
        row(art,advanced,"monitor",QStringLiteral("单栏显示系统占用"),QStringLiteral("工作台模式请使用「系统」组件。"),
            toggle("showMeters",QStringLiteral("单栏显示系统占用")));
    }

    void showManager(){
        if(question){question->raise();return;}
        if(host.pending_||!host.ready()||!host.hooks_.command)return;
        auto order=state["widgets"].toString(rail::Options::defaults());
        auto* q=board::editor(&host,order,[this,order](QString next){
            if(host.pending_||!host.ready()||!host.hooks_.command)return QStringLiteral("请稍后再试。");
            if(state["widgets"].toString(rail::Options::defaults())!=order)
                return QStringLiteral("排列已变化，请重新打开组件管理。");
            host.pending_=true;
            auto err=host.hooks_.command({{"op","set"},{"key","widgets"},{"value",next}});
            host.pending_=false;
            if(host.ready())host.publish(err,err.isEmpty());
            return err;
        });
        question=q;
        QObject::connect(q,&QDialog::finished,&host,[this](int){question=nullptr;});
        q->open();
    }

    // A lazy, non-blocking preview. No profile access, registration or launcher.
    void showRailGuide(){
        if(question){question->raise();return;}
        if(!host.ready())return;
        auto* q=new QDialog(&host,Qt::Dialog|Qt::WindowTitleHint|Qt::WindowCloseButtonHint);
        q->setObjectName("railGuideDialog");question=q;
        q->setWindowTitle(QStringLiteral("AeroNest  ·  Hook 事件提示"));
        q->setWindowModality(Qt::WindowModal);
        auto* stack=vertical(q,12);stack->setContentsMargins(23,20,23,19);
        stack->addWidget(label(QStringLiteral("高级 · Hook 事件提示"),20,QColor("#142942"),QFont::Bold));
        auto* directions=label(QStringLiteral("通常只要开启「Agent 接入 → Codex」。以下片段仅用于 Hook 模式，请保留原配置。"),13,muted);
        directions->setWordWrap(true);stack->addWidget(directions);
        auto* choicesBar=new QWidget;
        auto* choicesLine=horizontal(choicesBar,5);
        auto* server=ui::action("railServer",QStringLiteral("1   本地服务"));
        auto* handlers=ui::action("railHooks",QStringLiteral("2   事件提醒"));
        auto* group=new QButtonGroup(q);
        for(auto* b:{server,handlers}){
            b->setCheckable(true);b->setAutoDefault(false);group->addButton(b);
            b->setStyleSheet(QStringLiteral("QPushButton[role]:checked {background:#e4f1ff;border:1px solid #91c5f6;color:#075bb5;}"));
            choicesLine->addWidget(b,1);
        }
        server->setChecked(true);stack->addWidget(choicesBar);
        auto* project=new QWidget;auto* projectLine=horizontal(project,12);
        projectLine->addWidget(label(QStringLiteral("项目简称"),13,muted));
        auto* alias=new QLineEdit(QStringLiteral("我的项目"));
        alias->setMaxLength(80);alias->setObjectName("railAlias");alias->setAccessibleName(QStringLiteral("项目简称"));
        alias->setStyleSheet(QStringLiteral("QLineEdit { padding: 6px 9px; border:1px solid #cddced; border-radius:7px; background:white; color:#162d48; } QLineEdit:focus { border-color:#388add; }"));
        projectLine->addWidget(alias,1);stack->addWidget(project);
        auto* heading=label("",13,QColor("#203d5e"),QFont::Bold);
        stack->addWidget(heading);
        auto* body=new QPlainTextEdit;body->setObjectName("railSnippet");body->setReadOnly(true);
        body->setAccessibleName(QStringLiteral("只读配置片段"));
        body->setStyleSheet(QStringLiteral("QPlainTextEdit {background:#f5f9ff; color:#193656; border:1px solid #d5e3f3; border-radius:10px; padding:8px;font-family:Consolas,'Microsoft YaHei UI';font-size:13px;}"));
        body->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        stack->addWidget(body,1);
        auto* status=label("",13,muted);status->setWordWrap(true);status->setMinimumHeight(38);
        stack->addWidget(status);
        auto* actions=new QHBoxLayout;actions->setSpacing(10);
        auto* close=ui::action("railClose",QStringLiteral("关闭"));
        auto* copy=ui::action("railCopy",QStringLiteral("复制片段"),true);copy->setAutoDefault(false);
        actions->addStretch();actions->addWidget(close);actions->addWidget(copy);stack->addLayout(actions);
        const auto path=QCoreApplication::applicationDirPath()+"/AeroNestStatus.exe";
        const bool installed=QFileInfo(path).isFile();
        const auto update=[=]{
            const bool events=handlers->isChecked();
            project->setVisible(events);
            heading->setText(events?QStringLiteral("hooks.json   /   9 个事件"):QStringLiteral("config.toml   /   MCP 服务"));
            const auto snippet=!installed?QByteArray{}:events?rail::setup::hooks(alias->text()):rail::setup::server(path);
            body->setPlainText(QString::fromUtf8(snippet).trimmed());
            copy->setText(QStringLiteral("复制片段"));copy->setEnabled(!snippet.isEmpty());
            if(!installed)status->setText(QStringLiteral("安装目录缺少 AeroNestStatus.exe，请使用包含本地服务的完整程序包。"));
            else if(snippet.isEmpty())status->setText(QStringLiteral("请输入项目简称，不要使用路径、模板符号或前后空格。"));
            else if(events)status->setText(QStringLiteral("在 Codex 用 /hooks 逐项审核。事件提示本身不表示任务成功。"));
            else status->setText(QStringLiteral("先确认 Codex 已连接 aeronest 服务，再设置事件提醒。最后开启灵动岛和「仅用 Hook 提示」。"));
        };
        QObject::connect(group,&QButtonGroup::buttonClicked,q,[update](QAbstractButton*){update();});
        QObject::connect(alias,&QLineEdit::textChanged,q,[update](const QString&){update();});
        QObject::connect(copy,&QPushButton::clicked,q,[copy,body]{
            body->selectAll();body->copy();copy->setText(QStringLiteral("已复制"));
        });
        QObject::connect(close,&QPushButton::clicked,q,&QDialog::reject);
        QObject::connect(q,&QDialog::finished,&host,[this,q](int){question=nullptr;q->deleteLater();});
        update();
        q->resize(QSize(550,445).boundedTo(host.size()-QSize(18,18)));
        q->open();close->setFocus();
    }

    void buildLook(){
        cards=new ui::Choice(art);
        pages[1]=new QWidget;
        auto* stack=vertical(pages[1]);stack->addSpacing(22);
        auto* box=panel();stack->addWidget(box);
        glass=new ui::Options("material",{"经典","柔雾","水晶"},QStringLiteral("玻璃材质"));
        sizes=new ui::Options("iconScale",{"小","标准","大"},QStringLiteral("快捷方式图标"));
        row(art,box,"brush",QStringLiteral("玻璃材质"),QStringLiteral("用于网格、文件卡片与周历。"),glass);
        row(art,box,"scale",QStringLiteral("快捷方式图标"),QStringLiteral("仅调整卡片网格中的图标。"),sizes);
        picker=new QWidget;pickerLine=horizontal(picker,12);
        pickerLine->addWidget(cards);
        edit=ui::action("appearance",QStringLiteral("编辑外观"),true);
        pickerLine->addWidget(edit);
        stack->addSpacing(14);auto* single=panel();stack->addWidget(single);
        row(art,single,"file",QStringLiteral("单张卡片"),QStringLiteral("颜色、透明度与字号。"),picker);
        QObject::connect(glass->buttons(),&QButtonGroup::idClicked,&host,[this](int i){set("material",materials.at(i));});
        QObject::connect(sizes->buttons(),&QButtonGroup::idClicked,&host,[this](int i){set("iconScale",scales.at(i));});
        QObject::connect(edit,&QPushButton::clicked,&host,[this]{
            if(cards->isEnabled())send({{"op","appearance"},{"id",cards->currentData().toString()}});
        });
    }

    void buildGeneral(){
        pages[2]=new QWidget;
        auto* stack=vertical(pages[2]);auto* first=panel();
        stack->addWidget(label(QStringLiteral("启动与搜索"),15,QColor("#162d48"),QFont::Bold));
        stack->addSpacing(13);stack->addWidget(first);
        bootHelp=row(art,first,"power",QStringLiteral("登录时启动 AeroNest"),"",
                     toggle("startup",QStringLiteral("登录时启动 AeroNest")));
        auto* search=ui::action("search",QStringLiteral("打开搜索  ›"));
        search->setMinimumWidth(102);
        row(art,first,"search",QStringLiteral("搜索卡片项目"),QStringLiteral("按名称查找应用或文件，打开或定位到卡片。"),search);
        QObject::connect(search,&QPushButton::clicked,&host,[this]{send({{"op","search"}});});
        stack->addSpacing(29);
        stack->addWidget(label(QStringLiteral("桌面组件"),15,QColor("#162d48"),QFont::Bold));
        stack->addSpacing(13);
        auto* second=panel();stack->addWidget(second);
        row(art,second,"clock",QStringLiteral("时钟与周历"),QStringLiteral("在桌面单独显示，不随灵动岛一起折叠。"),
             toggle("week",QStringLiteral("时钟与周历")));
        city=ui::action("city","");city->setMinimumWidth(102);city->setMaximumWidth(172);
        cityHelp=row(art,second,"map",QStringLiteral("天气城市"),"",city);
        QObject::connect(city,&QPushButton::clicked,&host,[this]{send({{"op","city"}});});
    }

    void confirmStartup(bool desired){
        if(question){question->raise();return;}
        if(!state["startupManaged"].toBool()||host.pending_||!host.ready())return;
        auto* q=new QDialog(&host,Qt::Dialog|Qt::WindowTitleHint|Qt::WindowCloseButtonHint);
        question=q;
        q->setObjectName("startupQuestion");
        q->setWindowTitle(QStringLiteral("AeroNest  ·  登录启动"));
        q->setWindowModality(Qt::WindowModal);
        auto* line=vertical(q,13);line->setContentsMargins(24,22,24,20);
        line->addWidget(label(desired?QStringLiteral("登录时启动 AeroNest？"):QStringLiteral("关闭登录启动？"),
                              18,QColor("#162d48"),QFont::Bold));
        auto* hint=label(QStringLiteral("只更改当前 Windows 账户的 AeroNest 登录启动项。"),13,muted);
        hint->setWordWrap(true);line->addWidget(hint);
        auto* actions=new QHBoxLayout;actions->setSpacing(10);
        auto* cancel=ui::action("cancel",QStringLiteral("取消"));
        auto* apply=ui::action("apply",QStringLiteral("确认"),true);
        cancel->setMinimumWidth(80);apply->setMinimumWidth(80);
        actions->addStretch();actions->addWidget(cancel);actions->addWidget(apply);
        line->addSpacing(4);line->addLayout(actions);
        QObject::connect(cancel,&QPushButton::clicked,q,&QDialog::reject);
        QObject::connect(apply,&QPushButton::clicked,q,&QDialog::accept);
        QObject::connect(q,&QDialog::finished,&host,[this,q,desired](int result){
            question=nullptr;q->deleteLater();
            if(result==QDialog::Accepted&&host.ready()&&state["startupManaged"].toBool())set("startup",desired);
        });
        q->setFixedWidth(qMin(386,host.width()-16));q->adjustSize();
        q->open();cancel->setFocus();
    }

    void select(int i){
        if(i<0||i>=int(pages.size()))return;
        // Construct offscreen pages only on the first visit. Insert before
        // the stretch, then bind to the latest state without issuing writes.
        if(!pages[i]){
            if(i==1)buildLook();else buildGeneral();
            pages[i]->hide();
            main->insertWidget(main->count()-1,pages[i]);
            fit();
            syncControls();
        }
        tab=i;tabs->button(i)->setChecked(true);
        title->setText(i==0?QStringLiteral("灵动岛"):tabs->button(i)->text());
        title->setToolTip(i==0?QStringLiteral("拖动标题排序，点击底部图标筛选 Agent"):QString{});
        preview->page(i==1);preview->setVisible(i==0||i==1);
        switches["island"]->setVisible(i==0);
        for(int n=0;n<int(pages.size());++n)if(pages[n])pages[n]->setVisible(i==n);
        if(i==2&&host.hooks_.syncStartup&&host.ready()){
            host.hooks_.syncStartup();host.refresh();
        }
        scroll->verticalScrollBar()->setValue(0);
    }

    void fit(){
        const int w=host.width();
        const bool narrow=w<754,compact=w<856;
        bar->setFixedWidth(narrow?68:compact?162:204);
        const int outside=narrow?9:compact?11:14;
        nav->setContentsMargins(outside,compact?20:28,outside,compact?13:22);
        brandText->setVisible(!narrow);version->setVisible(!narrow);
        if(narrow)saved->hide();
        const int space=compact?17:36;
        main->setContentsMargins(space,compact?20:29,space,22);
        preview->setFixedHeight(qBound(154,qRound(host.height()*.305),248));
        if(!cards)return;
        cards->setFixedWidth(w<661?154:compact?140:206);
        pickerLine->setDirection(w<661?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight);
        pickerLine->setSpacing(w<661?5:compact?8:14);
    }

    void set(const QString& key,QJsonValue v){
        if(state.value(key)!=v)send({{"op","set"},{"key",key},{"value",v}});
    }
    void send(const QJsonObject& msg){
        if(host.pending_||!host.ready()||!host.hooks_.command)return;
        host.pending_=true;
        const auto error=host.hooks_.command(msg);
        host.pending_=false;
        if(host.ready())host.publish(error,error.isEmpty()&&msg["op"].toString()==u"set");
    }

    void syncChoices(const QJsonArray& items){
        if(choices==items&&cards->count())return;
        choices=items;
        auto current=cards->currentData();
        const QSignalBlocker block(cards);
        cards->clear();
        for(const auto& item:items){
            const auto obj=item.toObject();
            cards->addItem(obj["label"].toString(),obj["id"].toString());
        }
        if(items.isEmpty())cards->addItem(QStringLiteral("暂无卡片"));
        else cards->setCurrentIndex(qMax(0,cards->findData(current)));
        cards->setEnabled(!items.isEmpty());edit->setEnabled(!items.isEmpty());
        cards->setToolTip(Qt::convertFromPlainText(cards->currentText()));
    }

    void syncControls(){
        const bool writable=state["writable"].toBool();
        const bool startup=state["startupManaged"].toBool();
        const bool week=state["week"].toBool();
        const bool weekWritable=state["weekWritable"].toBool();
        for(auto i=switches.cbegin();i!=switches.cend();++i){
            const QSignalBlocker blocker(i.value());
            i.value()->setChecked(state.value(i.key()).toBool(i.key()==u"autoFocus"||i.key()==u"alwaysOnTop"));
            const bool railKey=i.key()==u"alwaysOnTop"||i.key()==u"localClaude"||i.key()==u"autoFocus"||i.key()==u"classic"||i.key()==u"localProgress"||i.key()==u"consent"||i.key()==u"avoidFps"||i.key()==u"showMeters";
            i.value()->setEnabled(i.key()==u"autoFocus"?state["railWritable"].toBool()&&!state["classic"].toBool():
                                  i.key()==u"startup"?startup:i.key()==u"week"?weekWritable:
                                  railKey?state["railWritable"].toBool():writable);
        }
        manage->setEnabled(state["railWritable"].toBool());
        const auto order=state["widgets"].toString(rail::Options::defaults());
        const bool editable=state["railWritable"].toBool();
        palette->setEnabled(editable);
        const bool resizable=editable&&!state["classic"].toBool();
        const auto percent=state["islandScale"].toInt(100);
        islandScale->setEnabled(resizable);
        resetScale->setEnabled(resizable&&percent!=100);
        if(!islandScale->isSliderDown()){
            const QSignalBlocker blocker(islandScale);
            islandScale->setValue(percent);scaleValue->setText(QString::number(percent)+'%');
            preview->islandScale(percent);
        }
        for(auto it=components.cbegin();it!=components.cend();++it){
            const bool manager=it.key()=='m';
            const bool selected=manager?!rail::Options::agents(order).isEmpty():order.contains(it.key());
            it.value()->setChecked(selected);
            it.value()->setEnabled(editable&&!state["classic"].toBool()&&(manager||!selected||order.size()>1));
        }
        switches["showMeters"]->setEnabled(editable&&state["classic"].toBool());
        manage->setEnabled(editable&&!state["classic"].toBool());
        for(auto it=newAgents.cbegin();it!=newAgents.cend();++it){
            const bool checked=order.contains(it.key());
            it.value()->setChecked(checked);
            it.value()->setEnabled(editable&&!state["classic"].toBool()&&(!checked||order.size()>1));
        }
        QStringList visible;
        for(auto kind:rail::Options::tiles(order)){
            if(kind!='m')visible.append(board::label(kind));
            else{
                QStringList names;
                for(const auto id:rail::Options::agents(order))names.append(board::label(id));
                visible.append(names.join(QStringLiteral(" / ")));
            }
        }
        moduleHelp->setToolTip(state["classic"].toBool()?QStringLiteral("前往「Agent 接入」关闭「单栏模式」可显示全部组件。"):
            visible.join(QStringLiteral("、")));
        railHelp->setToolTip(state["railStatus"].toString(QStringLiteral("显示会话标题、状态、上下文占用和可用额度。")));
        if(pages[1]){
            glass->setEnabled(writable);sizes->setEnabled(writable);
            glass->choose(int(materials.indexOf(state["material"].toString())));
            const auto scale=state["iconScale"].toInt(100);
            sizes->choose(scale==85?0:scale==115?2:1);
            syncChoices(state["cards"].toArray());
        }
        if(pages[2]){
            bootHelp->setToolTip(startup?QStringLiteral("使用当前程序和布局启动。"):QStringLiteral("登录启动项由其他程序或版本管理。"));
            cityHelp->setToolTip(week?QStringLiteral("选择周历显示天气的城市。"):
                                         QStringLiteral("先打开时钟与周历，再选择城市。"));
            const auto name=state["city"].toString();
            city->setText((name.isEmpty()?QStringLiteral("选择城市"):
                city->fontMetrics().elidedText(name,Qt::ElideRight,120).replace("&","&&"))+QStringLiteral("  ›"));
            city->setToolTip(Qt::convertFromPlainText(name));
            city->setEnabled(week&&weekWritable);
        }
    }

    void render(const QJsonObject& snapshot,QString error,bool reply){
        state=snapshot;
        version->setText("AeroNest  "+state["version"].toString());
        syncControls();
        preview->sync(state);
        palette->sync(state["islandGlass"].toObject());
        const bool writable=state["writable"].toBool();
        if(error.isEmpty()&&!writable)error=QStringLiteral("外观配置无法读取，原文件已保留。");
        notice->setText(error);notice->setVisible(!error.isEmpty());
        if(!error.isEmpty()){
            toast.stop();saved->hide();scroll->verticalScrollBar()->setValue(0);
        }else if(reply&&host.width()>=754){saved->show();toast.start();}
    }

    void stop(){
        if(question)question->reject();
        preview->settle();toast.stop();saved->hide();
    }
};

StudioWindow::StudioWindow(QString,WindowHooks hooks)
    :QDialog(nullptr,Qt::Window|Qt::WindowTitleHint|Qt::WindowCloseButtonHint|Qt::WindowMinMaxButtonsHint),
     hooks_(std::move(hooks)){
    setWindowTitle(QStringLiteral("AeroNest  ·  设置中心"));setObjectName("studioSettings");
    setAttribute(Qt::WA_QuitOnClose,false);
    const auto available=screen()?screen()->availableGeometry().size():QSize(1024,768);
    const QSize safe(qMax(340,available.width()-32),qMax(300,available.height()-64));
    setMinimumSize(QSize(610,460).boundedTo(safe));
    resize(QSize(946,657).boundedTo(safe));
    bridge_=std::make_unique<Bridge>(*this);
    bounds();
}

StudioWindow::~StudioWindow(){shutdown();}
bool StudioWindow::ready()const{return linked_&&isVisible()&&!isMinimized();}
void StudioWindow::present(){
    if(!hooks_.snapshot){fallback();return;}
    if(!isVisible()){
        bridge_->select(0);
        bridge_->preview->setChecked(false);bridge_->preview->settle();
    }else if(bridge_->tab==2&&hooks_.syncStartup)hooks_.syncStartup();
    // The very first exposed frame is already interactive.
    publish();
    if(isMinimized())showNormal();else show();
    raise();activateWindow();
}
void StudioWindow::shutdown(){
    linked_=false;
    if(bridge_)bridge_->stop();
}
void StudioWindow::showEvent(QShowEvent* e){
    QDialog::showEvent(e);linked_=true;bounds();
    if(e->spontaneous())refresh();
}
void StudioWindow::hideEvent(QHideEvent* e){shutdown();QDialog::hideEvent(e);}
void StudioWindow::resizeEvent(QResizeEvent* e){QDialog::resizeEvent(e);bounds();}
void StudioWindow::bounds(){if(bridge_)bridge_->fit();}
void StudioWindow::fallback(){
    const auto next=hooks_.classic;
    hide();
    if(next)next();
}
void StudioWindow::refresh(){if(ready()&&!pending_)publish();}
void StudioWindow::publish(const QString& error,bool reply){
    if(hooks_.snapshot)bridge_->render(hooks_.snapshot(),error,reply);
}
} // namespace studio
