 // The panel is independent of the Explorer journal. A shelf is a view of
 // one existing grid or file list: never duplicate rows, HWND or shell ownership.
 glass_widgets::Preferences widgets_;
 glass_widgets::Store widgetStore_;
 std::unique_ptr<glass_widgets::WeekPanel> weekPanel_;
 std::unique_ptr<AppearanceDialog> weekAppearance_;
 std::unique_ptr<glass_widgets::CityDialog> cityPicker_;
 QPointer<QAction> weekCheck_;
 bool firstLayout_=false,widgetsStarted_=false;
 static bool isNewProfile(const QString& file){
  auto present=[](const QString& path){
   const QFileInfo info(path);return info.exists()||info.isSymLink()||info.isJunction();
  };
  return !present(file)&&!present(native_card_ui::AppearanceStore::pathForConfig(file))&&
    !present(memo::pathForConfig(file))&&!present(glass_widgets::Store::pathFor(file))&&
    !present(glass_widgets::Store::legacyPath(file))&&!present(studio::PreferenceFile::pathFor(file))&&
    !present(studio::rail::OptionsFile::pathFor(file))&&!present(file+QStringLiteral(".translate-v1.json"));
 }
 static bool supportsRail(const QString& kind){return kind==u"grid"||kind==u"files";}
 void initWidgets(){
  if(!widgetStore_.load(args_.config,widgets_))return;
  // A pre-existing layout is never auto-converted. Discard orphaned view
  // choices in memory only, and write them with the next explicit change.
  for(auto it=widgets_.shelves.begin();it!=widgets_.shelves.end();)
   if(!supportsRail(catalog_.value(it.key())))it=widgets_.shelves.erase(it);else ++it;
 }
 void arrangeInitialCards(HWND list){
  if(widgets_.shelves.isEmpty())return;
  RECT view{};qreal scale=1.;
  if(!PositionProbeCard::measureViewport(list,view,scale))return;
  const auto work=pixelRect(view);
  if(!QFileInfo::exists(args_.config)&&widgets_.shelves.contains("grid-1")){
   const double right=work.width()/scale;
   for(auto& c:loaded_.layout.cards){
    if(c.id==u"files-1"){
     // Reserve one rail and a gap. Only size a new layout; never move an existing list.
     const double reserve=widgets_.shelves.value("grid-1").enabled?aero_dock::width+aero_dock::inset+20.:30.;
     const double fileWidth=qBound(250.,right-reserve-354.,364.);
     c.expandedSizeDip={fileWidth,266.};c.anchorDip={qMax(0.,right-reserve-fileWidth),30.};
    }else if(c.id==u"grid-1"){
     c.anchorDip=right>=1050.?QPointF(354.,30.):QPointF(qMax(0.,right-315.),314.);
    }
   }
  }
  // A migrated horizontal strip may have another card at the top right.
  // Resolve before presentation; no visible jump and no write on startup.
  std::vector<QRect> used;
  const int gap=qRound(scale*10);
  const auto occupy=[&](QRect box){used.push_back(box.adjusted(-gap,-gap,gap,gap));};
  for(const auto& c:loaded_.layout.cards){
   const auto v=widgets_.shelves.value(c.id);
   if(v.enabled&&!v.placed)continue;
   const double x=v.enabled?aero_dock::edgeX(work.width()/scale,v.edge,v.anchor.x()):c.anchorDip.x();
   const double y=v.enabled?v.anchor.y():c.anchorDip.y();
   const auto size=v.enabled?QSizeF(aero_dock::width,v.height):c.expandedSizeDip;
   auto px=QSize(qRound(size.width()*scale),qRound(size.height()*scale)).boundedTo(work.size());
   const auto origin=work.topLeft()+QPoint(qRound(x*scale),qRound(y*scale));
   occupy(QRect(newCardOrigin(work,px,origin,{}),px));
  }
  for(auto it=widgets_.shelves.begin();it!=widgets_.shelves.end();++it){
   if(!it->enabled||it->placed)continue;
   occupy(placeRail(work,scale,*it,used));
  }
 }
 bool writeWidgets(glass_widgets::Preferences next,QString* why=nullptr){
  QString error;
  if(!widgetStore_.save(next,&error)){
   if(why)*why=error;else dropNotice(error);
   return false;
  }
  widgets_=std::move(next);return true;
 }
 void forgetShelf(const QString& key){
  if(!widgets_.shelves.contains(key))return;
  auto next=widgets_;next.shelves.remove(key);writeWidgets(std::move(next));
 }
 std::vector<QRect> occupiedFrames(const PositionProbeCard* exclude=nullptr,int gap=0)const{
  std::vector<QRect> areas;
  const auto add=[&](HWND h){
   RECT frame{};
   if(h&&IsWindowVisible(h)&&GetWindowRect(h,&frame))
    areas.push_back(pixelRect(frame).adjusted(-gap,-gap,gap,gap));
  };
  for(const auto& item:cards_)if(item.second.get()!=exclude)add(item.second->hwnd());
  for(const auto& item:memoCards_)if(item.second->isVisible())add(item.second->hwnd());
  if(weekPanel_&&weekPanel_->isVisible())add(weekPanel_->hwnd());
  return areas;
 }
 static QRect placeRail(QRect work,double ratio,glass_widgets::Shelf& v,const std::vector<QRect>& avoid){
  const double w=work.width()/ratio,h=work.height()/ratio;
  const double height=aero_dock::availableHeight(h,v.height,false);
  const auto size=QSize(qRound(aero_dock::width*ratio),qRound(height*ratio)).boundedTo(work.size());
  const auto preferred=work.topLeft()+QPoint(qRound(aero_dock::edgeX(w,1,0)*ratio),(work.height()-size.height())/2);
  auto safe=newCardOrigin(work,size,preferred,avoid);
  // Prefer a shorter rail at the right over covering the user's file card.
  // For a second rail, keep the full height in the nearest open column.
  if(safe.x()!=preferred.x()){
   for(int n=aero_dock::capacity({0,0,w,height})-1;n>=4;--n){
    const QSize shorter(size.width(),qRound((aero_dock::header+n*aero_dock::pitch+aero_dock::footer)*ratio));
    const QPoint at(preferred.x(),work.y()+(work.height()-shorter.height())/2);
    const auto candidate=newCardOrigin(work,shorter,at,avoid);
    const QRect box(candidate,shorter);
    if(candidate.x()!=at.x()||std::any_of(avoid.begin(),avoid.end(),[&](const QRect& a){return a.intersects(box);}))continue;
    v.placed=true;v.anchor=QPointF(candidate-work.topLeft())/ratio;v.height=shorter.height()/ratio;v.edge=1;
    return box;
   }
  }
  // Leave the normal right rail centred as the work area changes. Multiple
  // rails can sit next to one another; a displaced one remembers its offset.
  if(safe!=preferred){
   v.placed=true;v.anchor=QPointF(safe-work.topLeft())/ratio;v.height=size.height()/ratio;
   v.edge=aero_dock::edgeFor(w,v.anchor.x());
  }
  return QRect(safe,size);
 }
 void suggestShelf(const PositionProbeCard& card,glass_widgets::Shelf& v)const{
  if(!v.enabled||v.placed)return;
  const auto work=pixelRect(card.workAreaScreen());const double ratio=card.pixelsPerDip();
  if(!work.isEmpty()&&std::isfinite(ratio)&&ratio>0.)
   placeRail(work,ratio,v,occupiedFrames(&card,qRound(ratio*10)));
 }
 bool restoreCardView(PositionProbeCard& card,const native_layout::CardState& c,
                      const glass_widgets::Shelf& v){
  if(!v.enabled||!supportsRail(c.kind))
   return card.restoreView(false,{c.anchorDip,c.expandedSizeDip,c.collapsed,c.scrollOffset});
  const auto work=card.workAreaScreen();
  const double ratio=card.pixelsPerDip();
  if(!std::isfinite(ratio)||ratio<=0.)return false;
  const double w=(work.right-work.left)/ratio,h=(work.bottom-work.top)/ratio;
  const double height=aero_dock::availableHeight(h,v.height,v.placed);
  const double x=aero_dock::edgeX(w,v.placed?v.edge:1,v.anchor.x());
  const double y=v.placed?v.anchor.y():qMax(0.,(h-height)/2.);
  return card.restoreView(true,{{x,y},{aero_dock::width,height},v.collapsed,v.scroll});
 }
 void recordShelf(const QString& key,PositionProbeCard& card,unsigned fields){
  auto next=widgets_;auto& v=next.shelves[key];const auto g=card.persistentState();
  if(fields&(PositionProbeCard::Size|PositionProbeCard::Anchor)){
   v.placed=true;v.anchor=g.anchorDip;v.height=g.expandedSizeDip.height();
   const auto work=card.workAreaScreen();
   v.edge=aero_dock::edgeFor((work.right-work.left)/card.pixelsPerDip(),v.anchor.x());
  }
  if(fields&PositionProbeCard::Fold)v.collapsed=g.collapsed;
  if(fields&PositionProbeCard::Scroll)v.scroll=g.scrollOffset;
  // Keep the full-size list or grid geometry separate from the rail.
  writeWidgets(std::move(next));
 }
 bool toggleDock(const Id& key,aero_dock::Placement placement=aero_dock::Placement::Toggle){
  if(!mutableNow()||!settleBeforeDialog())return false;
  const auto* c=record(key);const auto window=cards_.find(key);
  if(!c||!supportsRail(c->kind)||window==cards_.end()||groupFor(model_->layout(),c->id))return false;
  auto& card=*window->second;
  if(!card.readyToPersist()){dropNotice(QStringLiteral("请先结束拖动再切换布局。"));return false;}
  const bool old=card.isDock();const auto saved=card.persistentState();
  auto next=widgets_;auto& v=next.shelves[c->id];
  if(placement==aero_dock::Placement::Toggle){
   v.enabled=!old;
   suggestShelf(card,v);
  }else{
   // Picking the current edge never toggles the rail off. Only this card
   // moves; keep its vertical position, size, scroll and folded state.
   const auto work=card.workAreaScreen();
   const auto ratio=card.pixelsPerDip();
   if(!std::isfinite(ratio)||ratio<=0.||IsRectEmpty(&work))return false;
   const double w=(work.right-work.left)/ratio,h=(work.bottom-work.top)/ratio;
   const double height=aero_dock::availableHeight(h,v.height,v.placed);
   const double y=v.placed?qBound(0.,v.anchor.y(),h-height):(h-height)/2.;
   v.enabled=v.placed=true;
   v.edge=placement==aero_dock::Placement::Left?-1:1;
   v.anchor={aero_dock::edgeX(w,v.edge,0.),y};
   v.height=height;
  }
  if(!restoreCardView(card,*c,v)){dropNotice(QStringLiteral("切换视图失败，已保留当前布局。"));return false;}
  if(!writeWidgets(std::move(next))){
   if(!card.restoreView(old,saved))dropNotice(QStringLiteral("请重新打开以恢复已保存的布局。"));
   return false;
  }
  model_->invalidateEdits();
  if(search_&&search_->isVisible())updateSearch();
  if(settings_&&settings_->isVisible())settings_->setCards(settingsChoices());
  refreshStudio();
  return true;
 }
 void syncWeekAction(){
  if(weekCheck_){QSignalBlocker guard(weekCheck_);weekCheck_->setChecked(weekPanel_&&weekPanel_->isVisible());}
  if(settings_&&settings_->isVisible())settings_->setCards(settingsChoices());
  refreshStudio();
 }
 void closeWeekEditors(){
  if(weekAppearance_&&weekAppearance_->isVisible())weekAppearance_->reject();
  if(cityPicker_&&cityPicker_->isVisible())cityPicker_->reject();
 }
 bool saveWeek(glass_widgets::Week value,QString* error=nullptr){
  if(stopping_||closeRequested_||memoClosing_||allowDestroy_)return false;
  auto next=widgets_;next.week=value;
  if(!writeWidgets(std::move(next),error))return false;
  if(!value.visible)closeWeekEditors();
  if(weekPanel_)weekPanel_->restore(value);
  syncWeekAction();return true;
 }
 void showWeekAppearance(){
  if(!weekPanel_||!weekPanel_->isVisible()||stopping_||closeRequested_)return;
  if(weekAppearance_&&weekAppearance_->isVisible()){weekAppearance_->raise();weekAppearance_->activateWindow();return;}
  weekAppearance_=std::make_unique<AppearanceDialog>(QStringLiteral("时钟与周历"),widgets_.week.style,
   [this](card_appearance::Settings v){if(weekPanel_)weekPanel_->previewStyle(v);},
   [this](card_appearance::Settings v,bool,QString* error){
    auto next=widgets_.week;next.style=v;return saveWeek(next,error);
   });
  auto* editor=weekAppearance_.get();
  if(auto* all=editor->findChild<QPushButton*>("applyAllAppearanceButton"))all->hide();
  connect(editor,&QDialog::finished,this,[this]{if(weekPanel_)weekPanel_->finishPreview();});
  editor->show();editor->raise();editor->activateWindow();
 }
 void chooseWeatherCity(){
  if(!weekPanel_||!weekPanel_->isVisible()||stopping_||closeRequested_)return;
  if(cityPicker_&&cityPicker_->isVisible()){cityPicker_->raise();cityPicker_->activateWindow();return;}
  cityPicker_=std::make_unique<glass_widgets::CityDialog>(widgets_.week.city,[this](glass_widgets::City city,QString* error){
   auto next=widgets_.week;next.city=std::move(city);return saveWeek(next,error);
  });
  cityPicker_->show();cityPicker_->raise();cityPicker_->activateWindow();
 }
 bool setWeekVisible(bool on){
  if(!widgetStore_.writable()||stopping_||closeRequested_||memoClosing_||allowDestroy_)return false;
  auto target=widgets_.week;target.visible=on;
  if(!on)return saveWeek(target);
  if(!weekPanel_){
   glass_widgets::WeekPanel::Hooks hooks;
   hooks.place=[this](HWND hwnd){return desktopBandPlace(hwnd,reinterpret_cast<HWND>(inventory_.identity.window));};
   hooks.commit=[this](const glass_widgets::Week& v){return saveWeek(v);};
   hooks.appearance=[this]{showWeekAppearance();};hooks.chooseCity=[this]{chooseWeatherCity();};
   hooks.settings=[this]{showSettings();};hooks.quit=[this]{requestClose();};
   weekPanel_=std::make_unique<glass_widgets::WeekPanel>(target,std::move(hooks));
  }else weekPanel_->restore(target);
  if(!weekPanel_->present()){dropNotice(QStringLiteral("时钟显示失败，可稍后从托盘重试。"));return false;}
  if(!widgets_.week.visible&&!saveWeek(target)){weekPanel_->restore(widgets_.week);return false;}
  syncWeekAction();return true;
 }
 // Persist the empty grid once, even if the user never moves it. Run this
 // only after the native card has actually been presented, never on preflight.
 void saveInitialProfile(){
  QString why;
  if(!isNewProfile(args_.config)||!native_card_ui::DynamicJointStore::save(args_.config,model_->projection(),&why)){
   dropNotice(why.isEmpty()?QStringLiteral("未写入初始布局，已有配置已保留。"):why);
   return;
  }
  if(!studioFile_.save(studioPrefs_,why))dropNotice(why);
 }
 void startWidgets(){
  if(!tray_||widgetsStarted_)return;
  widgetsStarted_=true;
  auto* menu=tray_->menu();
  if(firstLayout_)saveInitialProfile();
  startStudio(menu);
  if(firstLayout_){
   firstLayout_=false;
   // Queue after the island. No modal setup wizard and no repeated pop-up.
   QTimer::singleShot(0,this,[this]{
    if(!studioClosing()&&!studioWindow_&&(!settings_||!settings_->isVisible()))showSettings();
   });
  }
  auto* check=new QAction(QStringLiteral("时钟与周历"),menu);
  check->setObjectName("trayWeekPanel");weekCheck_=check;check->setCheckable(true);
  menu->insertAction(menu->findChild<QAction*>("traySettings"),check);
  connect(check,&QAction::triggered,this,[this](bool checked){setWeekVisible(checked);syncWeekAction();});
  if(!widgetStore_.writable()){
   check->setEnabled(false);dropNotice(QStringLiteral("组件设置损坏，已保留原文件并使用网格模式。"));return;
  }
  if(widgets_.week.visible)setWeekVisible(true);
  syncWeekAction();
 }
 void releaseWidgets(){
  releaseStudio();
  closeWeekEditors();cityPicker_.reset();weekAppearance_.reset();weekPanel_.reset();
 }
