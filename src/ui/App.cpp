#define NOMINMAX
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <shellapi.h>
#include <atlbase.h>
#include <uiautomation.h>
#include <QApplication>
#include <QCursor>
#include <QToolTip>
#include <QStandardPaths>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QFile>
#include <QDir>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QThread>
#include <QUuid>
#include <QImage>
#include <map>
#include <memory>
#include "DesktopItemPolicy.h"
#include "RuntimeCheck.h"
#include "Worker.hpp"

#include "NativeDropTarget.h"
static bool over(POINT p,HWND w){const HWND hit=WindowFromPoint(p);return hit==w||(hit&&IsChild(w,hit));}
#include "PositionProbeCard.h"
#include "CardEditDialog.hpp"
#include <QMessageBox>
#include "AppearanceDialog.hpp"
#include "AppearanceStore.hpp"
#include "TrayUi.hpp"
#include "ExitFeedback.hpp"
#include "SearchDialog.hpp"
#include "ItemOrdering.hpp"
#include <QStyle>
#include "MemoCardWindow.hpp"
#include "TaskEditDialog.hpp"
#include "MemoAppearanceDialog.hpp"
#include "ReminderScheduler.hpp"
#include "MemoSystemEvents.hpp"
#include "MemoStore.hpp"
#include "WeekPanel.hpp"
#include "CityDialog.hpp"
#include <QDesktopServices>
#include "studio/rail/Runtime.hpp"
#include "studio/rail/Visibility.hpp"
#include "studio/Island.hpp"
#include "studio/StudioWindow.hpp"

namespace v3ui {
struct Arguments {QString bridge,sha,config,ready,result;};
static QJsonArray point(POINT p){return {int(p.x),int(p.y)};}
static QJsonArray rect(RECT r){return {int(r.left),int(r.top),int(r.right),int(r.bottom)};}
static QRect pixelRect(RECT r){return {int(r.left),int(r.top),int(r.right-r.left),int(r.bottom-r.top)};}
// In top-left coordinate space, a nearest free point is either the preferred
// coordinate or on an obstacle/work-area edge on each axis. At most 32 cards.
static QPoint newCardOrigin(QRect work,QSize size,QPoint preferred,const std::vector<QRect>& occupied){
 const int x0=work.x(),y0=work.y(),x1=x0+work.width()-size.width(),y1=y0+work.height()-size.height();
 preferred={std::clamp(preferred.x(),x0,x1),std::clamp(preferred.y(),y0,y1)};
 std::set<int> xs{x0,preferred.x(),x1},ys{y0,preferred.y(),y1};
 for(const auto& r:occupied){
  xs.insert(std::clamp(r.left()-size.width(),x0,x1));xs.insert(std::clamp(r.right()+1,x0,x1));
  ys.insert(std::clamp(r.top()-size.height(),y0,y1));ys.insert(std::clamp(r.bottom()+1,y0,y1));
 }
 QPoint best=preferred;double bestDistance=std::numeric_limits<double>::infinity();
 for(int y:ys)for(int x:xs){
  const QRect frame(QPoint(x,y),size);
  if(std::any_of(occupied.begin(),occupied.end(),[&](const QRect& r){return frame.intersects(r);}))continue;
  const double dx=double(x)-preferred.x(),dy=double(y)-preferred.y(),distance=dx*dx+dy*dy;
  if(distance<bestDistance){bestDistance=distance;best={x,y};}
 }
 return best;
}
static bool jsonSave(const QString&file,const QJsonObject&object){if(file.isEmpty())return true;QSaveFile f(file);f.setDirectWriteFallback(false);const auto bytes=QJsonDocument(object).toJson(QJsonDocument::Indented);return f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size()&&f.commit();}
// A v1 workspace always had two fixed cards. Keep that fallback for old
// profiles with sidecar files but no saved layout, not for a new installation.
static Joint initial(bool newProfile){
 Joint s;
 native_layout::CardState grid;
 grid.id=QStringLiteral("grid-1");grid.kind=QStringLiteral("grid");grid.name=QStringLiteral("快捷方式");
 grid.anchorDip={135.,90.};grid.expandedSizeDip={285.,285.};
 s.layout.cards.push_back(grid);s.membership.rows.emplace("grid-1",std::vector<std::string>{});
 if(newProfile){
  s.layout.version=s.sourceVersion=native_layout::versionForWrite(s.layout);
 }else{
  native_layout::CardState files;
  files.id=QStringLiteral("files-1");files.kind=QStringLiteral("files");files.name=QStringLiteral("文件");
  files.anchorDip={470.,90.};files.expandedSizeDip={390.,310.};
  s.layout.cards.push_back(files);s.membership.rows.emplace("files-1",std::vector<std::string>{});
 }
 return s;
}
class App final:public QObject {
 QApplication&app_;Arguments args_;QThread thread_;Worker*worker_=nullptr;
 Inventory inventory_;Joint loaded_;std::unique_ptr<Model>model_;
 using Registry=std::map<Id,std::unique_ptr<PositionProbeCard>>;
 std::unique_ptr<productivity::TrayUi> tray_;
 productivity::ExitFeedback exitUi_;
 bool exitRetryUsed_=false,exitNeedsRetry_=false,terminalPending_=false;
 qint64 quickReceiptUntil_=0;
 std::unique_ptr<productivity::SettingsDialog> settings_;
 std::unique_ptr<productivity::SearchDialog> search_;
 std::unique_ptr<productivity::StartupPreference> startupPref_;
 QJsonObject lastSort_;
 QString locatedId_;
 Registry cards_;card_appearance::Catalog catalog_;
 std::map<Id,unsigned> pendingGeometry_;
 std::unique_ptr<CardEditDialog> editDialog_;
 struct DeleteRun {Id key;HWND hwnd;EditContext expected;size_t restored=0;std::uint64_t serial=0;};
 std::optional<DeleteRun> deletion_;
 std::unique_ptr<QMessageBox> deleteDialog_;
 QJsonArray closingCards_;
 card_appearance::SettingsMap appearances_=card_appearance::defaults();
 QString appearancePath_,appearanceLoadError_;
 std::unique_ptr<AppearanceDialog>appearanceDialog_;Id appearanceCard_;
 QTimer geometryTimer_,inventoryTimer_,telemetryTimer_,pulseTimer_,reconcileTimer_;
 QElapsedTimer clock_;qint64 lastPulse_=0,maxPulseGap_=0;
 qint64 beforeMain_=0,processInit_=0,inventoryReady_=0;
 QString sidecarBase_;int initialIconFailures_=0;
 bool dropPixelsBusy_=false;
 std::function<void(bool)> refreshDrop_;
 std::set<std::string> pendingDropPixels_;
 QJsonArray operations_;QString status_=QStringLiteral("connecting"),error_;
 bool allowDestroy_=false,closeRequested_=false,restoring_=false,restoreVerified_=false,stopping_=false,hydrating_=false,refreshing_=false;
 std::shared_ptr<std::atomic_bool> resyncCancel_;
 bool desktopPaused_=false,wakeQueued_=false,endDeferred_=false,retryWaiting_=false;
 QJsonObject timingReport_;
 QJsonArray syncEvents_;
 int recoveries_=0;
 qint64 recoveryWindow_=0;
 bool operationFailed_=false,reconcileBusy_=false,reconciled_=false;
 quint64 operationCount_=0;
 qint64 geometryCloseDeadline_=0;
 qint64 restoreBusyDeadline_=0,actionBusyDeadline_=0;quint64 actionBusySerial_=0;
 std::vector<std::string>hydrate_;QJsonObject startup_;
 qint64 uiSetupMs_=0,tabMetricsMs_=0;
 QJsonArray editTrace_;
 void traceEdit(QString step){if(editTrace_.size()>=24)editTrace_.removeFirst();auto h=editDialog_?reinterpret_cast<HWND>(editDialog_->winId()):nullptr;RECT r{};if(h)GetWindowRect(h,&r);editTrace_.append(QJsonObject{{"step",step},{"ms",clock_.elapsed()},{"mutable",mutableNow()},{"visible",editDialog_&&editDialog_->isVisible()},{"panel",QString::number(quintptr(h))},{"bounds",rect(r)}});}
 #include "MemoApp.inc"
 #include "WidgetApp.inc"
 #include "TabApp.inc"
 #include "StudioApp.inc"
 template<class F>void work(F f){QMetaObject::invokeMethod(worker_,std::move(f),Qt::QueuedConnection);}
 template<class F>void gui(F f){QMetaObject::invokeMethod(this,std::move(f),Qt::QueuedConnection);}
 static std::set<std::string>ids(const Inventory&i){std::set<std::string>s;for(auto&v:i.entries)s.insert(v.first);return s;}
 const Entry* entry(const QString&reference)const{auto id=desktop_item_policy::referenceKey(reference).toUtf8().toStdString();auto it=inventory_.entries.find(id);return it==inventory_.entries.end()?nullptr:&it->second;}
 std::string id(const QString&reference)const{return desktop_item_policy::referenceKey(reference).toUtf8().toStdString();}
 void event(const QString&kind,const Result&r,const QString&item={}){
  ++operationCount_;
  if(args_.ready.isEmpty()&&args_.result.isEmpty())return;
  if(operations_.size()>=256)operations_.removeFirst();
  operations_.append(QJsonObject{{"kind",kind},{"item",item},{"complete",r.receipt.complete},{"success",r.receipt.success},{"othersUnchanged",r.receipt.othersUnchanged},{"targetHidden",r.receipt.targetHidden},{"token",QString::number(r.receipt.token)},{"hresult",QString::number(quint32(r.receipt.hr),16)},{"nativeRequested",point(r.receipt.nativeRequested)},{"nativeAccepted",point(r.receipt.nativeAccepted)},{"actual",point(r.receipt.actual)},{"ms",r.milliseconds},{"error",r.error},{"externalRefreshes",r.externalRefreshes},{"refreshes",r.refreshes},{"commands",r.commands}});telemetry();
 }
 const native_layout::CardState* record(const Id& key)const{
  if(model_)for(const auto& c:model_->layout().cards)if(c.id.toStdString()==key)return &c;return nullptr;
 }
 void captureGeometry(){
  if(!model_)return;
  for(auto it=pendingGeometry_.begin();it!=pendingGeometry_.end();){
   const auto pos=cards_.find(it->first);const auto* c=record(it->first);
   if(!c||pos==cards_.end()){it=pendingGeometry_.erase(it);continue;}
   if(!pos->second->readyToPersist()){++it;continue;}
   if(pos->second->isDock()){
    recordShelf(c->id,*pos->second,it->second);it=pendingGeometry_.erase(it);continue;
   }
   auto updated=frameFor(model_->layout(),*c);auto g=pos->second->persistentState();auto fields=it->second;
   if(fields&PositionProbeCard::Anchor)updated.anchorDip=g.anchorDip;
   if(fields&PositionProbeCard::Size)updated.expandedSizeDip=g.expandedSizeDip;
   if(fields&PositionProbeCard::Fold)updated.collapsed=g.collapsed;
   if(fields&PositionProbeCard::Scroll)updated.scrollOffset=g.scrollOffset;
   model_->userGeometry(it->first,updated);it=pendingGeometry_.erase(it);
  }
 }
 bool queuedReleasedGeometry()const{
  return std::any_of(cards_.begin(),cards_.end(),[](const auto& entry){return entry.second->hasReleasedGeometry();});
 }
 bool settleBeforeDialog(){
  // Settle only real released gestures. Never pump the GUI queue, capture
  // transient preview geometry, or require other unrelated cards to be ready.
  bool settled=true;
  for(const auto& entry:cards_){
   auto& card=*entry.second;const bool drained=card.settleReleasedGeometry();
   if(!card.retryReleasedNativeFrame()||(!drained&&!card.readyToPersist()))settled=false;
  }
  captureGeometry();
  if(!mutableNow())return false;
  QString detail;
  if(settled&&pendingGeometry_.empty()&&model_->persistGeometry(&detail))return true;
  const auto reason=!settled?QStringLiteral("卡片窗口还未能显示确认的位置，请稍后重试。"):
    !pendingGeometry_.empty()?QStringLiteral("卡片位置仍在变化，请结束拖动或等待动画完成后重试。"):
    QStringLiteral("卡片位置未能写入配置文件，请检查配置目录是否可写后重试。");
  auto* msg=new QMessageBox(QMessageBox::Warning,QStringLiteral("卡片位置尚未保存"),reason,QMessageBox::Ok);
  if(!detail.isEmpty())msg->setDetailedText(detail);
  msg->setAttribute(Qt::WA_DeleteOnClose);msg->show();return false;
 }
 bool modelReady(bool duringRefresh=false)const{return !desktopPaused_&&!resyncCancel_&&model_&&model_->canMutate()&&!hydrating_&&(duringRefresh||!refreshing_)&&!closeRequested_&&!restoring_&&!stopping_;}
 bool mutableNow()const{return !deletion_&&modelReady();}
 bool editReady(EditContext context){
  captureGeometry();return mutableNow()&&pendingGeometry_.empty()&&model_->editAllowed(context);
 }
 bool productivityReady()const{return mutableNow();}
 QVector<productivity::CardChoice> choices()const{
  QVector<productivity::CardChoice> out;
  for(const auto& c:model_->layout().cards){
   const bool rail=shelfFor(model_->layout(),c.id).enabled;
   const QString type=c.kind==u"grid"?(rail?QStringLiteral("侧边栏"):QStringLiteral("快捷方式"))
                                    :(rail?QStringLiteral("文件侧边栏"):QStringLiteral("文件"));
   out.push_back({c.id,QStringLiteral("%1 · %2 #%3").arg(c.name.isEmpty()?QStringLiteral("未命名"):c.name,type,QString::number(out.size()+1))});
  }return out;
 }
 void updateSearch(){
  if(!search_||!model_)return;
  QVector<productivity::SearchEntry> out;
  for(const auto& c:choices())for(const auto& key:model_->state().rows.at(c.id.toStdString())){
   const auto it=inventory_.entries.find(key);const auto q=QString::fromStdString(key);
   const bool present=it!=inventory_.entries.end();
   const QString name=present&&!it->second.title.isEmpty()?it->second.title:QFileInfo(present?it->second.reference:q.mid(q.indexOf(':')+1)).fileName();
   out.push_back({c.id,q,name,c.label,present&&!it->second.icon.isNull()?QIcon(QPixmap::fromImage(it->second.icon)):QIcon{}});
  }search_->setEntries(std::move(out));
 }
 bool searchAction(QString key,bool locate,QString* error){
  auto fail=[&](QString message){if(error)*error=message;return false;};
  if(!productivityReady())return fail(QStringLiteral("卡片正在处理其他操作，请稍后重试。"));
  const auto id=key.toStdString();const auto owner=model_->owner(id);const auto e=inventory_.entries.find(id);
  if(!owner||!cards_.count(*owner)||e==inventory_.entries.end()||!e->second.available||e->second.reference.isEmpty())
   return fail(QStringLiteral("项目已移出卡片或暂不可用。"));
  if(!locate){
   const auto status=async_shell::request(QDir::toNativeSeparators(e->second.reference).toStdWString());
   return status==async_shell::RequestStatus::Queued||status==async_shell::RequestStatus::Duplicate||fail(QStringLiteral("未能提交打开请求，请稍后重试。"));
  }
  if(appearanceDialog_)appearanceDialog_->close();if(editDialog_)editDialog_->close();
  if(!focusPage(*owner,error))return false;
  if(!cards_.at(*owner)->locateReference(e->second.reference))return fail(QStringLiteral("请在卡片操作结束后重试。"));
  locatedId_=key;telemetry();return true;
 }
 void showSearch(){
  if(!productivityReady())return;
  if(!search_)search_=std::make_unique<productivity::SearchDialog>(
   [this](QString id,QString* e){return searchAction(id,false,e);},[this](QString id,QString* e){return searchAction(id,true,e);});
  updateSearch();search_->show();search_->raise();search_->activateWindow();telemetry();
 }
 void sortCard(const Id& key,bool byType){
  if(!productivityReady()||!cards_.count(key)||!cards_.at(key)->readyForDeletion())return;
  captureGeometry();const auto ctx=model_->editContext();QVector<productivity::SortEntry> entries;
  for(const auto& id:model_->state().rows.at(key)){
   const auto q=QString::fromStdString(id);const auto it=inventory_.entries.find(id);const bool present=it!=inventory_.entries.end();
   const QFileInfo ref(present?it->second.reference:q.mid(q.indexOf(':')+1));
   entries.push_back({q,present&&!it->second.title.isEmpty()?it->second.title:ref.fileName(),ref.suffix(),present&&it->second.isDirectory});
  }
  const auto ordered=productivity::orderedItems(entries,byType?productivity::SortKey::Type:productivity::SortKey::Name);
  std::vector<std::string> ids;ids.reserve(ordered.size());for(const auto& q:ordered)ids.push_back(q.toStdString());
  const auto result=model_->orderOnce(key,ids,ctx);
  lastSort_={{"cardId",QString::fromStdString(key)},{"key",byType?"type":"name"},{"result",result==cm::Changed?"changed":result==cm::NoChange?"unchanged":"failed"}};
  if(result==cm::Changed){render();return;}
  if(result!=cm::NoChange){
   auto* box=new QMessageBox(QMessageBox::Warning,QStringLiteral("卡片排序"),QStringLiteral("排序未保存，原顺序已保留。"),QMessageBox::Ok);
   box->setAttribute(Qt::WA_DeleteOnClose);box->show();
  }telemetry();
 }
 void foldAll(bool collapsed){
  if(island_&&collapsed)island_->setExpanded(false);
  if(weekPanel_&&weekPanel_->isVisible())weekPanel_->setCollapsed(collapsed);
  if(memoReady())for(auto&[id,w]:memoCards_)w->setCollapsed(collapsed);
  if(!productivityReady()||!deleteWindowsReady())return;
  for(auto& [key,card]:cards_)if(!card->tabHidden())card->setCollapsed(collapsed);
 }
 productivity::LaunchSpec launchSpec()const{
  auto abs=[](QString p){return QDir::toNativeSeparators(QFileInfo(p).absoluteFilePath());};
  // All quoted values are verified file paths or a digest: no embedded double
  // quote or terminal backslash is legal in any of these Windows file names.
  const auto dir=QCoreApplication::applicationDirPath();auto icon=QDir(dir).filePath("app.ico");
  return {abs(QCoreApplication::applicationFilePath()),QStringLiteral("--bridge \"%1\" --bridge-sha \"%2\" --config \"%3\"").arg(abs(args_.bridge),args_.sha,abs(args_.config)),
   abs(dir),abs(QFileInfo::exists(icon)?icon:QCoreApplication::applicationFilePath())};
 }
 void showClassicSettings(){
  if(!productivityReady()&&!memoReady())return;
  if(!settings_||!settings_->isVisible()){
   if(!startupPref_)startupPref_=std::make_unique<productivity::StartupPreference>(launchSpec());
   settings_=std::make_unique<productivity::SettingsDialog>(startupPref_->status(),settingsChoices(),[this](bool enable,QString* error){
    if(!productivityReady()){if(error)*error=QStringLiteral("卡片正在处理其他操作。");return false;}
    return startupPref_->setEnabled(enable,error);},[this](QString key){showAppearanceById(key);});
   settings_->setAppearanceAllowed([this](QString id){return memoCard(id)?memoReady():productivityReady();});
  }settings_->show();settings_->raise();settings_->activateWindow();telemetry();
 }
 void setupTray(){
  if(tray_)return;
  QIcon icon(QDir(QCoreApplication::applicationDirPath()).filePath("app.ico"));
  if(icon.isNull())icon=app_.style()->standardIcon(QStyle::SP_DesktopIcon);
  productivity::TrayUi::Handlers handlers;
  handlers.createCard=[this](QString kind){if(!productivityReady())return;for(const auto& c:model_->layout().cards){
   const auto key=c.id.toStdString();const auto it=cards_.find(key);
   if(it!=cards_.end()&&IsWindowVisible(it->second->hwnd())&&it->second->readyForDeletion()){showEdit(key,CardEditDialog::Mode::Create,kind);break;}
  }};
  handlers.search=[this]{showSearch();};handlers.settings=[this]{showSettings();};
  handlers.setAllCollapsed=[this](bool collapsed){foldAll(collapsed);};handlers.quit=[this]{requestClose();};
  handlers.createMemo=[this]{showMemoCreate();};
  tray_=std::make_unique<productivity::TrayUi>(icon,std::move(handlers));tray_->show();
  tray_->setReminderClickHandler([this]{locateMemoNotice();});
  startWidgets();
  if(memo_&&memo_->ready()&&!memoClosing_){memo_->setNotificationsPaused(false);memoScheduler_->start();}
  startup_["trayReadyMs"]=processInit_+clock_.elapsed();
 }
 QJsonObject productivityDiagnostics()const{
  auto* icon=tray_?tray_->findChild<QSystemTrayIcon*>():nullptr;const auto r=icon?icon->geometry():QRect();
  return {{"tray",QJsonObject{{"requestedVisible",bool(tray_)},{"available",QSystemTrayIcon::isSystemTrayAvailable()},{"visible",tray_&&tray_->visible()},{"geometry",QJsonArray{r.x(),r.y(),r.width(),r.height()}}}},
   {"searchVisible",search_&&search_->isVisible()},{"settingsVisible",(settings_&&settings_->isVisible())||(studioWindow_&&studioWindow_->isVisible())},{"sort",lastSort_},{"locatedItemId",locatedId_}};
 }
 void render(){
  if(!model_||hydrating_)return;
  // A non-null placeholder also prevents imageFor() from doing synchronous
  // Shell I/O on the GUI thread during a cold start.
  static const QImage emptyGlyph=[] {
   QImage image(64,64,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::transparent);
   QPainter paint(&image);paint.setRenderHint(QPainter::Antialiasing);
   paint.setBrush(QColor(230,241,249,145));paint.setPen(QPen(QColor(93,124,146,150),2));
   paint.drawRoundedRect(QRectF(10,6,44,52),8,8);
   paint.drawLine(20,24,44,24);paint.drawLine(20,34,39,34);paint.end();return image;
  }();
  for(auto& [i,card]:cards_){card->beginPresentationUpdate();if(const auto* state=record(i))card->setPinned(frameFor(model_->layout(),*state).pinned);QStringList rows;for(const auto&key:model_->state().rows.at(i)){
    auto e=inventory_.entries.find(key);QString reference,title;QImage icon;
    if(e!=inventory_.entries.end()){reference=e->second.reference;title=e->second.title;icon=e->second.icon;}
    else{const QString k=QString::fromStdString(key);reference=k.mid(k.startsWith(u"file:")?5:6);title=QFileInfo(reference).fileName()+QStringLiteral("（暂不可用）");}
    if(icon.isNull())icon=emptyGlyph;
    card->setItemDetails(reference,title,icon);rows.push_back(reference);
   }card->setRows(rows);card->endPresentationUpdate();}
  if(search_&&search_->isVisible())updateSearch();telemetry();
 }
 bool canEnter(const QString&reference,const Id& card)const{
  const auto*e=entry(reference);if(!mutableNow()||!e||!cards_.count(card)||cards_.at(card)->tabHidden()||model_->owner(id(reference))==card)return false;
  // Both cards retain their intended display, but neither rejects common/public
  // desktop shortcuts. The canonical ID is always the source reference itself.
  return e->visible||model_->owner(id(reference)).has_value();
 }
 void dropNotice(const QString& message){
  if(!closeRequested_&&tray_)QToolTip::showText(QCursor::pos(),message);
 }
 std::set<std::string> desktopRoots_;
 void cacheDesktopRoots(){
  // One of the personal/public desktops may previously have been empty.
  for(const auto* folder:{&FOLDERID_Desktop,&FOLDERID_PublicDesktop}){
   CComHeapPtr<wchar_t> path;
   if(SUCCEEDED(SHGetKnownFolderPath(*folder,KF_FLAG_DONT_VERIFY,nullptr,&path))&&path){
    auto root=id(QString::fromWCharArray(path));
    if(!root.empty()&&root.back()!='/')root+='/';
    desktopRoots_.insert(std::move(root));
   }
  }
 }
 bool possibleNewDesktopItem(const std::string& key)const{
  // Do not touch the filesystem or Shell in drag callbacks. A sibling of a
  // known desktop item may have been created since the last inventory pass.
  const auto slash=key.rfind('/');
  if(key.compare(0,5,"file:")!=0||slash==std::string::npos||slash+1==key.size())return false;
  const auto parent=key.substr(0,slash+1);
  if(desktopRoots_.count(parent))return true;
  const auto sibling=inventory_.entries.lower_bound(parent);
  if(sibling!=inventory_.entries.end()&&sibling->first.compare(0,parent.size(),parent)==0)return true;
  const auto first=inventory_.entries.lower_bound("file:");
  return first==inventory_.entries.end()||first->first.compare(0,5,"file:")!=0;
 }
 bool batchDrop(const QStringList& paths,const Id& card,bool commit,bool allowRefresh=true){
  if(deletion_||refreshDrop_||!modelReady(allowRefresh)||!cards_.count(card)||cards_.at(card)->tabHidden()||
     paths.isEmpty())return false;
  bool needRefresh=refreshing_;
  std::set<std::string> seen;std::vector<std::string> keys;keys.reserve(paths.size());
  for(const auto& path:paths){
   const auto key=id(path);
   // Keep Explorer order and the existing owner of any duplicate reference.
   if(!seen.insert(key).second||model_->owner(key))continue;
   const auto e=inventory_.entries.find(key);
   if(e==inventory_.entries.end()){
    // System icons toggled since the last inventory need the same one-off
    // recheck as new files. Never accept a reference absent at revalidation.
    if(!allowRefresh||(!possibleNewDesktopItem(key)&&!path.startsWith(u"::{")))return false;
    needRefresh=true;
   }else if(!e->second.visible)return false;
   keys.push_back(key);
  }
  if(keys.empty())return false;
  if(!commit)return true;
  if(needRefresh){
   // Join a periodic refresh, or request one now rather than waiting six
   // seconds. Revalidate the whole group exactly once against the new view.
   refreshDrop_=[this,paths,card](bool valid){
    if(!valid||!batchDrop(paths,card,true,false))
     dropNotice(QStringLiteral("部分项目已不在桌面，本批未添加。"));
   };
   if(!refreshing_)refreshInventory();
   return true;
  }
  captureGeometry();QString error;
  auto action=model_->beginBatchEnter(std::move(keys),card,&error);
  if(!action){
   if(!error.isEmpty())QTimer::singleShot(0,this,[this,error]{dropNotice(error);});
   return false;
  }
  status_=QStringLiteral("pending-batch");
  // Leave the OLE callback before asking the worker to update the desktop.
  QTimer::singleShot(0,this,[this,a=std::move(*action)]{dispatch(a);});return true;
 }
 bool enter(const QString&reference,const Id& card){
  if(!canEnter(reference,card))return false;captureGeometry();QString error;
  auto action=model_->beginEnter(id(reference),card,&error);
  if(!action){
   if(!error.isEmpty()){
    auto* msg=new QMessageBox(QMessageBox::Information,QStringLiteral("添加项目"),error,QMessageBox::Ok);
    msg->setAttribute(Qt::WA_DeleteOnClose);msg->show();
   }
   return false;
  }
  status_=QStringLiteral("pending-enter");
  // Crucial: return to Explorer's OLE Drop before issuing any native RPC.
  QTimer::singleShot(0,this,[this,a=*action]{dispatch(a);});return true;
 }
 bool desktopDestination(HWND list,HWND hit,POINT& point)const{
  RECT bounds{};
  if(!hit||!IsWindow(list)||!ScreenToClient(list,&point)||!GetClientRect(list,&bounds)||!PtInRect(&bounds,point)||
     !(hit==list||hit==GetParent(list)||hit==GetAncestor(list,GA_ROOT)))return false;
  point.x-=LONG(inventory_.iconSize/2);point.y-=LONG(inventory_.iconSize/2);return true;
 }
 PositionProbeCard::DropCommit bindGroupDrop(const QStringList& refs,const Id& source,POINT screen,HWND hit){
  if(!hit||deletion_||refreshDrop_||!modelReady(true)||!cards_.count(source)||
     cards_.at(source)->tabHidden()||refs.size()<2)return {};
  const auto view=inventory_.identity;const auto list=reinterpret_cast<HWND>(view.window);
  const auto sourceWindow=cards_.at(source)->hwnd();const auto revision=model_->state().revision;
  // Resolve the actual hit once, before releasing mouse capture. A drop
  // on a card must never fall through to placement on the desktop underneath.
  Id dest;HWND targetWindow=nullptr;
  for(const auto& [cardId,card]:cards_){
   const auto hwnd=card->hwnd();
   if(hit!=hwnd&&!IsChild(hwnd,hit))continue;
   if(cardId==source||card->tabHidden()||!IsWindowVisible(hwnd))return {};
   dest=cardId;targetWindow=hwnd;break;
  }
  POINT native=screen;
  if(!targetWindow&&!desktopDestination(list,hit,native))return {};
  std::vector<std::string> keys;keys.reserve(refs.size());
  for(const auto& ref:refs)keys.push_back(id(ref));
  auto commit=[this,source,sourceWindow,dest,targetWindow,view,list,hit,revision,native,keys=std::move(keys)]{
   if(!mutableNow()||!cards_.count(source)||cards_.at(source)->hwnd()!=sourceWindow||
      cards_.at(source)->tabHidden()||!IsWindowVisible(sourceWindow)||!IsWindow(list)||!IsWindow(hit)||
      !identityEqual(view,inventory_.identity)||model_->state().revision!=revision)return false;
   if(targetWindow){
    const auto target=cards_.find(dest);
    if(target==cards_.end()||target->second->hwnd()!=targetWindow||target->second->tabHidden()||
       !IsWindowVisible(targetWindow)||(hit!=targetWindow&&!IsChild(targetWindow,hit)))return false;
   }else if(hit!=list&&hit!=GetParent(list)&&hit!=GetAncestor(list,GA_ROOT))return false;
   for(const auto& key:keys){
    const auto e=inventory_.entries.find(key);
    if(e==inventory_.entries.end()||e->second.visible||!e->second.available||model_->owner(key)!=source){
     dropNotice(QStringLiteral("部分项目已不可用，所选项目仍保留在卡片中。"));return false;
    }
   }
   captureGeometry();
   if(targetWindow){
    QString error;
    if(!model_->transferSelection(source,dest,keys,model_->editContext(),&error)){
     dropNotice(error.isEmpty()?QStringLiteral("未能移动，所选项目仍在原卡片中。"):error);
     return false;
    }
    render();return true;
   }
   auto action=model_->beginBatchLeave(keys,source,{native.x,native.y});
   if(!action){dropNotice(QStringLiteral("本次无法保存全部位置，项目仍保留在卡片中。"));return false;}
   status_=QStringLiteral("pending-group-leave");
   QTimer::singleShot(0,this,[this,a=std::move(*action)]{dispatch(a);});
   return true;
  };
  return [this,commit=std::move(commit)]{
   if(refreshDrop_)return false;
   if(!refreshing_)return commit();
   // A six-second inventory poll may cross the mouse-up. Recheck the same
   // owner, membership revision, source window and destination after it ends.
   refreshDrop_=[this,commit](bool valid){
    if(valid)commit();else dropNotice(QStringLiteral("桌面正在刷新，所选项目未移出。"));
   };
   return true;
  };
 }
 PositionProbeCard::DropCommit bindPointerDrop(const QString& ref,const Id& source,POINT screen,HWND hit,int selfRow){
  if(!mutableNow()||!hit||!cards_.count(source))return {};
  const auto item=id(ref);const auto expected=model_->editContext();
  const auto sourceHwnd=cards_.at(source)->hwnd();
  if(model_->owner(item)!=source)return {};
  const auto sourceValid=[this,expected,source,sourceHwnd,item]{
   const auto it=cards_.find(source);return mutableNow()&&model_->editAllowed(expected)&&it!=cards_.end()&&
    it->second->hwnd()==sourceHwnd&&IsWindow(sourceHwnd)&&model_->owner(item)==source;
  };
  for(const auto& [key,card]:cards_){
   const auto hwnd=card->hwnd();if(hit!=hwnd&&!IsChild(hwnd,hit))continue;
   return [this,ref,source,key,hwnd,hit,item,selfRow,sourceValid]{
    const auto target=cards_.find(key);
    if(!sourceValid()||target==cards_.end()||target->second->hwnd()!=hwnd||!IsWindow(hwnd)||
       !IsWindowVisible(hwnd)||(hit!=hwnd&&!IsChild(hwnd,hit)))return false;
    if(key!=source)return enter(ref,key);
    if(selfRow<0)return false;
    captureGeometry();const bool changed=model_->reorder(source,item,selfRow);
    if(changed)render();return changed;
   };
  }
  const auto view=inventory_.identity;const auto list=reinterpret_cast<HWND>(view.window);
  POINT native=screen;if(!desktopDestination(list,hit,native))return {};
  return [this,source,item,native,view,list,hit,sourceValid]{
   if(!sourceValid()||!identityEqual(inventory_.identity,view)||!IsWindow(list)||!IsWindow(hit)||
      !(hit==list||hit==GetParent(list)||hit==GetAncestor(list,GA_ROOT)))return false;
   captureGeometry();auto action=model_->beginLeave(item,source,{native.x,native.y});if(!action)return false;
   status_=QStringLiteral("pending-leave");QTimer::singleShot(0,this,[this,a=*action]{dispatch(a);});return true;
  };
 }
 bool removeAtOriginal(const QString&reference,const Id& source){
  const auto*e=entry(reference);if(!mutableNow()||!e)return false;
  captureGeometry();auto action=model_->beginLeave(id(reference),source,{e->position.x,e->position.y});if(!action)return false;
  status_=QStringLiteral("pending-menu-remove");QTimer::singleShot(0,this,[this,a=*action]{dispatch(a);});return false;
 }
 void dispatch(Action action){
  if(action.kind==ActionKind::LocalMove){const auto done=model_->local(action.serial);status_=done==Completion::Committed?QStringLiteral("ready"):QStringLiteral("kept-original");render();idle();return;}
  if((action.kind==ActionKind::Enter||action.kind==ActionKind::Leave)&&actionBusySerial_!=action.serial){actionBusySerial_=action.serial;actionBusyDeadline_=clock_.elapsed()+5000;}
  work([this,action]{worker_->act(action,[this,action](Result r){gui([this,action,r=std::move(r)]()mutable{
    event(action.kind==ActionKind::Enter?(action.batch.empty()?QStringLiteral("hide"):QStringLiteral("hide-batch")):action.kind==ActionKind::Leave?(action.batch.empty()?QStringLiteral("reveal-place"):QStringLiteral("reveal-batch")):QStringLiteral("rollback"),r,QString::fromStdString(action.id));
    if((action.kind==ActionKind::Enter||action.kind==ActionKind::Leave)&&identityEqual(inventory_.identity,r.identity)&&r.receipt.complete&&!r.receipt.success&&r.receipt.hr==E_PENDING&&clock_.elapsed()<actionBusyDeadline_){
     // This exact request has an ACK and performed no mutation. Keep the same
     // Model ticket and action serial; do not remove a row or re-enter OLE.
     status_=QStringLiteral("pending-native-busy");telemetry();QTimer::singleShot(100,this,[this,action]{dispatch(action);});return;
    }
    actionBusySerial_=0;
    if(!r.entry.reference.isEmpty())inventory_.entries[action.id]=r.entry;
    const auto done=model_->finish(r.identity,action.serial,r.receipt);
    if(done==Completion::NeedRollback){auto undo=model_->rollbackAction();if(undo)dispatch(*undo);return;}
    if(done==Completion::Committed){
     if(!action.batch.empty()){
      const bool leaving=action.kind==ActionKind::Leave;
      work([this,keys=action.batch,serial=action.serial,points=leaving?r.receipt.placements:std::vector<native_v3::PlacedPoint>{}]{
       worker_->publishBatch(keys,points,serial);
      });
      for(std::size_t i=0;i<action.batch.size();++i){
       const auto& key=action.batch[i];auto& e=inventory_.entries.at(key);e.visible=leaving;e.held=!leaving;
       if(leaving){
        e.position=r.receipt.placements.at(i).actual;
        inventory_.visible.insert(key);pendingDropPixels_.erase(key);
       }else{
        inventory_.visible.erase(key);
        beginDropIcon(e,key,action.serial);
        if(e.icon.isNull())pendingDropPixels_.insert(key);
       }
      }
     }else{
      const bool leaving=action.kind==ActionKind::Leave;
      work([this,key=action.id,leaving,point=r.receipt.actual]{worker_->publishOne(key,leaving,point);});
      auto e=inventory_.entries.find(action.id);
      if(e!=inventory_.entries.end()){
       e->second.visible=leaving;e->second.held=!leaving;
       if(e->second.visible){
        e->second.position=r.receipt.actual;inventory_.visible.insert(action.id);
        pendingDropPixels_.erase(action.id);
       }else{
        inventory_.visible.erase(action.id);
        if(startup_icons::isShortcut(action.id)&&e->second.icon.isNull())pendingDropPixels_.insert(action.id);
       }
      }
     }
     if(action.kind==ActionKind::Enter&&!dropPixelsBusy_&&!pendingDropPixels_.empty())fetchDropIcons(true);
     status_=QStringLiteral("ready");
    }
    else if(done==Completion::Blocked){status_=QStringLiteral("uncertain-native-state");error_=QStringLiteral("Native acknowledgement is uncertain; membership is retained and further mutations are stopped");operationFailed_=true;reconcileTimer_.start();}
    else{
     status_=QStringLiteral("kept-original");
     if(!action.batch.empty())dropNotice(action.kind==ActionKind::Rollback?
       QStringLiteral("布局保存失败，本批项目已恢复。"):action.kind==ActionKind::Leave?
       QStringLiteral("所选项目未移出，请检查桌面空位和自动排列设置。"):
       QStringLiteral("未添加这批项目。请刷新桌面后重试。"));
    }
    render();
    if(deletion_&&deletion_->serial==action.serial){
     deletion_->serial=0;
     if(closeRequested_)deletion_.reset();
     else if(done!=Completion::Committed)stopDeletion(QStringLiteral("这一项尚未确认恢复。"));
     else {++deletion_->restored;gui([this]{advanceDeletion();});}
    }
    idle();
   });});});
 }
 bool deleteWindowsReady()const{
  return std::all_of(cards_.begin(),cards_.end(),[](const auto& c){return c.second->readyForDeletion();});
 }
 bool hasOtherLiveCard(const Id& key)const{
  return std::any_of(cards_.begin(),cards_.end(),[&](const auto& c){
   return c.first!=key&&IsWindow(c.second->hwnd())&&(IsWindowVisible(c.second->hwnd())||c.second->tabHidden());
  });
 }
 void deleteNotice(QString message){
  auto* box=new QMessageBox(QMessageBox::Information,QStringLiteral("删除卡片"),message,QMessageBox::Ok);
  box->setTextFormat(Qt::PlainText);box->setAttribute(Qt::WA_DeleteOnClose);box->show();
 }
 void stopDeletion(const QString& reason){
  const auto& run=*deletion_;const auto row=model_->state().rows.find(run.key);
  const auto remaining=row==model_->state().rows.end()?0:row->second.size();
  const auto message=QStringLiteral("已恢复 %1 项，剩余 %2 项。卡片已保留。%3").arg(run.restored).arg(remaining).arg(reason);
  deletion_.reset();if(!closeRequested_)deleteNotice(message);
 }
 void advanceDeletion(){
  if(!deletion_||deletion_->serial)return;
  if(closeRequested_){deletion_.reset();idle();return;}
  auto& run=*deletion_;auto card=cards_.find(run.key);
  captureGeometry();
  if(!modelReady()||card==cards_.end()||card->second->hwnd()!=run.hwnd||!hasOtherLiveCard(run.key)||
     !deleteWindowsReady()||!pendingGeometry_.empty()||queuedReleasedGeometry()){
   stopDeletion(QStringLiteral("请结束当前操作后重试。"));return;
  }
  const auto& items=model_->state().rows.at(run.key);
  if(!items.empty()){
   const auto e=inventory_.entries.find(items.front());
   if(e!=inventory_.entries.end()){
    const auto pos=e->second.position;
    if(auto a=model_->beginLeave(e->first,run.key,{pos.x,pos.y})){
     run.serial=a->serial;status_=QStringLiteral("deleting-restore-item");dispatch(*a);return;
    }
   }
   stopDeletion(QStringLiteral("桌面项目暂不可用，请刷新后重试。"));return;
  }
  const auto key=run.key;const auto qkey=QString::fromStdString(key);QString detail;
  if(!deletePage(key,&detail)){
   stopDeletion(QStringLiteral("空卡片未能保存，请重试。")+detail);return;
  }
  // Stop exposing this card before destroying its HWND / revoking its OLE target.
  auto retired=cards_.extract(card);pendingGeometry_.erase(key);
  catalog_.remove(qkey);appearances_.remove(qkey);forgetShelf(qkey);
  retired.mapped().reset();deletion_.reset();status_=QStringLiteral("ready");render();idle();
 }
 void showDelete(const Id& key){
  if(!mutableNow()||!cards_.count(key))return;
  if(appearanceDialog_){appearanceDialog_->close();appearanceDialog_.reset();}
  if(editDialog_){editDialog_->close();editDialog_.reset();}
  if(!hasOtherLiveCard(key)){deleteNotice(QStringLiteral("请至少保留一张可用卡片，以便新建卡片。"));return;}
  if(!settleBeforeDialog())return;
  if(!deleteWindowsReady()){deleteNotice(QStringLiteral("请结束当前操作后重试。"));return;}
  const auto hwnd=cards_.at(key)->hwnd();const auto name=record(key)->name;
  const auto count=model_->state().rows.at(key).size();
  const bool grouped=groupFor(model_->layout(),QString::fromStdString(key))!=nullptr;
  const auto prompt=grouped?QStringLiteral("只删除当前页「%1」？将恢复 %2 项到桌面，其他标签页和原文件保留。"):
                            QStringLiteral("删除卡片「%1」？将恢复 %2 项到原生桌面，不移动或删除原文件。");
  deleteDialog_=std::make_unique<QMessageBox>(QMessageBox::Question,grouped?QStringLiteral("删除当前页"):QStringLiteral("删除卡片"),
   prompt.arg(name,QString::number(count)),
   QMessageBox::Yes|QMessageBox::Cancel);
  auto* box=deleteDialog_.get();box->setOption(QMessageBox::Option::DontUseNativeDialog);box->setTextFormat(Qt::PlainText);box->setDefaultButton(QMessageBox::Cancel);
  box->setEscapeButton(QMessageBox::Cancel);box->setWindowModality(Qt::ApplicationModal);
  box->button(QMessageBox::Yes)->setText(grouped?QStringLiteral("删除当前页"):QStringLiteral("删除卡片"));box->button(QMessageBox::Cancel)->setText(QStringLiteral("取消"));
  deletion_=DeleteRun{key,hwnd,model_->editContext()};
  connect(box,&QDialog::finished,this,[this,box](int result){
   // Release the dialog and possibly the card only on the App queue, never
   // from the modal button, native WndProc, or card-owned sample callback.
   gui([this,box,result]{
    if(deleteDialog_.get()!=box)return;
    deleteDialog_.reset();if(!deletion_)return;
    if(result!=QMessageBox::Yes||closeRequested_){deletion_.reset();idle();return;}
    captureGeometry();
    if(!model_->editAllowed(deletion_->expected)){stopDeletion(QStringLiteral("卡片状态已改变，请重试。"));return;}
    advanceDeletion();
   });
  });
  box->show();
  const auto panel=reinterpret_cast<HWND>(box->winId());SetWindowLongPtrW(panel,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(hwnd));
  if(GetWindow(panel,GW_OWNER)!=hwnd){box->reject();return;}
  box->raise();box->activateWindow();
 }
 std::unique_ptr<PositionProbeCard> prepareCard(const native_layout::CardState& state,const card_appearance::Settings& settings){
  const auto key=state.id.toStdString();PositionProbeCard::Options o;
  o.grid=state.kind==u"grid";o.restoreStartup=true;o.deferShow=true;o.title=state.name;
  o.subtitle=QStringLiteral("原生桌面 · 拖入整理，拖出自由摆放");o.emptyHint=o.grid?QStringLiteral("拖入桌面快捷方式"):QStringLiteral("拖入文档或文件夹");
  o.canAddBatch=[this,key](const QStringList& paths){return batchDrop(paths,key,false);};
  o.addBatch=[this,key](const QStringList& paths){return batchDrop(paths,key,true);};
  auto card=std::make_unique<PositionProbeCard>(reinterpret_cast<HWND>(inventory_.identity.window),
   [this,key](const QString&p){return canEnter(p,key);},[this,key](const QString&p){return enter(p,key);},
   [this,key](const QString&p){return removeAtOriginal(p,key);},[]{},o);
  card->setReleaseResolver([this,key](const QString&p,POINT point,HWND hit,int row){return bindPointerDrop(p,key,point,hit,row);});
  card->setGroupReleaseResolver([this,key](const QStringList& refs,POINT p,HWND hit){return bindGroupDrop(refs,key,p,hit);});
  card->setReorderHandler([this,key](const QString&p,int destination){captureGeometry();const bool changed=mutableNow()&&model_->reorder(key,id(p),destination);if(changed)render();return changed;});
  card->setCloseRequestHandler([this]{if(allowDestroy_)return true;requestClose();return false;});
  card->setSortRequestHandler([this,key](bool type){sortCard(key,type);});
  card->setSearchRequestHandler([this]{showSearch();});
  card->setSettingsRequestHandler([this]{showSettings();});
  card->setDockRequestHandler([this,key](aero_dock::Placement p){toggleDock(key,p);});
  card->setTabHandlers([this,key](TabAction action,const QString& target){tabAction(key,action,target);},
                       [this,key]{return mergeChoices(key);});
  card->setPinned(state.pinned);
  card->setPinRequestHandler([this,key](bool value){
   if(!mutableNow()||!cards_.count(key))return false;
   captureGeometry();QString error;
   if(!model_->setPinned(key,value,model_->editContext(),&error)){
    if(!error.isEmpty()){auto* msg=new QMessageBox(QMessageBox::Warning,QStringLiteral("固定卡片"),error,QMessageBox::Ok);msg->setAttribute(Qt::WA_DeleteOnClose);msg->show();}
    return false;
   }
   render();return true;
  });
  card->setAppearance(settings);
  card->setAppearanceRequestHandler([this,key]{showAppearance(key);});
  card->setCreateRequestHandler([this,key]{showEdit(key,CardEditDialog::Mode::Create);});
  card->setDeleteRequestHandler([this,key]{showDelete(key);});
  card->setRenameRequestHandler([this,key]{showEdit(key,CardEditDialog::Mode::Rename);});
  card->setGeometryChangeHandler([this,key](unsigned fields){
   if(!model_||hydrating_||restoring_||stopping_||!cards_.count(key))return;
   pendingGeometry_[key]|=fields;model_->invalidateEdits();
  });
  return card;
 }
 void createCards(){
  Registry staged;
  for(const auto& c:model_->layout().cards)staged.emplace(c.id.toStdString(),prepareCard(c,appearances_.value(c.id)));
  cards_.swap(staged);
  for(const auto& c:model_->layout().cards)if(!pageVisible(model_->layout(),c.id)){
   if(!cards_.at(c.id.toStdString())->parkTab())throw std::runtime_error("Invalid dormant page");
  }
 }
 void presentationError(const QString& problem){
  error_=problem;telemetry();
  auto* msg=new QMessageBox(QMessageBox::Warning,QStringLiteral("卡片已保存"),problem,QMessageBox::Ok);
  msg->setAttribute(Qt::WA_DeleteOnClose);msg->show();
 }
 bool submitEdit(const Id& source,CardEditDialog::Mode mode,const QString& kind,const QString& raw,EditContext expected,QString* error,bool asPage=false){
  if(!editReady(expected)){*error=QStringLiteral("卡片状态已改变，请重新打开。");return false;}
  const auto* src=record(source);if(!src||!cards_.count(source))return false;
  if(mode==CardEditDialog::Mode::Rename){
   if(!model_->renameCard(source,raw,expected,error))return false;
   try{
    const auto* renamed=record(source);
    auto& card=*cards_.at(source);card.setTitle(renamed->name);
    if(groupFor(model_->layout(),renamed->id))card.setTabStrip(tabsFor(model_->layout(),renamed->id),true);
   }
   catch(...){presentationError(QStringLiteral("名称已保存，窗口未能更新；重新打开应用即可恢复。"));}
   updatePageControls();return true;
  }
  if(model_->layout().cards.size()>=card_identity::MaxCards){*error=QStringLiteral("最多可创建 32 张卡片。");return false;}
  native_layout::CardState desired;
  if((kind!=u"grid"&&kind!=u"files")||!card_name::normalize(raw,&desired.name,error))return false;
  desired.id="card-"+QUuid::createUuid().toString(QUuid::WithoutBraces);desired.kind=kind;
  desired.expandedSizeDip=kind==u"grid"?QSizeF(285,285):QSizeF(390,310);
  const auto key=desired.id.toStdString();auto nextStyles=appearances_;auto nextCatalog=catalog_;
  nextStyles.insert(desired.id,card_appearance::Settings{});nextCatalog.insert(desired.id,kind);
  Registry staged;auto prepared=prepareCard(desired,nextStyles.value(desired.id));
  const auto work=pixelRect(prepared->workAreaScreen());const auto scale=prepared->pixelsPerDip();
  const auto size=(desired.expandedSizeDip*scale).toSize().boundedTo(work.size());
  const auto occupied=occupiedFrames();
  const int offset=qRound(24*scale);const auto preferred=pixelRect(cards_.at(source)->screenBounds()).topLeft()+QPoint(offset,offset);
  desired.anchorDip=QPointF(newCardOrigin(work,size,preferred,occupied)-work.topLeft())/scale;
  if(!prepared->restorePersistentState({desired.anchorDip,desired.expandedSizeDip,false,0})||IsWindowVisible(prepared->hwnd())){
   *error=QStringLiteral("新卡片窗口准备失败。");return false;
  }
  const auto actual=prepared->persistentState();desired.anchorDip=actual.anchorDip;desired.expandedSizeDip=actual.expandedSizeDip;
  if(asPage){
   const auto here=QString::fromStdString(source);
   auto next=model_->layout();next.cards.append(desired);
   const auto position=initialTabPosition(next,here);
   if(!editReady(expected)||!card_tabs::join(next,here,desired.id,position)||
       !card_tabs::activate(next,here,desired.id)||!prepared->parkTab()){
    *error=QStringLiteral("标签页暂不可用，请重试。");return false;
   }
   auto affected=card_tabs::pagesOf(next,desired.id);
   cards_.emplace(key,std::move(prepared));
   if(!applyPages(next,affected,[&]{return model_->createCard(desired,expected,error,here,position);},error)){
    cards_.erase(key);return false;
   }
   appearances_.swap(nextStyles);catalog_.swap(nextCatalog);
   updatePageControls();return true;
  }
  staged.emplace(key,std::move(prepared));
  if(!editReady(expected)||!model_->createCard(desired,expected,error))return false;
  cards_.merge(staged);appearances_.swap(nextStyles);catalog_.swap(nextCatalog);
  try{
   if(!cards_.at(key)->presentPrepared())throw std::runtime_error("present");}
  catch(...){cards_.erase(key);presentationError(QStringLiteral("新卡片已保存，窗口未能显示；重新打开应用即可恢复。"));}
  telemetry();return true;
 }
 void finishStartupIcons(const startup_icons::Stats& stats){
  const auto done=processInit_+clock_.elapsed();
  const int missing=initialIconFailures_+stats.unavailable;
  startup_["iconsDone"]=true;startup_["iconWorkMs"]=stats.elapsed;
  startup_["iconsMs"]=stats.elapsed;
  startup_["iconCacheHits"]=stats.hits;startup_["iconsDecoded"]=stats.decoded;
  startup_["unavailableIcons"]=missing;startup_["iconPassCompleteMs"]=done;
  // One local, overwritten performance summary; no paths, names or input.
  if(!sidecarBase_.isEmpty()){
   const QJsonObject timing={{"version",QCoreApplication::applicationVersion()},
    {"processToMainMs",beforeMain_},{"mainToAppMs",processInit_-beforeMain_},
    {"inventoryReadyMs",inventoryReady_},{"requested",startup_["requested"].toInt()},
    {"desktopMs",startup_["nativeMs"].toInteger()},{"firstCardsMs",startup_["firstCardsMs"].toInteger()},
    {"interactiveMs",startup_["interactiveMs"].toInteger()},{"iconPassCompleteMs",done},
    {"cardSetupMs",uiSetupMs_},{"tabMetricsMs",tabMetricsMs_},
    {"presentationMs",startup_["presentationMs"].toInteger()},{"trayReadyMs",startup_["trayReadyMs"].toInteger()},
    {"iconWorkMs",stats.elapsed},{"cacheHits",stats.hits},{"decoded",stats.decoded},
    {"unavailable",missing},{"cacheSaved",stats.saved}};
   timingReport_=timing;
   saveSummary();
  }
  if(search_&&search_->isVisible())updateSearch();
  telemetry();
 }
 void applyIconUpdates(const startup_icons::Batch& batch){
  std::map<Id,std::vector<const Entry*>> updates;
  for(const auto& glyph:batch.ready){
   auto e=inventory_.entries.find(glyph.id);
   if(e==inventory_.entries.end()||e->second.visible||e->second.iconStamp!=glyph.key)continue;
   e->second.icon=glyph.image;
   const auto owner=model_->owner(glyph.id);
   if(owner&&cards_.count(*owner))updates[*owner].push_back(&e->second);
  }
  // Do not publish a new membership snapshot, reset the current scroll/drag,
  // or rebuild every card for each individual icon.
  for(const auto& [owner,entries]:updates){
   auto& card=*cards_.at(owner);
   card.beginPresentationUpdate();
   for(const auto* e:entries)card.setItemDetails(e->reference,e->title,e->icon);
   card.endPresentationUpdate();
  }
 }
 void fetchDropIcons(bool newPass){
  if(closeRequested_||restoring_||stopping_)return;
  if(newPass&&pendingDropPixels_.empty()){
   dropPixelsBusy_=false;
   if(search_&&search_->isVisible())updateSearch();
   return;
  }
  dropPixelsBusy_=true;
  if(newPass){
   std::set<std::string> jobs;jobs.swap(pendingDropPixels_);
   work([this,jobs=std::move(jobs)]{worker_->startDropIcons(jobs);});
  }
  QTimer::singleShot(45,this,[this]{
   if(closeRequested_||restoring_||stopping_)return;
   work([this]{
    auto icons=worker_->collectIcons(true);
    gui([this,icons=std::move(icons)]{
     if(closeRequested_||restoring_||stopping_||!model_)return;
     applyIconUpdates(icons);fetchDropIcons(icons.done);
    });
   });
  });
 }
 void receiveStartupIcons(startup_icons::Batch batch){
  if(closeRequested_||restoring_||stopping_||!model_)return;
  applyIconUpdates(batch);
  if(batch.done)finishStartupIcons(batch.stats);else awaitStartupIcons();
 }
 void awaitStartupIcons(){
  // At most one readback in flight. No permanent timer after this startup.
  QTimer::singleShot(60,this,[this]{
   if(closeRequested_||restoring_||stopping_)return;
   work([this]{auto batch=worker_->collectIcons();
    gui([this,batch=std::move(batch)]()mutable{receiveStartupIcons(std::move(batch));});
   });
  });
 }
 void hydrateSaved(){
  const auto cache=sidecarBase_.isEmpty()?QString{}:sidecarBase_+QStringLiteral(".icons-v1.cache");
  // Prioritize the leading visible items on each card, including scrolled
  // lists. This ordering affects pixel work only, never the desktop batch.
  std::set<std::string> leading;
  for(const auto& c:loaded_.layout.cards){
   if(!pageVisible(loaded_.layout,c.id))continue;
   const auto frame=frameFor(loaded_.layout,c);
   const auto shelf=shelfFor(loaded_.layout,c.id);
   if(!shelf.enabled&&frame.collapsed&&(c.kind==u"files"||groupFor(loaded_.layout,c.id)))continue;
   const auto& row=loaded_.membership.rows.at(c.id.toStdString());
   if(row.empty())continue;
   const auto first=std::min(size_t(std::max(0,shelf.enabled?shelf.scroll:c.scrollOffset)),row.size()-1);
   const auto end=std::min(row.size(),first+size_t((shelf.enabled?shelf.collapsed:frame.collapsed)?4:shelf.enabled?9:8));
   for(auto i=first;i<end;++i)leading.insert(row[i]);
  }
  work([this,cache,leading=std::move(leading)]{worker_->hydrate(hydrate_,cache,[this](HydrationResult h){gui([this,h=std::move(h)]()mutable{
   const auto&r=h.result;
   startup_={{"mode",QStringLiteral("batch")},{"requested",h.requested},{"hidden",h.hidden},
    {"commandsDelta",h.commandsDelta},{"refreshesDelta",h.refreshesDelta},{"positionBatchesDelta",h.positionBatchesDelta},
    {"redrawOffDelta",h.redrawOffDelta},{"redrawOnDelta",h.redrawOnDelta},
    {"nativeMs",h.nativeMilliseconds},{"iconQueueMs",h.iconMilliseconds},{"iconsDone",false},{"totalMs",clock_.elapsed()},{"presentations",0}};
   event(QStringLiteral("hydrate-batch"),r);
   if(!identityEqual(inventory_.identity,r.identity)||!r.receipt.complete||!r.receipt.success||!r.receipt.targetHidden||!r.receipt.othersUnchanged||h.hidden!=h.requested||(h.requested&&!r.receipt.token)){
    status_=QStringLiteral("hydration-failed");error_=QStringLiteral("Saved references kept; batch hydration failed readback");operationFailed_=true;hydrating_=false;requestClose();return;
   }
   const auto presentStarted=clock_.elapsed();
   inventory_=std::move(h.inventory);hydrating_=false;
   if(closeRequested_){idle();return;}
   status_=QStringLiteral("applying-layout");render();
   int presentations=0;
   QJsonArray presentationSteps;
   for(const auto& c:model_->layout().cards){const auto i=c.id.toStdString();
    if(!pageVisible(model_->layout(),c.id))continue;
    bool shown=false;QString detail;QJsonObject step{{"id",c.id},{"ms",clock_.elapsed()}};
    try{auto& prepared=*cards_.at(i);step["before"]=prepared.presentationDiagnostic();const bool restored=restorePage(prepared,model_->layout(),c);step["restore"]=restored;step["afterRestore"]=prepared.presentationDiagnostic();shown=restored&&prepared.presentPrepared(&detail);step["presentDetail"]=detail;}catch(const std::exception&e){step["exception"]=QString::fromUtf8(e.what());step["presentDetail"]=detail;}catch(...){step["exception"]="unknown";}
    step["shown"]=shown;presentationSteps.append(step);startup_["nativePresentationSteps"]=presentationSteps;
    if(!shown){
     status_=QStringLiteral("presentation-failed");error_=QStringLiteral("Prepared card layout could not be shown: ")+detail;operationFailed_=true;requestClose();return;
    }
    presentations+=cards_.at(i)->initialPresentations();
   }
   startup_["presentations"]=presentations;startup_["totalMs"]=clock_.elapsed();
   startup_["firstCardsMs"]=processInit_+clock_.elapsed();
   startup_["presentationMs"]=clock_.elapsed()-presentStarted;
   status_=QStringLiteral("ready");setupTray();renderMemo();
   startup_["interactiveMs"]=processInit_+clock_.elapsed();
   if(closeRequested_){idle();return;}
   if(h.pendingIcons){initialIconFailures_=h.iconStats.unavailable;telemetry();awaitStartupIcons();}
   else finishStartupIcons(h.iconStats);
  });},leading);});
  // Resolve the first visible tab's font on the GUI thread during the
  // desktop batch, without creating windows or accepting unverified data.
  if(!closeRequested_&&!hydrate_.empty()&&!loaded_.layout.groups.empty()){
   const auto before=clock_.elapsed();
   const auto* page=card_tabs::find(loaded_.layout,loaded_.layout.groups.front().active);
   if(page){
    const auto label=page->name.trimmed().isEmpty()?card_tabs::fallback(page->kind==u"grid"):page->name;
    (void)card_text::advance(label,card_tabs::labelFont());
   }
   tabMetricsMs_=clock_.elapsed()-before;
  }
 }
 // Use the existing bounded local summary. Numeric counts and fixed
 // event labels only; no item identifiers, filenames, or memo contents.
 void saveSummary(){
  if(sidecarBase_.isEmpty()||timingReport_.isEmpty()||stopping_)return;
  if(!syncEvents_.isEmpty())timingReport_["desktopSync"]=syncEvents_;
  const auto file=sidecarBase_+QStringLiteral(".startup.json");
  work([file,timing=timingReport_]{if(!QFileInfo(file).isSymLink())jsonSave(file,timing);});
 }
 void syncEvent(const char* name,int count=0,int skipped=0){
  if(sidecarBase_.isEmpty())return;
  if(syncEvents_.size()>=10)syncEvents_.removeFirst();
  syncEvents_.append(QJsonObject{{"event",QString::fromLatin1(name)},{"ms",clock_.elapsed()},
                                {"count",count},{"skipped",skipped}});
  saveSummary();
 }
 void desktopWoke(){
  // Windows can deliver both resume notifications to several top-level
  // windows. Schedule only one read, after the burst, on the existing STA.
  if(wakeQueued_||closeRequested_||memoClosing_||stopping_||desktopPaused_)return;
  wakeQueued_=true;
  suspendRail();
  QTimer::singleShot(420,this,[this]{
   wakeQueued_=false;
   syncRail();
   if(!model_||closeRequested_||memoClosing_||stopping_||restoring_||desktopPaused_||
      model_->blocked()||model_->closing()||resyncCancel_)return;
   const auto view=inventory_.identity;
   syncEvent("wake");
   work([this,view]{worker_->reviewEnd(view);});
  });
 }
 // A terminal receipt while the UI is live is different from a requested
 // exit. Keep the existing cards, current membership and memo scheduler.
 // Never renew during an edit, an unresolved native action or shutdown.
 void suspendDesktop(const QString& reason){
  desktopPaused_=true;status_=QStringLiteral("desktop-paused");error_=reason;
  // Categorical values only: exceptions can contain a path.
  if(reason==u"SESSION_UNSTABLE")syncEvent("rate-limited");
  else if(reason==u"RESUME_CONNECT")syncEvent("connect-failed");
  else if(reason==u"RESUME_VIEW_CHANGED"||reason==u"SESSION_RESULT_MISMATCH")syncEvent("view-changed");
  else if(reason==u"RESUME_BATCH_NOT_VERIFIED")syncEvent("batch-unverified");
  else syncEvent("paused");
  telemetry();
  if(!closeRequested_&&!memoClosing_){
   auto* msg=new QMessageBox(QMessageBox::Warning,QStringLiteral("AeroNest · 桌面同步已暂停"),
     QStringLiteral("卡片和原文件已保留。请从托盘正常退出 AeroNest 后重新打开。"),QMessageBox::Ok);
   msg->setAttribute(Qt::WA_DeleteOnClose);msg->setWindowModality(Qt::NonModal);msg->show();
  }
 }
 void sessionEnded(native_v3::Identity view,bool verified){
  if(!model_||!identityEqual(view,inventory_.identity)||closeRequested_||resyncCancel_||
     stopping_||restoring_||desktopPaused_||model_->blocked()||model_->closing()||endDeferred_)return;
  if(memoClosing_||!mutableNow()||refreshDrop_||(editDialog_&&editDialog_->isVisible())||
     (appearanceDialog_&&appearanceDialog_->isVisible())){
   endDeferred_=true;
   QTimer::singleShot(350,this,[this,view,verified]{endDeferred_=false;sessionEnded(view,verified);});
   return;
  }
  syncEvent(verified?"verified":"unverified");
  if(!verified){suspendDesktop(QStringLiteral("SESSION_END_UNVERIFIED"));return;}
  // Allow two independent recoveries in a minute, not a permanent loop of
  // native refreshes in an unsupported or unstable desktop environment.
  const auto now=clock_.elapsed();
  if(now-recoveryWindow_>=60000){recoveryWindow_=now;recoveries_=0;}
  if(recoveries_>=2){suspendDesktop(QStringLiteral("SESSION_UNSTABLE"));return;}
  ++recoveries_;
  resyncCancel_=std::make_shared<std::atomic_bool>(false);
  model_->invalidateEdits();status_=QStringLiteral("desktop-resync");telemetry();
  readForResume(view,resyncCancel_,0);
 }
 void readForResume(native_v3::Identity view,std::shared_ptr<std::atomic_bool> cancel,int attempt){
  if(resyncCancel_!=cancel)return;
  retryWaiting_=false;
  if(cancel->load()||closeRequested_||memoClosing_||stopping_||restoring_||
     !model_||!model_->canMutate()||!identityEqual(view,inventory_.identity)){
   resyncCancel_.reset();idle();return;
  }
  std::set<std::string> members;
  for(const auto& row:model_->state().rows)members.insert(row.second.begin(),row.second.end());
  work([this,view,cancel,attempt,members=std::move(members)]{
   worker_->resumeSession(view,args_.bridge,args_.sha,members,*cancel,[this,view,cancel,attempt](Resync update){
    gui([this,view,cancel,attempt,update=std::move(update)]()mutable{
     if(resyncCancel_!=cancel)return;
     if(update.retryScan&&!update.adopted&&!update.uncertain&&!cancel->load()&&attempt<2){
      // Keep the same edit fence and recovery budget. Never repeat a sent
      // request. Returning to the event loop lets Quit cancel the wait.
      retryWaiting_=true;syncEvent("read-again",attempt+1,update.skipped);
      QTimer::singleShot(attempt==0?280:850,this,[this,view,cancel,attempt]{
       readForResume(view,cancel,attempt+1);
      });
      return;
     }
     resyncCancel_.reset();
     auto& r=update.result;
     event(QStringLiteral("desktop-resync"),r);
     const bool changed=update.adopted&&presentationChanged(inventory_,update.inventory,model_->state());
     if(update.adopted){
      if(!identityEqual(view,inventory_.identity)||!identityEqual(r.identity,update.inventory.identity)||
         !model_->renewView(view,r.identity)){
       suspendDesktop(QStringLiteral("SESSION_RESULT_MISMATCH"));return;
      }
      inventory_=std::move(update.inventory);
     }
     if(update.uncertain){
      syncEvent("uncertain");
      status_=QStringLiteral("uncertain-native-state");operationFailed_=true;
      model_->startClosing();reconcileTimer_.start();telemetry();return;
     }
     if(closeRequested_||memoClosing_||stopping_){idle();return;}
     if(!update.ok){suspendDesktop(r.error);return;}
     model_->inventory(ids(inventory_));
     if(error_==u"SESSION_ALREADY_ENDED"||error_==u"SESSION_ENDED_DURING_SCAN")error_.clear();
     status_=QStringLiteral("ready");
     syncEvent("resumed",update.hidden,update.skipped);
     if(update.skipped)dropNotice(QStringLiteral("部分项目当前不可见或已更换，未自动收回。"));
     if(changed)render();
     idle();
    });
   },attempt<2);
  });
 }
 void refreshInventory(std::function<void(bool)>done={}){
  if(!mutableNow()){if(done)done(false);return;}
  std::set<std::string> members;
  for(const auto& row:model_->state().rows)members.insert(row.second.begin(),row.second.end());
  const auto view=inventory_.identity;
  refreshing_=true;model_->invalidateEdits();
  auto read=[this,done,view,members=std::move(members)]{worker_->inventory(view,members,[this,done](Inventory inventory,QString error){gui([this,done,inventory=std::move(inventory),error]()mutable{
   refreshing_=false;const bool valid=error.isEmpty()&&identityEqual(inventory_.identity,inventory.identity);
   if(valid){
     const bool changed=presentationChanged(inventory_,inventory,model_->state());
     inventory_=std::move(inventory);
     if(model_->canMutate())model_->inventory(ids(inventory_));
     if(changed)render();
    }else{error_=error;telemetry();}
   if(refreshDrop_){auto accept=std::move(refreshDrop_);refreshDrop_=nullptr;accept(valid);}
   if(done)done(valid);idle();
  });});};
  if(refreshDrop_)gui([this,read=std::move(read)]()mutable{work(std::move(read));});
  else work(std::move(read));
 }
 void idle(){telemetry();if(!resyncCancel_&&closeRequested_&&!exitNeedsRetry_&&!restoring_&&model_&&!model_->busy()&&!hydrating_&&!refreshing_){
   if(memo_&&!memoFlushedForNativeClose_)return;
   if(model_->blocked()&&!reconciled_){status_=QStringLiteral("close-await-native-reconciliation");error_=QStringLiteral("An earlier command is uncertain; no RestoreAll or Stop is dispatched over its request");resumeMemoAfterNativeCloseFailure();writeResult(false);telemetry();return;}
   captureGeometry();
   if(!pendingGeometry_.empty()||queuedReleasedGeometry()){
    if(!model_->blocked()&&clock_.elapsed()<geometryCloseDeadline_){QTimer::singleShot(35,this,[this]{idle();});return;}
    error_=QStringLiteral("退出时卡片位置仍处于操作中，保留上次已提交的位置。");operationFailed_=true;
   }
   if(std::any_of(cards_.begin(),cards_.end(),[](const auto& c){return c.second->failedGestureGeometry();})){
    error_=QStringLiteral("移动或缩放未能完成；仅保存了上次确认的位置。");operationFailed_=true;
   }
   if(!model_->persistGeometry()){error_=QStringLiteral("退出前未能保存卡片位置。");operationFailed_=true;}
   restore();
  }}
 void requestClose(){
  if(resyncCancel_){
   resyncCancel_->store(true);
   if(retryWaiting_){retryWaiting_=false;resyncCancel_.reset();}
  }
  if(allowDestroy_||stopping_||restoring_||memoClosing_)return;
  exitUi_.begin(tray_.get());
  if(memo_){prepareMemoClose();return;}
  beginNativeClose();
 }
 void beginNativeClose(){
  if(allowDestroy_||stopping_)return;
  exitUi_.begin(tray_.get());
  exitNeedsRetry_=false;exitRetryUsed_=false;
  if(closeRequested_){if(!restoring_){restoreBusyDeadline_=0;idle();}else telemetry();return;}
  stopRail();
  if(search_)search_->hide();if(settings_)settings_->hide();if(studioWindow_)studioWindow_->hide();closeWeekEditors();
  if(deleteDialog_)deleteDialog_->reject();if(deletion_&&!deletion_->serial)deletion_.reset();
  if(editDialog_)editDialog_->close();if(appearanceDialog_)appearanceDialog_->close();
  captureGeometry();geometryCloseDeadline_=clock_.elapsed()+1500;closeRequested_=true;if(model_)model_->startClosing();status_=QStringLiteral("closing-await-restore");telemetry();idle();
 }
 void finishClose(){
  if(memo_&&!memoFlushedForNativeClose_){prepareMemoClose([this]{finishClose();});return;}
  exitUi_.finishing();
  releaseWidgets();memoInbox_.reset();
  memoMinute_.stop();memoSystemEvents_.reset();if(memoScheduler_)memoScheduler_->stop();memoScheduler_.reset();memoTaskDialog_.reset();memoAppearanceDialog_.reset();memoCards_.clear();memo_.reset();
  if(appearanceDialog_){appearanceDialog_->close();appearanceDialog_.reset();}
  restoreVerified_=true;allowDestroy_=true;status_=QStringLiteral("restored");telemetry();
  if(!args_.ready.isEmpty()||!args_.result.isEmpty())closingCards_=cardDiagnostics();
  for(auto& [id,c]:cards_)c->completeClose();
  stopping_=true;work([this]{worker_->stop([this]{gui([this]{exitUi_.end();writeResult(!operationFailed_);thread_.quit();app_.quit();});});});
 }
 void exitUnconfirmed(){
  restoring_=false;terminalPending_=false;exitNeedsRetry_=true;
  status_=QStringLiteral("close-restore-unconfirmed");
  // This attempt is not final: the user may retry. Preserve any unrelated
  // failure, but do not report a successful retry as a failed shutdown.
  const auto priorError=error_;
  if(!operationFailed_)error_=QStringLiteral("Desktop restore not confirmed; cards and saved membership retained");
  resumeMemoAfterNativeCloseFailure();writeResult(false);telemetry();
  error_=priorError;
  exitUi_.retryPrompt([this]{requestClose();});
 }
 void finishRestoreAttempt(const Result& r){
  const auto& ack=r.receipt;
  if(!identityEqual(inventory_.identity,r.identity)){exitUnconfirmed();return;}
  if(!ack.complete){
   // A timeout is NOT a cancellation. Never send another request over the
   // pending one, even if the user clicks Exit again.
   if(ack.hr==E_HANDLE){exitUnconfirmed();return;}
   terminalPending_=true;status_=QStringLiteral("closing-waiting-receipt");
   // A delayed Stop has already spent its synchronous wait budget. Check
   // only the original receipt more promptly, then resume the idle cadence.
   quickReceiptUntil_=clock_.elapsed()+1200;
   exitUi_.waiting();
   reconcileTimer_.start(r.milliseconds>=250?80:300);
   telemetry();return;
  }
  if(ack.success&&ack.othersUnchanged&&ack.hr==S_OK){finishClose();return;}
  const bool busy=!ack.success&&ack.hr==E_PENDING;
  // A settled failure with an explicitly verified original state can
  // be retried once. Unknown outcomes and identity mismatches cannot.
  const bool reverted=!exitRetryUsed_&&!ack.success&&ack.hr==E_FAIL&&
                       ack.originalStateVerified&&ack.othersUnchanged;
  // A long failed restore already used the grace period. Do not pay for
  // another full refresh automatically if the view is still incomplete.
  const auto remaining=restoreBusyDeadline_-clock_.elapsed();
  if((busy&&remaining>0)||(reverted&&remaining>2500)){
   if(reverted)exitRetryUsed_=true;
   status_=QStringLiteral("closing-await-native-busy");telemetry();
   QTimer::singleShot(busy?100:180,this,[this]{
    if(!stopping_&&!allowDestroy_&&restoring_&&!terminalPending_)restore();
   });
   return;
  }
  exitUnconfirmed();
 }
 void restore(){
  exitUi_.restoring();
  if(!restoreBusyDeadline_)restoreBusyDeadline_=clock_.elapsed()+5000;
  // Stop restores all rows and checks the complete layout before releasing
  // the session. A separate RestoreAll followed by Stop re-read every icon.
  restoring_=true;work([this]{worker_->command(native_v3::Command::Stop,[this](Result r){gui([this,r]{
   event(QStringLiteral("restore-all"),r);
   finishRestoreAttempt(r);
  });});});
 }
 QJsonArray cardDiagnostics()const{
  if(!closingCards_.isEmpty())return closingCards_;
  QJsonArray result;if(!model_)return result;
  for(const auto& c:model_->layout().cards){
   auto key=c.id.toStdString();QJsonArray rows;for(const auto& item:model_->state().rows.at(key))rows.append(QString::fromStdString(item));
   auto it=cards_.find(key);auto* card=it==cards_.end()?nullptr:it->second.get();
   QJsonValue effectiveStyle(QJsonValue::Null);
   if(card){
    const auto& style=card->appearance(); // Same live Settings consumed by the two painters.
    effectiveStyle=QJsonObject{{"transparency",style.transparency},{"color",style.color.name(QColor::HexRgb).toUpper()},{"fileFontSize",style.fileFontSize}};
   }
   result.append(QJsonObject{{"effectiveStyle",effectiveStyle},{"index",int(result.size())},{"id",c.id},{"kind",c.kind},{"name",c.name},{"pinned",card?card->isPinned():c.pinned},
    {"activePage",pageVisible(model_->layout(),c.id)},{"tabs",QJsonArray::fromStringList(card_tabs::pagesOf(model_->layout(),c.id))},
    {"hwnd",QString::number(card?quintptr(card->hwnd()):0)},{"guard",card?card->presentationDiagnostic():QString{}},{"boundsScreen",rect(card?card->screenBounds():RECT{})},{"rows",rows}});
  }return result;
 }
 void telemetry(){if(args_.ready.isEmpty())return;
  if(!stopping_)for(const auto&[id,w]:memoCards_)if(w->isVisible()&&w->readyForGeometry())desktopBandEnsure(w->hwnd(),reinterpret_cast<HWND>(inventory_.identity.window));
  if(tray_){tray_->setActionsEnabled(productivityReady(),!memoClosing_&&!stopping_);tray_->setMemoActionsEnabled(memoReady(),productivityReady()||memoReady());}
  if(settings_&&settings_->isVisible())settings_->refreshAvailability();
  if(args_.ready.isEmpty())return;const auto cards=cardDiagnostics();
  QJsonArray visible;for(const auto&key:inventory_.visible){auto e=inventory_.entries.find(key);if(e!=inventory_.entries.end())visible.append(QJsonObject{{"id",QString::fromStdString(key)},{"point",point(e->second.position)}});}
  QJsonObject native{{"window",QString::number(inventory_.identity.window)},{"processCreation",QString::number(inventory_.identity.processCreation)},{"generation",QString::number(inventory_.identity.generation)},
   {"workAreaScreen",rect(inventory_.workArea)},{"listClientOriginScreen",point(inventory_.origin)},{"dpi",int(inventory_.dpi)},{"rawIconSize",int(inventory_.iconSize)},{"spacing",point(inventory_.spacing)},{"folderFlags",int(inventory_.folderFlags)},{"visible",visible}};
  jsonSave(args_.ready,{{"version",1},{"memo",memoDiagnostics()},{"editTrace",editTrace_},{"productivity",productivityDiagnostics()},{"pid",int(GetCurrentProcessId())},{"status",status_},{"error",error_},{"native",native},{"cards",cards},{"startup",startup_},{"busy",model_&&model_->busy()},{"blocked",model_&&model_->blocked()},{"closing",closeRequested_},{"restoreVerified",restoreVerified_},{"operationCount",QString::number(operationCount_)},{"operations",operations_},{"uptimeMs",clock_.elapsed()},{"maxGuiPulseGapMs",maxPulseGap_},{"config",args_.config}});
 }
 void writeResult(bool success){if(args_.result.isEmpty())return;jsonSave(args_.result,{{"version",1},{"success",success&&restoreVerified_},{"error",error_},{"restoreVerified",restoreVerified_},{"startup",startup_},{"cards",cardDiagnostics()},{"route",QStringLiteral("native OLE card target + asynchronous native IPC")},{"operations",operations_},{"maxGuiPulseGapMs",maxPulseGap_},{"config",args_.config}});}
public:
 CardEditDialog* showEdit(const Id& key,CardEditDialog::Mode mode,QString preferredKind={},bool asPage=false){
  traceEdit("requested");if(!mutableNow()||!cards_.count(key)){traceEdit("source-or-mutable-rejected");return nullptr;}
  if(editDialog_&&editDialog_->isVisible()){editDialog_->raise();editDialog_->activateWindow();return editDialog_.get();}
  if(appearanceDialog_){appearanceDialog_->close();appearanceDialog_.reset();}
  if(editDialog_){editDialog_->close();editDialog_.reset();}
  if(!settleBeforeDialog()){traceEdit("settle-rejected");return nullptr;}const auto* c=record(key);if(!c)return nullptr;
  const auto context=model_->editContext();
  editDialog_=std::make_unique<CardEditDialog>(mode,preferredKind.isEmpty()?c->kind:preferredKind,mode==CardEditDialog::Mode::Create?QString{}:c->name,
   CardEditDialog::AsyncSubmit([this,key,mode,context,asPage](QString kind,QString raw,memo::Done done){submitCreateByKind(key,mode,context,kind,raw,std::move(done),asPage);}));
  if(asPage)editDialog_->setPageMode();
  else if(mode==CardEditDialog::Mode::Rename&&groupFor(model_->layout(),c->id))
   editDialog_->setWindowTitle(QStringLiteral("重命名当前页"));
  editDialog_->setKindsAvailability(productivityReady(),memoReady());
  auto* d=editDialog_.get();d->show();
  auto panel=reinterpret_cast<HWND>(d->winId());const auto owner=cards_.at(key)->hwnd();
  SetWindowLongPtrW(panel,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(owner));
  if(GetWindow(panel,GW_OWNER)!=owner){traceEdit("owner-rejected");d->close();editDialog_.reset();return nullptr;}
  d->raise();d->activateWindow();traceEdit("shown");return d;
 }
 AppearanceDialog* showAppearance(const Id& card){
  if(!mutableNow()||!cards_.count(card))return nullptr;
  if(cards_.at(card)->tabHidden()&&!focusPage(card))return nullptr;
  if(appearanceDialog_&&appearanceDialog_->isVisible()&&appearanceCard_==card){
   appearanceDialog_->raise();appearanceDialog_->activateWindow();return appearanceDialog_.get();
  }
  if(editDialog_){editDialog_->close();if(editDialog_->isVisible())return nullptr;editDialog_.reset();}
  if(appearanceDialog_){appearanceDialog_->close();appearanceDialog_.reset();}
  if(!settleBeforeDialog())return nullptr;const auto* c=record(card);if(!c)return nullptr;
  appearanceCard_=card;const auto key=c->id;const bool files=card_appearance::supportsFileFont(c->kind);
  if(files)cards_.at(card)->beginAppearancePreview();
  appearanceDialog_=std::make_unique<AppearanceDialog>(c->name,appearances_.value(key),
   [this,card](card_appearance::Settings value){if(cards_.count(card))cards_.at(card)->setAppearance(value);},
   [this,key,card,files,expected=model_->editContext()](card_appearance::Settings value,bool all,QString* error)mutable{
    if(!editReady(expected)){if(error)*error=QStringLiteral("卡片状态已改变，请重新打开设置。");return false;}
    auto next=appearances_;
    if(!card_appearance::apply(next,catalog_,key,value,all)||!native_card_ui::AppearanceStore::save(appearancePath_,next,catalog_,error))return false;
    appearances_.swap(next);appearanceLoadError_.clear();model_->invalidateEdits();expected=model_->editContext();
    for(auto& [id,window]:cards_)window->setAppearance(appearances_.value(QString::fromStdString(id)));
    if(files)cards_.at(card)->commitAppearancePreview();return true;
   },nullptr,files);
  connect(appearanceDialog_.get(),&QDialog::finished,this,[this,card,files]{
   if(files&&cards_.count(card))cards_.at(card)->endAppearancePreview();
  });
  if(!appearanceLoadError_.isEmpty())if(auto*label=appearanceDialog_->findChild<QLabel*>(QStringLiteral("appearanceError")))
   label->setText(appearanceLoadError_);
  appearanceDialog_->show();appearanceDialog_->raise();appearanceDialog_->activateWindow();
  const HWND panel=reinterpret_cast<HWND>(appearanceDialog_->winId()),owner=cards_.at(card)->hwnd();
  SetWindowLongPtrW(panel,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(owner));
  if(GetWindow(panel,GW_OWNER)!=owner){appearanceDialog_->close();appearanceDialog_.reset();return nullptr;}
  return appearanceDialog_.get();
 }
 App(QApplication&app,Arguments args,qint64 beforeMain,qint64 mainInit)
     :app_(app),args_(std::move(args)),beforeMain_(beforeMain),processInit_(beforeMain+mainInit){
  clock_.start();
  firstLayout_=isNewProfile(args_.config);
  cacheDesktopRoots();
  if(QFileInfo::exists(args_.config)){auto saved=native_card_ui::DynamicJointStore::load(args_.config);if(!saved)throw std::runtime_error("INVALID_EXISTING_CANDIDATE_CONFIG");loaded_=std::move(*saved);firstLayout_=false;}
  else loaded_=initial(firstLayout_);
  if(!QDir().mkpath(QFileInfo(args_.config).absolutePath()))throw std::runtime_error("CONFIG_DIRECTORY");
  sidecarBase_=startup_icons::localBase(args_.config);
  appearancePath_=native_card_ui::AppearanceStore::pathForConfig(args_.config);
  for(const auto& c:loaded_.layout.cards)catalog_.insert(c.id,c.kind);
  const auto appearance=native_card_ui::AppearanceStore::load(appearancePath_,catalog_);
  appearances_=appearance.settings;appearanceLoadError_=appearance.error;
  initWidgets();
  initStudio();
  for(const auto& c:loaded_.layout.cards)for(const auto& item:loaded_.membership.rows.at(c.id.toStdString()))hydrate_.push_back(item);
  setupMemo();
  worker_=new Worker;
  worker_->observeEnd([this](native_v3::Identity view,bool verified){
   gui([this,view,verified]{sessionEnded(view,verified);});
  });
  worker_->moveToThread(&thread_);connect(&thread_,&QThread::finished,worker_,&QObject::deleteLater);thread_.start();
  // Responsiveness sampling is for explicit reports, not the tray's idle loop.
  if(!args_.ready.isEmpty()||!args_.result.isEmpty()){
   pulseTimer_.setInterval(20);connect(&pulseTimer_,&QTimer::timeout,this,[this]{const auto now=clock_.elapsed();if(lastPulse_)maxPulseGap_=qMax(maxPulseGap_,now-lastPulse_);lastPulse_=now;});pulseTimer_.start();
  }
  reconcileTimer_.setInterval(300);connect(&reconcileTimer_,&QTimer::timeout,this,[this]{
   if(reconcileBusy_||stopping_)return;reconcileBusy_=true;
   work([this]{worker_->reconcile([this](bool restored,bool settled,Result r){gui([this,restored,settled,r]{reconcileBusy_=false;
    if(!restored&&!settled){
     if(terminalPending_&&reconcileTimer_.interval()<300&&clock_.elapsed()>=quickReceiptUntil_)
      reconcileTimer_.setInterval(300);
     return;
    }
    reconcileTimer_.stop();reconcileTimer_.setInterval(300);
    if(terminalPending_){
     terminalPending_=false;
     event(QStringLiteral("late-exit-receipt"),r);
     if(!identityEqual(inventory_.identity,r.identity)){exitUnconfirmed();return;}
     // A verified terminal restore supersedes an earlier failed command;
     // a late failure on its own still keeps the cards and offers retry.
     if(restored){finishClose();return;}
     if(!r.receipt.complete){exitUnconfirmed();return;}
     finishRestoreAttempt(r);return;
    }
    reconciled_=true;closeRequested_=true;restoring_=false;model_->startClosing();
    event(QStringLiteral("late-native-reconciliation"),r);
    if(restored&&identityEqual(inventory_.identity,r.identity)){finishClose();return;}
    if(restored){exitUnconfirmed();return;}
    status_=QStringLiteral("late-ack-restore-required");if(memo_&&!memoFlushedForNativeClose_)prepareMemoClose();else idle();
   });});});
  });
  if(!args_.ready.isEmpty()){
   telemetryTimer_.setInterval(500);connect(&telemetryTimer_,&QTimer::timeout,this,[this]{telemetry();});telemetryTimer_.start();
  }
  geometryTimer_.setInterval(300);connect(&geometryTimer_,&QTimer::timeout,this,[this]{
   if(railRuntime_)syncRail();
   if(!mutableNow())return;captureGeometry();if(model_->geometryDirty())model_->persistGeometry();
  });geometryTimer_.start();
  inventoryTimer_.setInterval(6000);connect(&inventoryTimer_,&QTimer::timeout,this,[this]{
   if(mutableNow()&&!(editDialog_&&editDialog_->isVisible())&&!(appearanceDialog_&&appearanceDialog_->isVisible()))refreshInventory();
  });inventoryTimer_.start();
  work([this]{auto done=[this](Inventory inventory,QString error){gui([this,inventory=std::move(inventory),error]()mutable{
   if(!error.isEmpty()){error_=error;status_=QStringLiteral("connect-failed");telemetry();writeResult(false);stopping_=true;work([this]{worker_->stop([this]{gui([this]{thread_.quit();app_.exit(2);});});});return;}
   inventoryReady_=processInit_+clock_.elapsed();
   inventory_=std::move(inventory);const bool snap=(inventory_.folderFlags&FWF_SNAPTOGRID)!=0;
   arrangeInitialCards(reinterpret_cast<HWND>(inventory_.identity.window));
   model_=std::make_unique<Model>(GetTickCount64()+1,inventory_.identity,loaded_,ids(inventory_),args_.config,Point{snap?inventory_.spacing.x:0,snap?inventory_.spacing.y:0});
   hydrating_=true;try{createCards();}catch(...){hydrating_=false;error_=QStringLiteral("卡片窗口初始化失败。");operationFailed_=true;requestClose();return;}
   uiSetupMs_=processInit_+clock_.elapsed()-inventoryReady_;
   status_=QStringLiteral("hydrating");hydrateSaved();
  });};worker_->initialize(args_.bridge,args_.sha,done,hydrate_);});
 }
 ~App(){releaseWidgets();memoMinute_.stop();memoSystemEvents_.reset();memoScheduler_.reset();memoTaskDialog_.reset();memoAppearanceDialog_.reset();memoCards_.clear();memo_.reset();tray_.reset();settings_.reset();search_.reset();if(editDialog_){editDialog_->hide();editDialog_.reset();}if(appearanceDialog_){appearanceDialog_->close();appearanceDialog_.reset();}if(thread_.isRunning()){thread_.quit();thread_.wait(10000);}}
};
}

// Process creation is the earliest measurable point here (not the user's
// double-click). All subsequent stages use the monotonic elapsed timer.
static qint64 beforeMainMs(){
 FILETIME created{},exit{},kernel{},user{},now{};
 if(!GetProcessTimes(GetCurrentProcess(),&created,&exit,&kernel,&user))return 0;
 GetSystemTimePreciseAsFileTime(&now);
 const auto ticks=[](const FILETIME& ft){return (quint64(ft.dwHighDateTime)<<32)|ft.dwLowDateTime;};
 const auto diff=(ticks(now)-ticks(created))/10000;
 return diff<=600000?qint64(diff):0;
}
int main(int argc,char**argv){
 const auto beforeMain=beforeMainMs();QElapsedTimer mainTimer;mainTimer.start();
 QApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);app.setApplicationName(QStringLiteral("AeroNest"));app.setApplicationVersion(QStringLiteral("1.0.1"));
 try{
  const QStringList a=app.arguments();v3ui::Arguments args;QString check;
  for(int i=1;i<a.size();i++){
   if(a[i]==u"--version"){fprintf(stdout,"AeroNest 1.0.1 (Windows x64)\n");return 0;}
   if(a[i]==u"--help"){fprintf(stdout,"AeroNest [--config ABSOLUTE_JSON] [--self-check ABSOLUTE_REPORT_JSON]\n");return 0;}
   QString*v=nullptr;
   if(a[i]==u"--bridge")v=&args.bridge;else if(a[i]==u"--bridge-sha")v=&args.sha;else if(a[i]==u"--config")v=&args.config;
   else if(a[i]==u"--status-file")v=&args.ready;else if(a[i]==u"--exit-report")v=&args.result;else if(a[i]==u"--self-check")v=&check;
   else throw std::runtime_error("UNKNOWN_ARGUMENT");
   if(++i>=a.size())throw std::runtime_error("MISSING_ARGUMENT");*v=a[i];
  }
  if(args.bridge.isEmpty())args.bridge=QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("NativeCardsV3Bridge.dll"));
  if(!QFileInfo(args.bridge).isAbsolute())throw std::runtime_error("ABSOLUTE_BRIDGE_REQUIRED");
  if(args.sha.isEmpty()){QFile bridge(args.bridge);if(!bridge.open(QIODevice::ReadOnly))throw std::runtime_error("BRIDGE_MISSING");QCryptographicHash hash(QCryptographicHash::Sha256);if(!hash.addData(&bridge))throw std::runtime_error("BRIDGE_HASH_READ");args.sha=QString::fromLatin1(hash.result().toHex().toUpper());}
  if(args.sha.size()!=64)throw std::runtime_error("BRIDGE_SHA_REQUIRED");
  if(args.config.isEmpty())args.config=QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("data/joint-layout.json"));
  for(const QString&p:{args.config,args.ready,args.result,check})if(!p.isEmpty()&&!QFileInfo(p).isAbsolute())throw std::runtime_error("ABSOLUTE_PATH_REQUIRED");
  const auto environment=aeronest_runtime::inspect();
  if(!check.isEmpty()){auto report=environment;report.insert("bridgePresent",QFileInfo::exists(args.bridge));report.insert("bridgeSha256",args.sha);report.insert("configurationDirectoryCreated",false);if(!v3ui::jsonSave(check,report))return 2;return report["supportedEnvironment"].toBool()?0:3;}
  if(!environment["supportedEnvironment"].toBool()){QMessageBox::critical(nullptr,QStringLiteral("AeroNest"),QStringLiteral("请在 Windows 11 x64 的已登录原生桌面运行 AeroNest。也可运行 Check-AeroNest.ps1 查看环境预检报告。"));return 3;}
  const HRESULT ole=OleInitialize(nullptr);if(FAILED(ole))return 2;
  int code;{v3ui::App candidate(app,std::move(args),beforeMain,mainTimer.elapsed());code=app.exec();}OleUninitialize();return code;
 }catch(const std::exception&e){fprintf(stderr,"AERONEST_ERROR=%s\n",e.what());return 2;}
}
