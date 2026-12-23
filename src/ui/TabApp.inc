 // All tab actions run on the application queue, after native mouse capture
 // and pop-up menus have closed. They never submit an Explorer mutation.
 using Layout=native_layout::Workspace;
 using TabAction=card_tabs::Command;

 static card_tabs::Labels tabLabels(const Layout& w,const QStringList& ids){
  card_tabs::Labels result;
  QHash<QString,int> count,ordinal;
  for(const auto& key:ids){
   const auto* card=card_tabs::find(w,key);if(!card)continue;
   const bool grid=card->kind==u"grid";
   const auto label=card->name.trimmed().isEmpty()?card_tabs::fallback(grid):card->name;
   ++count[label.toCaseFolded()];result.append({key,label,grid});
  }
  // Identical names are legal. Disambiguate only in the tab UI, never by
  // renaming cards or using the visible name as a storage key.
  for(auto& item:result){
   const auto key=item.text.toCaseFolded();
   if(count[key]>1)item.text+=QStringLiteral(" · %1").arg(++ordinal[key]);
  }
  return result;
 }
 static card_tabs::Strip tabsFor(const Layout& w,const QString& id){
  card_tabs::Strip out;
  if(const auto* group=groupFor(w,id)){
   out.position=group->position;
   out.labels=tabLabels(w,group->pages);out.current=int(group->pages.indexOf(group->active));
  }
  return out;
 }
 card_tabs::Labels mergeChoices(const Id& source)const{
  if(!model_)return {};
  const auto& w=model_->layout();QStringList ids;
  for(const auto& c:w.cards){
   const auto key=c.id.toStdString();
   if(key!=source&&pageVisible(w,c.id)&&cards_.count(key)&&!cards_.at(key)->tabHidden())
    ids.append(c.id);
  }
  auto options=tabLabels(w,ids);
  for(auto& option:options){
   if(const auto* group=groupFor(w,option.id))
    option.text+=QStringLiteral("  ·  %1 页").arg(group->pages.size());
   else if(const auto* row=card_tabs::find(w,option.id);row&&!row->name.isEmpty()&&row->name!=card_tabs::fallback(option.grid))
    option.text+=QStringLiteral("  ·  ")+card_tabs::fallback(option.grid);
  }
  return options;
 }
 // A rail joins as a normal file list or grid. Its standalone settings stay in the
 // widget store so a split brings back the rail at its original edge.
 glass_widgets::Shelf shelfFor(const Layout& w,const QString& id)const{
  return groupFor(w,id)?glass_widgets::Shelf{}:widgets_.shelves.value(id);
 }
 card_tabs::Position initialTabPosition(const Layout& w,const QString& id)const{
  const auto v=shelfFor(w,id);
  if(!v.enabled||!v.edge)return card_tabs::Position::Top;
  return v.edge<0?card_tabs::Position::Left:card_tabs::Position::Right;
 }
 bool restorePage(PositionProbeCard& card,const Layout& w,const native_layout::CardState& c){
  const auto view=frameFor(w,c);
  card.setTabStrip(tabsFor(w,c.id));
  card.setPinned(view.pinned);
  return restoreCardView(card,view,shelfFor(w,c.id));
 }
 bool stagePages(const Layout& w,const QStringList& affected){
  // Always display the replacement before retiring its predecessor. Do not
  // repaint, resize or hide a window outside the two affected groups.
  for(const auto& id:affected){
   const auto* c=card_tabs::find(w,id);
   if(!c||!pageVisible(w,id))continue;
   const auto it=cards_.find(id.toStdString());if(it==cards_.end())return false;
   auto& target=*it->second;
   if(!restorePage(target,w,*c)||!target.showTab())return false;
  }
  for(const auto& id:affected){
   if(!card_tabs::find(w,id)||pageVisible(w,id))continue;
   const auto it=cards_.find(id.toStdString());
   if(it==cards_.end()||(!it->second->tabHidden()&&!it->second->parkTab()))return false;
  }
  return true;
 }
 template<class Commit>
 bool applyPages(const Layout& proposed,QStringList affected,Commit commit,QString* error){
  affected.removeDuplicates();
  for(const auto& id:affected){
   auto it=cards_.find(id.toStdString());
   if(it==cards_.end()||!it->second->tabReady()){
    if(error)*error=QStringLiteral("请先结束拖动、收起动画或外观预览。");
    return false;
   }
  }
  const auto before=model_->layout();
  const auto focus=GetFocus();
  bool restoreFocus=false;
  for(const auto& id:affected)if(cards_.at(id.toStdString())->hwnd()==focus)restoreFocus=true;
  bool ok=false;
  try{ok=stagePages(proposed,affected)&&commit();}catch(...){}
  if(!ok){
   bool restored=false;try{restored=stagePages(before,affected);}catch(...){}
   if(error&&error->isEmpty())*error=restored?QStringLiteral("切换失败，已恢复之前的卡片。"):
       QStringLiteral("显示失败，请重新打开 AeroNest 恢复已保存的卡片。");
   return false;
  }
  if(restoreFocus){
   for(const auto& id:affected)if(card_tabs::find(proposed,id)&&pageVisible(proposed,id)){
    SetFocus(cards_.at(id.toStdString())->hwnd());break;
   }
  }
  return true;
 }
 void updatePageControls(){
  if(search_&&search_->isVisible())updateSearch();
  if(settings_&&settings_->isVisible())settings_->setCards(settingsChoices());
  refreshStudio();
  telemetry();
 }
 bool tabAction(const Id& source,TabAction action,const QString& target={},QString* error=nullptr){
  auto fail=[&](const QString& note){if(error)*error=note;else dropNotice(note);return false;};
  const auto here=QString::fromStdString(source);
  // A background inventory scan cannot change page membership or the
  // active ID. Keep switching responsive even during a long directory scan.
  const bool available=!deletion_&&modelReady(action==TabAction::Select);
  if(!available||refreshDrop_||!cards_.count(source)||cards_.at(source)->tabHidden()||
     (editDialog_&&editDialog_->isVisible())||(appearanceDialog_&&appearanceDialog_->isVisible()))
   return fail(QStringLiteral("请先完成当前操作。"));
  if(action==TabAction::Create)return showEdit(source,CardEditDialog::Mode::Create,{},true)!=nullptr;
  captureGeometry();
  if(!pendingGeometry_.empty()||queuedReleasedGeometry())return fail(QStringLiteral("请稍候再切换标签页。"));
  const auto expected=model_->editContext();
  auto next=model_->layout();
  auto affected=card_tabs::pagesOf(next,here);
  bool changed=false;
  switch(action){
   case TabAction::TabsTop:
   case TabAction::TabsLeft:
   case TabAction::TabsRight:{
    const auto position=action==TabAction::TabsLeft?card_tabs::Position::Left:
                        action==TabAction::TabsRight?card_tabs::Position::Right:card_tabs::Position::Top;
    const auto* group=groupFor(next,here);
    if(group&&group->active==here&&group->position==position)return true;
    changed=card_tabs::setPosition(next,here,position);
    break;
   }
   case TabAction::Select:
    if(target==here)return true;
    changed=card_tabs::activate(next,here,target);break;
   case TabAction::Merge:
    affected.append(card_tabs::pagesOf(next,target));
    changed=card_tabs::join(next,here,target,initialTabPosition(next,here));break;
   case TabAction::Detach:
   case TabAction::Dissolve:
    changed=card_tabs::detach(next,here,action==TabAction::Dissolve);break;
   default:break;
  }
  if(!changed)return fail(QStringLiteral("标签组已改变，请重新选择。"));
  QString detail;
  if(!applyPages(next,affected,[&]{
    return action==TabAction::Select?model_->selectPage(here,target,expected)
                                   :model_->setGroups(next.groups,expected,&detail);
   },&detail))return fail(detail);
  updatePageControls();return true;
 }
 bool focusPage(const Id& id,QString* error=nullptr){
  const auto page=QString::fromStdString(id);
  const auto* group=groupFor(model_->layout(),page);
  if(!group||group->active==page)return true;
  const auto source=group->active.toStdString();
  return tabAction(source,TabAction::Select,page,error);
 }
 bool deletePage(const Id& key,QString* error){
  const auto id=QString::fromStdString(key);
  const auto expected=model_->editContext();
  auto next=model_->layout();const auto affected=card_tabs::pagesOf(next,id);
  const auto commit=[&]{return model_->removeEmptyCard(key,expected,error);};
  if(!card_tabs::detach(next,id))return commit();
  next.cards.removeIf([&](const auto& c){return c.id==id;});
  return applyPages(next,affected,commit,error);
 }
