 // The Codex receiver and settings example never own a desktop item.
 studio::rail::OptionsFile railFile_;
 studio::rail::Options railOptions_;
 std::unique_ptr<studio::rail::Runtime> railRuntime_;
 QPointer<QAction> tasksAction_;
 studio::rail::Runtime::Signal railSignal_=studio::rail::Runtime::Signal::None;
 studio::PreferenceFile studioFile_;
 studio::Preferences studioPrefs_;
 std::unique_ptr<studio::Island> island_;
 std::unique_ptr<studio::StudioWindow> studioWindow_;
 QPointer<QAction> islandCheck_;
 productivity::StartupStatus studioStartup_;
 bool studioClosing()const{return stopping_||closeRequested_||allowDestroy_||memoClosing_||restoring_;}
 bool islandVisible()const{return island_&&island_->isVisible();}
 void refreshStudio(){
  if(studioWindow_&&studioWindow_->ready())studioWindow_->refresh();
 }
 void styleCards(bool redraw){
  auto& live=card_visual::finish;
  live.surface=studioPrefs_.material==u"mist"?card_visual::Surface::Mist:
               studioPrefs_.material==u"crystal"?card_visual::Surface::Crystal:card_visual::Surface::Classic;
  live.scale=studioPrefs_.iconScale/100.;
  live.lift=studioPrefs_.motion;
  if(!redraw)return;
  for(const auto& pair:cards_)if(!pair.second->tabHidden())pair.second->refreshFinish();
  if(weekPanel_)weekPanel_->update();
 }
 void initStudio(){
  studioPrefs_=studioFile_.load(args_.config);
  railOptions_=railFile_.load(args_.config);
  // Show the island on a clean profile. This is not consent to read activity.
  if(firstLayout_&&studioFile_.writable())studioPrefs_.island=true;
  styleCards(false);
 }
 void ensureIsland(){
  if(island_||!studioPrefs_.island||studioClosing())return;
  studio::IslandHooks hooks;
  // The island has its own z-order, separate from cards and settings.
  // Nothing here requires the settings window or a shell desktop anchor.
  hooks.place=studio::Island::placeFloating;
  hooks.occupied=[this]{return occupiedFrames();};
  hooks.settings=[this]{if(!studioClosing())showSettings();};
  hooks.selected=[this](const studio::rail::Key& k){if(railRuntime_)railRuntime_->select(k);};
#ifdef AERONEST_INSTANT_STUDIO
  hooks.display=[this](QString key,QJsonValue value){
   const auto error=changeStudio(key,value);
   refreshStudio();return error;
  };
  studio::WorkspaceHooks dashboard;
  dashboard.layout=args_.config;
  dashboard.arrange=[this](QString order){
   const auto error=changeStudio("widgets",order);
   refreshStudio();return error;
  };
  dashboard.finished=[this](QString message){
   if(studioClosing()||!tray_)return;
   if(auto* icon=tray_->findChild<QSystemTrayIcon*>())icon->showMessage("AeroNest",message,QSystemTrayIcon::Information,4000);
  };
  hooks.workspace=std::move(dashboard);
#endif
  island_=std::make_unique<studio::Island>(studioPrefs_,std::move(hooks));
  if(wakeQueued_||railObscured()||(railRuntime_&&railRuntime_->suspended()))island_->setPaused(true);
  island_->setOptions(railOptions_);
 }
 void stopRail(){
  if(railRuntime_){railRuntime_->stop();railRuntime_.reset();}
  island_.reset();railSignal_=studio::rail::Runtime::Signal::None;
 }
 static bool railObscured(){return studio::rail::visibility::pause();}
 void suspendRail(){
  if(island_)island_->setPaused(true);
  if(railRuntime_)railRuntime_->suspend();
 }
 void syncRail(){
  if(!railRuntime_||wakeQueued_||studioClosing())return;
  if(railRuntime_->suspended())railRuntime_->resume();
  if(!island_||(!island_->needsLayout()&&!railRuntime_->muted()))return;
  const bool hidden=railObscured();
  if(hidden)island_->setPaused(true);
  if(railRuntime_->quiet(hidden))island_->setView(railRuntime_->view());
  if(!hidden){island_->setPaused(false);island_->reflow();}
 }
 bool multiPanel()const{
#ifdef AERONEST_INSTANT_STUDIO
  return !railOptions_.classic;
#else
  return false;
#endif
 }
 bool codexEnabled()const{return multiPanel()?railOptions_.wantsCodex():railOptions_.active();}
 void configureRail(){
  if(studioClosing()||!studioPrefs_.island||(!multiPanel()&&!codexEnabled())){stopRail();return;}
  if(!railRuntime_){
   railRuntime_=std::make_unique<studio::rail::Runtime>(studio::rail::Feed::defaultChannel(),
    [this](const studio::rail::View& v){
     if(studioClosing()||!railRuntime_||!studioPrefs_.island||!codexEnabled())return;
     if(v.primary)ensureIsland();
     if(island_){
      const bool hidden=railRuntime_->suspended()||wakeQueued_||railObscured();
      railRuntime_->quiet(hidden);
      if(hidden)island_->setPaused(true);
      island_->setView(railRuntime_->view());
      if(!hidden)island_->setPaused(false);
     }
     const auto signal=railRuntime_->signalQuality();
     if(railSignal_!=signal){
      railSignal_=signal;refreshStudio();
     }
    });
  }
  railRuntime_->configure(codexEnabled(),railOptions_.consent,railOptions_.localProgress);
  if(multiPanel())ensureIsland();
  if(island_){
   const bool hidden=wakeQueued_||railRuntime_->suspended()||railObscured();
   if(hidden)island_->setPaused(true);
   island_->setOptions(railOptions_);island_->setView(railRuntime_->view());
   island_->configure(studioPrefs_);if(!hidden)island_->setPaused(false);
  }
 }
 QString railStatus()const{
  if(!railFile_.writable())return QStringLiteral("接入已停用。灵动岛设置有误，已保留原文件。");
  if(!codexEnabled()&&railOptions_.active())return QStringLiteral("已隐藏 Codex 标签，暂停读取。");
  if(!railOptions_.active())return QStringLiteral("读取本机会话标题、状态和用量。");
  if(!studioPrefs_.island)return QStringLiteral("灵动岛已关闭，已暂停更新。");
  if(!railRuntime_||railRuntime_->suspended())return QStringLiteral("已暂停，返回桌面后更新。");
  using Signal=studio::rail::Runtime::Signal;
  switch(railRuntime_->signalQuality()){
   case Signal::Searching:return QStringLiteral("正在检查近期的本机活动…");
   case Signal::Unavailable:return QStringLiteral("本地会话目录不可用，稍后自动重试。");
   case Signal::Idle:return QStringLiteral("近 30 分钟没有可显示的本机活动。");
   case Signal::Recent:return QStringLiteral("每 5 秒更新。点击用量条查看项目统计。");
   case Signal::Located:case Signal::Confirmed:return QStringLiteral("已接收客户端状态。");
   case Signal::Hints:return QStringLiteral("正在使用 Hook 提示，未读取本机进度。");
   default:return railRuntime_->listening()?QStringLiteral("正在等待 Hook 事件。"):QStringLiteral("事件接入未连接。");
  }
 }
 void syncIslandCheck(){
  if(islandCheck_){const QSignalBlocker guard(islandCheck_);islandCheck_->setChecked(studioPrefs_.island);}
  if(tasksAction_)tasksAction_->setEnabled(studioPrefs_.island);
 }
 QString changeStudio(QString key,QJsonValue value){
  if(studioClosing())return QStringLiteral("程序正在退出，请稍后再试。");
  QString error;
  if(key==u"islandScale"||key==u"alwaysOnTop"){
   const auto edited=railOptions_.withDisplay(key,value);
   if(!edited)return QStringLiteral("请检查置顶开关或大小（75%–150%）。");
   if(edited->json()==railOptions_.json())return {};
   if(!railFile_.save(*edited,error))return error;
   railOptions_=*edited;
   if(island_)island_->setDisplay(railOptions_);
   return {};
  }
  if(key==u"islandGlass"){
   const auto edited=railOptions_.withAppearance(value.toObject());
   if(!edited)return QStringLiteral("请输入六位十六进制颜色，透明度范围为 0–85%。");
   if(edited->appearance()==railOptions_.appearance())return {};
   if(!railFile_.save(*edited,error))return error;
   railOptions_=*edited;
   if(island_)island_->setAppearance(railOptions_);
   return {};
  }
  if(key==u"widgets"){
   if(!value.isString()||!studio::rail::Options::validWidgets(value.toString()))return QStringLiteral("请至少选择一个组件。");
   auto edited=railOptions_;edited.widgets=value.toString();
   if(edited.widgets!=railOptions_.widgets&&!railFile_.save(edited,error))return error;
   railOptions_=edited;configureRail();return {};
  }
  if(key==u"localProgress"||key==u"consent"||key==u"avoidFps"||key==u"showMeters"||key==u"autoFocus"||key==u"localClaude"||key==u"classic"){
   const auto options=railOptions_.change(key,value.toBool());
   if(!value.isBool()||!options)return QStringLiteral("无效的灵动岛设置。");
   if(options->json()!=railOptions_.json()&&!railFile_.save(*options,error))return error;
   railOptions_=*options;configureRail();return {};
  }
  const auto next=studioPrefs_.change(key,value);
  if(!next||!studioFile_.writable())return QStringLiteral("设置无效，原设置已保留。");
  if(next->json()!=studioPrefs_.json()&&!studioFile_.save(*next,error)){syncIslandCheck();return error;}
  studioPrefs_=*next;
  if(key==u"island")configureRail();
  else if(island_)island_->configure(studioPrefs_);
  if(key==u"material"||key==u"motion"||key==u"iconScale")styleCards(true);
  syncIslandCheck();return {};
 }
 QJsonObject studioState()const{
  QJsonArray cards;
  for(const auto& c:settingsChoices()){
   const auto type=c.kind.isEmpty()?catalog_.value(c.id):c.kind;
   cards.append(QJsonObject{{"id",c.id},{"label",c.label},{"kind",type}});
  }
  auto state=studioPrefs_.json();
  state.insert("island",studioPrefs_.island);
  state.insert("consent",railOptions_.consent);
  state.insert("localProgress",railOptions_.localProgress);
  state.insert("localClaude",railOptions_.localClaude);
  state.insert("classic",railOptions_.classic);
  state.insert("autoFocus",railOptions_.autoFocus);
  state.insert("alwaysOnTop",railOptions_.alwaysOnTop);
  state.insert("islandScale",railOptions_.scalePercent);
  state.insert("widgets",railOptions_.widgets);
  state.insert("islandGlass",railOptions_.appearance());
  state.insert("avoidFps",railOptions_.avoidFps);
  state.insert("showMeters",railOptions_.showMeters);
  state.insert("railWritable",railFile_.writable());
  state.insert("railStatus",railStatus());
  state.insert("cards",cards);
  state.insert("version",QCoreApplication::applicationVersion());
  state.insert("writable",studioFile_.writable());
  state.insert("week",weekPanel_&&weekPanel_->isVisible());
  state.insert("weekWritable",widgetStore_.writable());
  state.insert("city",widgets_.week.city.name);
  state.insert("startup",studioStartup_.enabled);
  state.insert("startupManaged",studioStartup_.managed);
  return state;
 }
 QString onStudioMessage(const QJsonObject& obj){
  const auto invalid=QStringLiteral("操作无效，未更改设置。");
  const auto busy=QStringLiteral("请先完成当前操作，再试一次。");
  if(studioClosing())return busy;
  const auto op=obj.value("op").toString();
  const auto key=obj.value("key").toString();
  const auto value=obj.value("value");
#ifndef AERONEST_INSTANT_STUDIO
  if(key==u"consent"||key==u"localProgress"||key==u"localClaude"||key==u"widgets"||key==u"islandGlass"||key==u"alwaysOnTop"||key==u"islandScale"||key==u"autoFocus"||key==u"classic")return invalid;
#endif
  if(op==u"set"&&obj.size()==3&&value.isBool()){
   if(key==u"week")return setWeekVisible(value.toBool())?QString():QStringLiteral("时钟设置未保存，请稍后重试。");
   if(key==u"startup"){
    if(!productivityReady()||!startupPref_)return busy;
    const auto old=studioStartup_;studioStartup_=startupPref_->status();
    if(!studioStartup_.managed||old.enabled!=studioStartup_.enabled)
     return QStringLiteral("登录启动状态已变化，请重新确认。");
    if(studioStartup_.enabled==value.toBool())return {};
    QString why;
    const bool ok=startupPref_->setEnabled(value.toBool(),&why);
    studioStartup_=startupPref_->status();
    return ok?QString():(why.isEmpty()?QStringLiteral("启动项未更改。"):why);
   }
  }
  if(op==u"set"&&obj.size()==3&&!key.isEmpty())return changeStudio(key,value);
  if(op==u"appearance"&&obj.size()==2){
   const auto id=obj.value("id").toString();
   for(const auto& c:settingsChoices())if(c.id==id){
    if(c.kind==u"memo"?!memoReady():!productivityReady())return busy;
    showAppearanceById(id);return {};
   }
   return QStringLiteral("未找到这张卡片，请重新选择。");
  }
  if(op==u"city"&&obj.size()==1){
   if(!weekPanel_||!weekPanel_->isVisible())return QStringLiteral("请先打开时钟与周历。");
   chooseWeatherCity();return {};
  }
  if(op==u"search"&&obj.size()==1){if(!productivityReady())return busy;showSearch();return {};}
  return invalid;
 }
 void showSettings(){
  if((!productivityReady()&&!memoReady())||studioClosing())return;
  if(settings_&&settings_->isVisible()){settings_->raise();settings_->activateWindow();return;}
  auto syncStartup=[this]{
   if(!startupPref_)startupPref_=std::make_unique<productivity::StartupPreference>(launchSpec());
   studioStartup_=startupPref_->status();
  };
#ifdef AERONEST_WEBVIEW2
  syncStartup();
#endif
  if(!studioWindow_){
   studio::WindowHooks hooks;
   hooks.snapshot=[this]{return studioState();};
   hooks.command=[this](const QJsonObject& message){return onStudioMessage(message);};
   hooks.classic=[this]{if(!studioClosing())showClassicSettings();};
   hooks.syncStartup=syncStartup;
#ifdef AERONEST_WEBVIEW2
   // Keep WebView's disposable profile beside this layout, not in AppData.
   auto cache=QFileInfo(args_.config).absoluteDir().absoluteFilePath(QStringLiteral(".aeronest-web"));
   if(QFileInfo(cache).isSymLink()||QFileInfo(cache).isJunction()){showClassicSettings();return;}
#else
   const QString cache;
#endif
   studioWindow_=std::make_unique<studio::StudioWindow>(cache,std::move(hooks));
   if(tray_)studioWindow_->setWindowIcon(QIcon(QDir(QCoreApplication::applicationDirPath()).filePath("app.ico")));
  }
  studioWindow_->present();telemetry();
 }
 void startStudio(QMenu* menu){
  auto* anchor=menu->findChild<QAction*>("traySettings");
  auto* check=new QAction(QStringLiteral("顶部灵动岛"),menu);
  check->setObjectName("trayIsland");islandCheck_=check;check->setCheckable(true);
  check->setEnabled(studioFile_.writable());menu->insertAction(anchor,check);
  connect(check,&QAction::triggered,this,[this](bool enabled){
   const auto error=changeStudio("island",enabled);
   if(!error.isEmpty())dropNotice(error);
   syncIslandCheck();refreshStudio();
  });
  tasksAction_=new QAction(QStringLiteral("打开灵动岛"),menu);
  tasksAction_->setObjectName("trayCodexTasks");menu->insertAction(anchor,tasksAction_);
  connect(tasksAction_,&QAction::triggered,this,[this]{
   if(studioClosing()||!studioPrefs_.island)return;
   if(!multiPanel()&&!codexEnabled()){showSettings();return;}
   if(wakeQueued_||railObscured())return;
   ensureIsland();if(railRuntime_)railRuntime_->refresh();
   if(island_)island_->showFromTray();
  });
  // The native menu remains available independently of the settings renderer.
  auto* quick=new QMenu(QStringLiteral("快速外观"),menu);
  quick->setObjectName("studioQuick");
  menu->insertMenu(anchor,quick);
  auto choices=[this](QMenu* m,const QString& key,const QList<QPair<QString,QJsonValue>>& options){
   for(const auto& entry:options){
    auto* item=m->addAction(entry.first);item->setCheckable(true);item->setEnabled(studioFile_.writable());
    connect(m,&QMenu::aboutToShow,item,[this,item,key,v=entry.second]{item->setChecked(studioPrefs_.json().value(key)==v);});
    connect(item,&QAction::triggered,this,[this,key,v=entry.second]{
     const auto error=changeStudio(key,v);if(!error.isEmpty())dropNotice(error);refreshStudio();
    });
   }
  };
  choices(quick,"material",{{QStringLiteral("经典玻璃"),"classic"},{QStringLiteral("柔雾"),"mist"},{QStringLiteral("水晶"),"crystal"}});
  quick->addSeparator();
  choices(quick->addMenu(QStringLiteral("快捷方式图标")),"iconScale",{{QStringLiteral("小"),85},{QStringLiteral("标准"),100},{QStringLiteral("大"),115}});
  auto flag=[this,quick](const QString& label,const QString& key){
   auto* item=quick->addAction(label);item->setCheckable(true);
   item->setEnabled(key==u"showMeters"?railFile_.writable():studioFile_.writable());
   connect(quick,&QMenu::aboutToShow,item,[this,item,key]{
    item->setChecked(key==u"showMeters"?railOptions_.showMeters:studioPrefs_.json().value(key).toBool());
   });
   connect(item,&QAction::triggered,this,[this,key](bool checked){
    const auto error=changeStudio(key,checked);if(!error.isEmpty())dropNotice(error);refreshStudio();
   });
  };
  flag(QStringLiteral("悬停展开灵动岛"),"hover");flag(QStringLiteral("单栏显示系统占用"),"showMeters");
  flag(QStringLiteral("灵动岛与图标动效"),"motion");
  quick->addSeparator();
  quick->addAction(QStringLiteral("原版设置…"),this,[this]{
   if(studioWindow_)studioWindow_->hide();if(!studioClosing())showClassicSettings();
  });
  if(!studioFile_.writable())dropNotice(QStringLiteral("外观配置无法识别，已保留原文件和原有卡片。"));
  if(studioPrefs_.island&&(multiPanel()||codexEnabled()))
   QTimer::singleShot(0,this,[this]{if(!studioClosing()){configureRail();refreshStudio();}});
  syncIslandCheck();
 }
 void releaseStudio(){
  stopRail();studioWindow_.reset();
  card_visual::finish={};
 }
