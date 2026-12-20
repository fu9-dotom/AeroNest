#pragma once

#include "StartupPreference.hpp"
#include "ElaDialogHost.hpp"
#include <ElaComboBox.h>
#include <ElaIcon.h>
#include <ElaNavigationBar.h>
#include <QStackedWidget>
#include <QHash>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QSystemTrayIcon>
#include <QVBoxLayout>
#include <QVector>
#include <QTimer>
#include <QSignalBlocker>
#include <functional>
#include <memory>
#include <utility>

namespace productivity {

class TrayUi final : public QObject {
public:
    struct Handlers {
        std::function<void(QString)> createCard;
        std::function<void()> search,settings;
        std::function<void(bool)> setAllCollapsed;
        std::function<void()> quit;
        std::function<void()> createMemo;
    };

    TrayUi(QIcon icon, Handlers handlers, QObject* parent=nullptr)
        : QObject(parent), menu_(std::make_unique<QMenu>()),
          icon_(new QSystemTrayIcon(std::move(icon),this)) {
        icon_->setContextMenu(menu_.get());
        icon_->setToolTip(QStringLiteral("桌面卡片"));
        newGrid_=addAction(QStringLiteral("trayNewGrid"),QStringLiteral("新建快捷方式卡片"),
                           [create=handlers.createCard]{if (create) create(QStringLiteral("grid"));});
        newFiles_=addAction(QStringLiteral("trayNewFiles"),QStringLiteral("新建文件卡片"),
                            [create=std::move(handlers.createCard)]{if (create) create(QStringLiteral("files"));});
        newMemo_=addAction(QStringLiteral("trayNewMemo"),QStringLiteral("新建备忘录卡片"),std::move(handlers.createMemo));
        menu_->addSeparator();
        search_=addAction(QStringLiteral("traySearch"),QStringLiteral("搜索卡片项目"),std::move(handlers.search));
        settings_=addAction(QStringLiteral("traySettings"),QStringLiteral("设置"),std::move(handlers.settings));
        collapse_=addAction(QStringLiteral("trayCollapseAll"),QStringLiteral("全部折叠"),
                            [collapse=handlers.setAllCollapsed]{if (collapse) collapse(true);});
        expand_=addAction(QStringLiteral("trayExpandAll"),QStringLiteral("全部展开"),
                          [collapse=std::move(handlers.setAllCollapsed)]{if (collapse) collapse(false);});
        menu_->addSeparator();
        quit_=addAction(QStringLiteral("trayQuit"),QStringLiteral("退出"),std::move(handlers.quit));
        connect(icon_,&QSystemTrayIcon::activated,this,[this](QSystemTrayIcon::ActivationReason reason) {
            if (reason==QSystemTrayIcon::Trigger || reason==QSystemTrayIcon::DoubleClick)
                {activatePending_=true;queueClick();}
        });
        connect(icon_,&QSystemTrayIcon::messageClicked,this,[this]{reminderPending_=true;queueClick();});
    }

    ~TrayUi() override {
        icon_->hide();
        icon_->setContextMenu(nullptr);
    }

    bool show() {
        icon_->show();
        return QSystemTrayIcon::isSystemTrayAvailable() && visible();
    }

    bool visible() const { return icon_->isVisible(); }
    void setMemoActionsEnabled(bool memoAllowed,bool settingsAllowed){newMemo_->setEnabled(memoAllowed);settings_->setEnabled(settingsAllowed);collapse_->setEnabled(nativeAllowed_||memoAllowed);expand_->setEnabled(nativeAllowed_||memoAllowed);}
    void showReminder(QString title,QString body){icon_->showMessage(title,body,QSystemTrayIcon::Information,10000);}
    void setReminderClickHandler(std::function<void()>f){reminderClick_=std::move(f);}
    QMenu* menu() const { return menu_.get(); }

    void setExiting(bool exiting) {
        exiting_=exiting;
        quit_->setEnabled(!exiting);
        quit_->setText(exiting?QStringLiteral("正在退出…"):QStringLiteral("退出"));
        icon_->setToolTip(exiting?QStringLiteral("AeroNest · 正在退出…"):QStringLiteral("桌面卡片"));
    }
    void setActionsEnabled(bool editingAllowed, bool exitAllowed=true) {
        nativeAllowed_=editingAllowed;
        for (auto* action : {newGrid_,newFiles_,search_,settings_,collapse_,expand_})
            action->setEnabled(editingAllowed);
        quit_->setEnabled(exitAllowed&&!exiting_);
    }

private:
    void queueClick(){if(clickQueued_)return;clickQueued_=true;QTimer::singleShot(0,this,[this]{const bool reminder=reminderPending_,activated=activatePending_;reminderPending_=activatePending_=clickQueued_=false;if(reminder){if(reminderClick_)reminderClick_();}else if(activated)search_->trigger();});}
    bool exiting_=false;
    bool activatePending_=false,reminderPending_=false,clickQueued_=false,nativeAllowed_=true;std::function<void()>reminderClick_;QAction*newMemo_=nullptr;
    QAction* addAction(QString name, QString label, std::function<void()> handler) {
        auto* action=menu_->addAction(label);
        action->setObjectName(name);
        connect(action,&QAction::triggered,this,[handler=std::move(handler)] {
            const auto callback=handler;
            if (callback) callback();
        });
        return action;
    }

    std::unique_ptr<QMenu> menu_;
    QSystemTrayIcon* icon_;
    QAction *newGrid_=nullptr, *newFiles_=nullptr, *search_=nullptr, *settings_=nullptr;
    QAction *collapse_=nullptr, *expand_=nullptr, *quit_=nullptr;
};

struct CardChoice { QString id,label,kind; };

class SettingsDialog final : public aero_ela::Dialog {
public:
    SettingsDialog(StartupStatus startup, QVector<CardChoice> cards,
                   std::function<bool(bool,QString*)> applyStartup,
                   std::function<void(QString)> openAppearance,
                   QWidget* parent=nullptr)
        : aero_ela::Dialog(parent), startup_(std::move(startup)), applyStartup_(std::move(applyStartup)) {
        setWindowTitle(QStringLiteral("AeroNest 设置"));
        setObjectName(QStringLiteral("settingsDialog"));
        auto* root=new QVBoxLayout(this);root->setContentsMargins(0,40,0,0);root->setSpacing(0);
        auto* columns=new QWidget(this);auto* row=new QHBoxLayout(columns);row->setContentsMargins(0,0,0,0);row->setSpacing(0);
        auto* sidebar=new QFrame(columns);sidebar->setObjectName("settingsSidebar");sidebar->setFixedWidth(184);
        sidebar->setStyleSheet(QStringLiteral("QFrame#settingsSidebar {background:#F0F2F5;border:0;border-right:1px solid #E1E4E8;}"));
        auto* side=new QVBoxLayout(sidebar);side->setContentsMargins(8,18,8,12);side->setSpacing(20);
        auto* brand=new QWidget(sidebar);auto* brandRow=new QHBoxLayout(brand);brandRow->setContentsMargins(8,0,0,0);brandRow->setSpacing(10);
        auto* logo=new QLabel(brand);logo->setFixedSize(28,28);
        const QIcon icon(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("app.ico")));
        if(!icon.isNull())logo->setPixmap(icon.pixmap(28,28));
        brandRow->addWidget(logo);brandRow->addWidget(aero_ela::label(QStringLiteral("AeroNest"),17,brand,true));brandRow->addStretch();side->addWidget(brand);
        auto* nav=new ElaNavigationBar(sidebar);nav->setObjectName("settingsNavigation");nav->setNavigationBarWidth(168);
        nav->setUserInfoCardVisible(false);nav->setIsAllowPageOpenInNewWindow(false);
        nav->setDisplayMode(ElaNavigationType::Maximal,false);side->addWidget(nav,1);row->addWidget(sidebar);
        auto* main=new QWidget(columns);auto* mainLayout=new QVBoxLayout(main);mainLayout->setContentsMargins(24,22,24,20);mainLayout->setSpacing(16);
        auto* pages=new QStackedWidget(main);pages->setObjectName("settingsPages");mainLayout->addWidget(pages,1);row->addWidget(main,1);root->addWidget(columns,1);
        auto* startupPage=new QWidget(pages);startupPage->setObjectName("settingsStartupPage");auto* startupPageLayout=new QVBoxLayout(startupPage);startupPageLayout->setContentsMargins(0,0,0,0);startupPageLayout->setSpacing(20);
        startupPageLayout->addWidget(aero_ela::label(QStringLiteral("启动"),26,startupPage,true));
        auto* startupGroup=new QFrame(startupPage);startupGroup->setObjectName("startupSection");
        startupGroup->setStyleSheet(QStringLiteral("QFrame#startupSection {background:white;border:1px solid #E0E3E8;border-radius:8px;}"));
        auto* startupLayout=new QVBoxLayout(startupGroup);startupLayout->setContentsMargins(18,18,18,18);startupLayout->setSpacing(10);
        auto* startupRow=new QHBoxLayout;startupRow->setSpacing(14);
        auto* startupIcon=new QLabel(startupGroup);startupIcon->setPixmap(ElaIcon::getInstance()->getElaIcon(ElaIconType::Rocket,24,QColor("#43546B")).pixmap(24,24));startupIcon->setFixedSize(28,32);startupRow->addWidget(startupIcon);
        auto* startupText=new QVBoxLayout;startupText->setSpacing(4);startupText->addWidget(aero_ela::label(QStringLiteral("开机启动"),15,startupGroup,true));
        auto* hint=aero_ela::label(QStringLiteral("登录 Windows 后自动打开 AeroNest"),12,startupGroup);aero_ela::role(hint,"caption");hint->setWordWrap(true);startupText->addWidget(hint);startupRow->addLayout(startupText,1);
        startupEnabled_=new aero_ela::ToggleSwitch(startupGroup);startupEnabled_->setObjectName("startupEnabled");startupEnabled_->setAccessibleName(QStringLiteral("登录 Windows 时运行 AeroNest"));
        startupEnabled_->setIsToggled(startup_.enabled);startupEnabled_->setEnabled(startup_.managed&&bool(applyStartup_));startupRow->addWidget(startupEnabled_);startupLayout->addLayout(startupRow);
        startupError_=new aero_ela::WrappingLabel(startupGroup);startupError_->setObjectName("startupError");startupError_->setTextFormat(Qt::PlainText);startupError_->setWordWrap(true);aero_ela::role(startupError_,"error");startupLayout->addWidget(startupError_);
        startupPageLayout->addWidget(startupGroup);startupPageLayout->addStretch();
        auto* startupFooter=new QHBoxLayout;startupFooter->addStretch();startupApply_=aero_ela::button(QStringLiteral("应用"),startupPage,true);startupApply_->setObjectName("startupApply");startupFooter->addWidget(startupApply_);startupPageLayout->addLayout(startupFooter);
        pages->addWidget(startupPage);
        auto* appearancePage=new QWidget(pages);appearancePage->setObjectName("settingsAppearancePage");auto* appearancePageLayout=new QVBoxLayout(appearancePage);appearancePageLayout->setContentsMargins(0,0,0,0);appearancePageLayout->setSpacing(20);
        appearancePageLayout->addWidget(aero_ela::label(QStringLiteral("卡片外观"),26,appearancePage,true));
        auto* appearanceGroup=new QFrame(appearancePage);appearanceGroup->setObjectName("appearanceSection");appearanceGroup->setStyleSheet(QStringLiteral("QFrame#appearanceSection {background:white;border:1px solid #E0E3E8;border-radius:8px;}"));
        auto* appearanceLayout=new QVBoxLayout(appearanceGroup);appearanceLayout->setContentsMargins(18,18,18,18);appearanceLayout->setSpacing(14);
        auto* cardLabel=aero_ela::label(QStringLiteral("选择卡片"),15,appearanceGroup,true);appearanceLayout->addWidget(cardLabel);
        auto* selector=new ElaComboBox(appearanceGroup);selector_=selector;selector->setObjectName("settingsCardSelector");selector->setAccessibleName(QStringLiteral("要调整外观的卡片"));selector->setMinimumHeight(36);selector->setMinimumWidth(0);selector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);selector->setMinimumContentsLength(14);cardLabel->setBuddy(selector);
        for(const auto& card:cards){selector->addItem(card.label,card.id);selector->setItemData(selector->count()-1,card.label,Qt::ToolTipRole);}selector->setToolTip(selector->currentText());selector->setEnabled(!cards.isEmpty());appearanceLayout->addWidget(selector);
        auto* appearance=aero_ela::button(QStringLiteral("调整外观"),appearanceGroup,true);appearance_=appearance;hasAppearance_=bool(openAppearance);appearance->setObjectName("settingsAppearance");appearance->setEnabled(!cards.isEmpty()&&bool(openAppearance));
        auto* appearanceActionRow=new QHBoxLayout;appearanceActionRow->addStretch();appearanceActionRow->addWidget(appearance);appearanceLayout->addLayout(appearanceActionRow);
        appearancePageLayout->addWidget(appearanceGroup);appearancePageLayout->addStretch();pages->addWidget(appearancePage);
        auto* closeRow=new QHBoxLayout;closeRow->addStretch();auto* close=aero_ela::button(QStringLiteral("关闭"),main);close->setObjectName("settingsClose");closeRow->addWidget(close);mainLayout->addLayout(closeRow);
        auto keys=std::make_shared<QHash<QString,QWidget*>>();
        connect(nav,&ElaNavigationBar::navigationNodeAdded,this,[nav,keys,startupPage,appearancePage](ElaNavigationType::NavigationNodeType,QString key,QWidget* page){
            if(!page)return;keys->insert(key,page);page->setProperty("elaPageKey",key);
            if(page==startupPage)nav->setProperty("startupKey",key);if(page==appearancePage)nav->setProperty("appearanceKey",key);
        });
        connect(nav,&ElaNavigationBar::navigationNodeClicked,this,[pages,keys](ElaNavigationType::NavigationNodeType,QString key,bool){if(auto* page=keys->value(key,nullptr))pages->setCurrentWidget(page);});
        nav->addPageNode(QStringLiteral("启动"),startupPage,ElaIconType::Rocket);
        nav->addPageNode(QStringLiteral("卡片外观"),appearancePage,ElaIconType::Palette);
        nav->navigation(nav->property("startupKey").toString(),false);pages->setCurrentWidget(startupPage);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(startupEnabled_,&ElaToggleSwitch::toggled,this,[this]{showStartupError(startup_.error);refreshApply();});
        connect(startupApply_,&QPushButton::clicked,this,[this]{apply();});
        connect(appearance,&QPushButton::clicked,this,[this,selector,open=std::move(openAppearance)]{
            const QString id=selector->currentData().toString();const auto callback=open;if(id.isEmpty()||!callback)return;
            accept();callback(id);
        });
        connect(selector,&QComboBox::currentIndexChanged,this,[this]{selector_->setToolTip(selector_->currentText());refreshAvailability();});
        showStartupError(startup_.error);refreshApply();aero_ela::setup(this,{760,500});setMinimumSize(std::min(640,width()),std::min(420,height()));
    }
    void setCards(QVector<CardChoice> cards){auto id=selector_->currentData();QSignalBlocker block(selector_);selector_->clear();for(auto&c:cards){selector_->addItem(c.label,c.id);selector_->setItemData(selector_->count()-1,c.label,Qt::ToolTipRole);}auto index=selector_->findData(id);selector_->setCurrentIndex(index>=0?index:0);selector_->setEnabled(!cards.isEmpty());selector_->setToolTip(selector_->currentText());refreshAvailability();}
    void setAppearanceAllowed(std::function<bool(QString)>f){allowed_=std::move(f);refreshAvailability();}
    void refreshAvailability(){const auto id=selector_->currentData().toString();appearance_->setEnabled(hasAppearance_&&!id.isEmpty()&&(!allowed_||allowed_(id)));}

private:
    QComboBox*selector_=nullptr;QPushButton*appearance_=nullptr;bool hasAppearance_=false;std::function<bool(QString)>allowed_;
    void refreshApply() {
        startupApply_->setEnabled(!applying_ && startup_.managed && bool(applyStartup_)
                                  && startupEnabled_->getIsToggled()!=startup_.enabled);
    }

    void showStartupError(const QString& error) {
        startupError_->setText(error);
        startupError_->setVisible(!error.isEmpty());
    }

    void apply() {
        if (!startupApply_->isEnabled()) return;
        const bool requested=startupEnabled_->getIsToggled();
        const auto callback=applyStartup_;
        const QPointer<SettingsDialog> stillHere(this);
        applying_=true;
        refreshApply();
        QString error;
        const bool applied=callback(requested,&error);
        if (!stillHere) return;
        applying_=false;
        if (applied) {
            startup_.enabled=requested;
            startup_.error.clear();
        }
        showStartupError(applied ? QString{} : (error.isEmpty()?QStringLiteral("未能保存启动设置。"):error));
        refreshApply();
    }

    StartupStatus startup_;
    std::function<bool(bool,QString*)> applyStartup_;
    aero_ela::ToggleSwitch* startupEnabled_=nullptr;
    QPushButton* startupApply_=nullptr;
    QLabel* startupError_=nullptr;
    bool applying_=false;
};

} // namespace productivity
