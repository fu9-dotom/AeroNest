#include "Dashboard.hpp"
#include <array>
#include "TranslatorKit.hpp"
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QFileDialog>
#include <QPushButton>
#include <QFutureWatcher>
#include <QPainter>
#include <QPromise>
#include <QTextDocument>
#include <QThreadPool>
#include <QToolTip>
#include <utility>

namespace studio {
namespace {
const rail::Row* top(const rail::View& v){return v.primary?v.find(*v.primary):nullptr;}
void present(QDialog* dlg){if(dlg->isMinimized())dlg->showNormal();else dlg->show();dlg->raise();dlg->activateWindow();}
const rail::Row* target(const board::Scene& scene,const QString& id){
    if(id.size()<3||!rail::Options::agent(id[0])||id[1]!=':')return nullptr;
    const auto& rows=scene.view(id[0]).rows;
    const int n=id.mid(2).toInt();
    return n>=0&&n<rows.size()?&rows[n]:nullptr;
}
}
bool board::Scene::precedes(Flight a,Flight b) const{
    const auto& va=view(a.agent);const auto& vb=view(b.agent);
    const auto& ra=va.rows.at(a.index);const auto& rb=vb.rows.at(b.index);
    if(priority(ra)!=priority(rb))return priority(ra)>priority(rb);
    if(ra.key.source==rb.key.source)return ra.lastActivity>rb.lastActivity;
    // Local readers use wall time, while hook events use a monotonic ledger.
    const auto age=[&](const rail::Row& r,const rail::View& v){
        const auto clock=r.key.source==rail::Source::Local&&utc?utc:v.nowMs;
        return qMax<qint64>(0,clock-r.lastActivity);
    };
    return age(ra,va)<age(rb,vb);
}
board::Flight board::Scene::spotlight() const{
    const auto tab=activeAgent();
    const auto& feed=view(tab);
    const auto* selected=options.reads(tab)?top(feed):nullptr;
    Flight best{tab,selected?int(selected-feed.rows.constData()):-1};
    if(!options.autoFocus)return best;
    const bool pinned=selected&&(!agentTab.isNull()||!focused.isNull());
    for(auto k:rail::Options::agents(options.widgets)){
        if(!options.reads(k))continue;
        const auto& rows=view(k).rows;
        for(int i=0;i<rows.size();++i){
            if(pinned&&priority(rows[i])<=priority(*selected))continue;
            if(best.index<0||precedes({k,i},best))best={k,i};
        }
    }
    return best;
}
QVector<board::Flight> board::Scene::flights() const{
    QVector<Flight> entries;
    const bool all=mixed();
    int sources=0;
    for(auto k:rail::Options::agents(options.widgets)){
        if(!options.reads(k)||(!all&&activeAgent()!=k))continue;
        const auto& rows=view(k).rows;
        if(!rows.isEmpty())++sources;
        for(int n=0;n<rows.size();++n)entries.append({k,n});
    }
    // A provider row stays keyed to its source index even in the mixed list.
    if(sources>1)std::stable_sort(entries.begin(),entries.end(),[&](Flight a,Flight b){return precedes(a,b);});
    return entries;
}
Dashboard::Dashboard(QWidget* host,WorkspaceHooks hooks):host_(host),hooks_(std::move(hooks)){
    clock_.start();metricsTimer_.setInterval(1200);gitTimer_.setInterval(12000);
    portsTimer_.setInterval(5000);historyTimer_.setInterval(30000);
    connect(&portsTimer_,&QTimer::timeout,this,[this]{checkPorts();});
    connect(&historyTimer_,&QTimer::timeout,this,[this]{readHistory();});
    focusTimer_.setInterval(500);banner_.setSingleShot(true);banner_.setInterval(3200);
    connect(&metricsTimer_,&QTimer::timeout,this,[this]{sample();});
    connect(&gitTimer_,&QTimer::timeout,this,[this]{checkRepo(true);});
    connect(&focusTimer_,&QTimer::timeout,this,[this]{onTimer();});
    connect(&banner_,&QTimer::timeout,this,[this]{scene_.notice.clear();host_->update();});
    liftAnim_.setDuration(155);
    liftAnim_.setEasingCurve(QEasingCurve::OutCubic);
    liftAnim_.setStartValue(0.);liftAnim_.setEndValue(1.);
    connect(&liftAnim_,&QVariantAnimation::valueChanged,this,[this](const QVariant& value){
        const auto t=value.toReal();
        scene_.lift.clear();
        for(auto it=from_.cbegin();it!=from_.cend();++it){
            const auto v=it.value()*(1.-t)+(it.key()==hovered_?t:0.);
            if(v>.001)scene_.lift[it.key()]=v;
        }
        host_->update();
    });
}
Dashboard::~Dashboard(){
    readers_.clear();
    if(historyCancel_)historyCancel_->store(true);
    for(const auto& dialog:{picker_,translate_,editor_,history_})if(dialog)delete dialog.data();
}
void Dashboard::apply(const rail::Options& o){
    const bool changed=o.widgets!=scene_.options.widgets||o.classic!=scene_.options.classic;
    const auto previous=historyProviders();
    const bool differentHook=o.consent!=scene_.options.consent;
    if(differentHook||o.localProgress!=scene_.options.localProgress)scene_.codex={};
    scene_.options=o;
    if(previous!=historyProviders()||differentHook||o.classic){
        stopHistory();older_.clear();refreshed_=-1;usage_.reset();scene_.meteredQuota={};
    }
    if(changed){
        if(!o.widgets.contains(scene_.agentTab))scene_.agentTab={};
        scene_.focused={};scene_.offsets.remove('*');
        cancel();leave();zones_.clear();bounds_.clear();
    }
    if(!o.wantsCodex()){scene_.codex={};scene_.offsets.remove('c');}
    for(const auto id:rail::Options::agents(rail::Options::catalog())){
        if(o.reads(id))continue;
        scene_.offsets.remove(id);
        chosen_.remove(id);
    }
    if(changed){scene_.projects=false;scene_.projectFirst=0;scene_.projectDetail.clear();}
    if(!o.widgets.contains('f')||o.classic){
        focusTimer_.stop();scene_.timer.reset(rail::Focus::Work);
    }
    if(!o.widgets.contains('g')||o.classic){
        manual_.clear();scene_.manualGit=false;if(picker_)picker_->reject();
    }
    if(!o.widgets.contains('t')||o.classic){
        if(translate_)translate_->reject();
        if(translations_)translations_->enable(false);
    }else if(!translations_){
        translations_=std::make_unique<translation::Session>(hooks_.layout);
        syncTranslator();
    }
    if(o.classic){scene_.locked=false;if(editor_)editor_->reject();}
    follow();resync();host_->update();
}
void Dashboard::setView(const rail::View& v){
    if(scene_.options.wantsCodex())scene_.codex=v;else scene_.codex={};
    follow();
    scene_.offsets['c']=qBound(0,scene_.offset('c'),qMax(0,int(scene_.codex.rows.size())-3));
    if(gitActive_)checkRepo();
}
bool Dashboard::animationNeeded() const {
    return !paused_&&visible_&&scene_.view(scene_.activeAgent()).running>0;
}
void Dashboard::follow(){
    scene_.utc=QDateTime::currentMSecsSinceEpoch();
    if(!scene_.focused.isNull()&&(!scene_.options.reads(scene_.focused)||
           scene_.view(scene_.focused).rows.isEmpty()))scene_.focused={};
    const auto prev=scene_.activeAgent();
    board::Flight fastest{{},-1};
    for(const auto id:rail::Options::agents(scene_.options.widgets)){
        const auto& v=scene_.view(id);
        if(const auto* r=top(v);r&&scene_.options.reads(id)){
            const board::Flight candidate{id,int(r-v.rows.constData())};
            if(fastest.index<0||scene_.precedes(candidate,fastest))fastest=candidate;
        }
    }
    scene_.automatic=fastest.agent;
    if(scene_.mixed()){
        const auto n=int(scene_.flights().size());
        scene_.offsets['*']=qBound(0,scene_.offset('*'),qMax(0,n-3));
    }
    mergeHistory();
    if(prev!=scene_.activeAgent()){
        scene_.projectFirst=0;scene_.projectDetail.clear();
        if(!pressing())zones_.clear();
    }
}
QString Dashboard::visibleWidgets() const {
    if(!visible_||!expanded_||paused_||scene_.options.classic)return {};
    return scene_.options.widgets;
}
void Dashboard::visibility(bool visible,bool expanded,bool paused){
    if(visible_==visible&&expanded_==expanded&&paused_==paused)return;
    if(!expanded&&expanded_){scene_.locked=false;scene_.projects=false;scene_.projectFirst=0;scene_.projectDetail.clear();}
    visible_=visible;expanded_=expanded;paused_=paused;
    if(!visible||!expanded||paused){
        cancel();leave();zones_.clear();bounds_.clear();
        liftAnim_.stop();scene_.lift.clear();from_.clear();
    }
    resync();
}
void Dashboard::resync(){
    const auto widgets=visibleWidgets();
    if(translations_){
        translations_->enable(visible_&&!paused_&&!scene_.options.classic&&scene_.options.widgets.contains('t'),
            [this](translation::Action action){
                if(!translations_||!translations_->enabled()||QApplication::activeModalWidget())return;
                if(action==translation::Action::Selection){
                    translation::readSelection(this,[this](QString text){
                        openTranslator(translation::Action::Selection,std::move(text));
                    });
                }else QTimer::singleShot(0,this,[this,action]{openTranslator(action);});
            });
    }
    using F=rail::Format;
    for(const auto& [id,format]:std::array<std::pair<QChar,F>,4>{{
        {'a',F::Claude},{'i',F::Antigravity},{'h',F::Hermes},{'d',F::DeepSeek}}}){
        if(!scene_.options.reads(id)||!visible_||paused_){
            readers_.erase(id);scene_.available.remove(id);
            if(id=='a'){scene_.claude={};scene_.claudeAvailable=false;}
            else scene_.others.remove(id);
            continue;
        }
        if(readers_.count(id))continue;
        readers_[id]=std::make_unique<rail::ProgressPoller>([this,id=id](rail::ProgressBatch batch){
            if(!visible_||paused_||!scene_.options.reads(id))return;
            if(id=='a')scene_.claudeAvailable=batch.available;
            if(batch.available)scene_.available.insert(id);else scene_.available.remove(id);
            auto& v=scene_.writableView(id);
            v=std::move(batch.view);
            const auto chat=chosen_.take(id);
            if(!chat.isEmpty()){
                for(const auto& row:std::as_const(v.rows))if(row.key.chat==chat){
                    v.primary=row.key;chosen_.insert(id,chat);break;
                }
            }
            follow();scene_.offsets[id]=qBound(0,scene_.offset(id),qMax(0,int(v.rows.size())-3));
            if(gitActive_)checkRepo();
            host_->update();
        },format);
    }
    follow();
    if(widgets.contains('r')||(history_&&!widgets.isEmpty())){
        if(!historyTimer_.isActive()){historyTimer_.start();readHistory();}
    }else{
        stopHistory();
        if(paused_||!visible_){older_.clear();refreshed_=-1;usage_.reset();scene_.meteredQuota={};}
    }
    if(widgets.contains('p')){
        if(!portsTimer_.isActive()){portsTimer_.start();checkPorts();}
    }else if(portsTimer_.isActive()){
        ++portsGeneration_;portsTimer_.stop();scene_.ports={};
        scene_.checkingPorts=false;scene_.portFirst=0;
    }
    if(widgets.contains('s')){
        if(!metricsTimer_.isActive()){sample();metricsTimer_.start();}
    }else if(metricsTimer_.isActive()){
        ++sampleGeneration_;metricsTimer_.stop();counters_={};scene_.system={};last_=-1;
    }
    if(widgets.contains('g')){
        if(!gitActive_){gitActive_=true;gitTimer_.start();checkRepo(true);}
        else checkRepo();
    }else if(gitActive_){
        gitActive_=false;++generation_;gitTimer_.stop();watch_.clear();scene_.checking=false;scene_.repo={};
    }
    if(scene_.timer.running)onTimer();
}
void Dashboard::checkPorts(){
    if(!portsTimer_.isActive()||portsPending_)return;
    const auto gen=portsGeneration_;
    portsPending_=scene_.checkingPorts=true;
    host_->update();
    auto* watcher=new QFutureWatcher<rail::DevPorts>(this);
    connect(watcher,&QFutureWatcher<rail::DevPorts>::finished,this,[this,watcher,gen]{
        watcher->deleteLater();portsPending_=false;
        if(gen!=portsGeneration_||!portsTimer_.isActive()){
            if(portsTimer_.isActive())checkPorts();
            return;
        }
        scene_.checkingPorts=false;
        if(!watcher->isCanceled())scene_.ports=watcher->result();
        scene_.portFirst=qBound(0,scene_.portFirst,qMax(0,int(scene_.ports.rows.size())-4));
        host_->update();
    });
    QPromise<rail::DevPorts> promise;watcher->setFuture(promise.future());
    QThreadPool::globalInstance()->start([p=std::move(promise)]()mutable{
        p.start();p.addResult(rail::DevPorts::collect());p.finish();
    });
}

QString Dashboard::historyProviders()const{
    QString providers;
    for(auto k:rail::Options::agents(scene_.options.widgets)){
        if(!scene_.options.reads(k))continue;
        // Hook consent grants no access to the local Codex index.
        if(k!='c'||scene_.options.localProgress)providers+=k;
    }
    return providers;
}
void Dashboard::stopHistory(){
    historyTimer_.stop();
    if(historyCancel_)historyCancel_->store(true);
    historyCancel_.reset();
    scene_.checkingHistory=scene_.historyUnavailable=false;
    if(history_){
        auto old=history_;
        history_.clear();
        old->reject();
    }
    scene_.sessions.clear();
}
void Dashboard::mergeHistory(){
    if(!visibleWidgets().contains('r')&&!history_)return;
    const auto now=QDateTime::currentMSecsSinceEpoch();
    rail::History latest;
    for(const auto k:rail::Options::agents(scene_.options.widgets)){
        if(!scene_.options.reads(k))continue;
        const auto& v=scene_.view(k);
        for(const auto& row:v.rows){
            const bool local=row.key.source==rail::Source::Local;
            if(local&&k=='c'&&!scene_.options.localProgress)continue;
            // Hook offsets are monotonic, not UTC. Don't compare unlike clocks.
            const auto stamp=local?row.lastActivity:now-qMax<qint64>(0,v.nowMs-row.lastActivity);
            latest.append({k,row.key.chat,row.project,row.title,stamp,row.model,row.sessionTokens});
        }
    }
    scene_.sessions=rail::mergeTitles(latest,older_,now);
    if(history_){
        auto quota=scene_.meteredQuota;
        for(const auto& row:std::as_const(scene_.codex.rows)){
            if(row.limitsAt>quota.limitsAt&&(row.primaryLeft>=0||row.secondaryLeft>=0))quota=row;
        }
        board::updateHistory(history_,scene_.sessions,now,scene_.checkingHistory,quota,scene_.historyUnavailable);
    }
}
void Dashboard::readHistory(){
    if(!visibleWidgets().contains('r')&&!history_)return;
    mergeHistory();host_->update();
    const auto providers=historyProviders();
    if(providers.isEmpty()||historyCancel_)return;
    const auto now=clock_.elapsed();
    if(refreshed_>=0&&now-refreshed_<55000)return;
    auto stop=std::make_shared<std::atomic_bool>(false);
    historyCancel_=stop;
    scene_.checkingHistory=true;
    mergeHistory();host_->update();
    struct Reading { rail::History rows; bool unavailable=false; };
    auto* watcher=new QFutureWatcher<Reading>(this);
    connect(watcher,&QFutureWatcher<Reading>::finished,this,[this,watcher,stop]{
        watcher->deleteLater();
        if(historyCancel_!=stop||stop->load())return;
        historyCancel_.reset();scene_.checkingHistory=false;
        if(!watcher->isCanceled()){
            auto result=watcher->result();
            scene_.historyUnavailable=result.unavailable;
            if(result.unavailable){
                // Retain the last good Codex snapshot while the producer holds
                // a lock. Never cache the transient failure for a full minute.
                for(const auto& note:std::as_const(older_))if(note.agent=='c')result.rows.append(note);
            }
            older_=std::move(result.rows);refreshed_=result.unavailable?-1:clock_.elapsed();
        }
        mergeHistory();host_->update();
    });
    QPromise<Reading> promise;watcher->setFuture(promise.future());
    QThreadPool::globalInstance()->start([p=std::move(promise),stop,providers]()mutable{
        p.start();
        Reading result;
        result.rows=rail::titleHistory(providers,QDateTime::currentMSecsSinceEpoch(),*stop,&result.unavailable);
        p.addResult(std::move(result));p.finish();
    });
}
void Dashboard::showHistory(const QString& identity,bool costs){
    if(visibleWidgets().isEmpty())return;
    if(history_){present(history_);board::focusHistory(history_,identity,costs);return;}
    if(!usage_)usage_=std::make_shared<rail::UsageCache>();
    history_=board::history(host_,{historyProviders(),[this]{
        refreshed_=-1;readHistory();
    },hooks_.settings,usage_,[this](const rail::Row& q){
        if(!scene_.options.localProgress||!scene_.options.wantsCodex())return;
        scene_.meteredQuota=q;
        host_->update();
    }});
    auto* opened=history_.data();
    connect(opened,&QDialog::finished,this,[this,opened]{
        if(history_!=opened)return;
        history_.clear();
        if(!visibleWidgets().contains('r'))stopHistory();
    });
    if(!historyTimer_.isActive())historyTimer_.start();
    readHistory();
    present(opened);board::focusHistory(opened,identity,costs);
}

void Dashboard::sample(){
    if(samplingPending_)return;
    samplingPending_=true;
    const auto gen=sampleGeneration_;
    auto* watcher=new QFutureWatcher<rail::Counters>(this);
    connect(watcher,&QFutureWatcher<rail::Counters>::finished,this,[this,watcher,gen]{
        watcher->deleteLater();samplingPending_=false;
        if(gen!=sampleGeneration_||!metricsTimer_.isActive()||watcher->isCanceled())return;
        const auto t=clock_.elapsed();auto next=watcher->result();
        scene_.system=rail::Metrics::delta(counters_,next,last_<0?0:t-last_);
        counters_=std::move(next);last_=t;host_->update();
    });
    QPromise<rail::Counters> promise;watcher->setFuture(promise.future());
    QThreadPool::globalInstance()->start([p=std::move(promise)]()mutable{
        p.start();p.addResult(rail::Counters::system());p.finish();
    });
}
void Dashboard::onTimer(){
    scene_.now=clock_.elapsed();
    if(scene_.timer.tick(scene_.now)){
        focusTimer_.stop();
        const auto info=scene_.timer.mode==rail::Focus::Work?QStringLiteral("专注结束，该休息了"):QStringLiteral("休息结束");
        say(info);if(hooks_.finished&&!paused_)hooks_.finished(info);
    }
    if(visible_&&!paused_)host_->update();
}
void Dashboard::say(QString text){
    scene_.notice=text;banner_.start();host_->update();
    if(host_->width()<462&&expanded_)QToolTip::showText(host_->mapToGlobal(QPoint(20,host_->height())),Qt::convertFromPlainText(text),host_);
}
void Dashboard::chooseRepo(){
    if(picker_){present(picker_);return;}
    auto* q=new QFileDialog(host_,QStringLiteral("选择受信任的本地 Git 仓库 · 将执行只读 git status"));
    q->setAttribute(Qt::WA_DeleteOnClose);q->setAttribute(Qt::WA_QuitOnClose,false);
    if(!scene_.repo.root.isEmpty())q->setDirectory(scene_.repo.root);
    q->setFileMode(QFileDialog::Directory);q->setOption(QFileDialog::ShowDirsOnly);
    q->setOption(QFileDialog::DontResolveSymlinks);
    q->setLabelText(QFileDialog::Accept,QStringLiteral("信任并查看"));
    picker_=q;
    connect(q,&QFileDialog::fileSelected,this,[this](const QString& selected){
        if(!scene_.options.widgets.contains("g")||scene_.options.classic)return;
        manual_=QDir::fromNativeSeparators(selected);scene_.manualGit=!manual_.isEmpty();
        if(gitActive_)checkRepo(true);
    });
    q->open();
}
void Dashboard::checkRepo(bool force){
    if(!gitActive_)return;
    const bool trusted=!manual_.isEmpty();
    const auto* row=top(scene_.view(scene_.activeAgent()));
    const auto path=trusted?manual_:row?row->folder:QString();
    const QString tag=(trusted?"manual:":"auto:")+path;
    if(watch_==tag&&(!force||scene_.checking))return;
    if(watch_!=tag)scene_.repo={};
    watch_=tag;const quint64 gen=++generation_;
    scene_.checking=!path.isEmpty();host_->update();
    if(path.isEmpty())return;
    auto* watcher=new QFutureWatcher<rail::Repo>(this);
    connect(watcher,&QFutureWatcher<rail::Repo>::finished,this,[this,watcher,gen]{
        watcher->deleteLater();
        if(gen!=generation_||watcher->isCanceled())return;
        scene_.checking=false;scene_.repo=watcher->result();host_->update();
    });
    QPromise<rail::Repo> promise;watcher->setFuture(promise.future());
    QThreadPool::globalInstance()->start([p=std::move(promise),path,trusted]()mutable{
        p.start();p.addResult(trusted?rail::Repo::status(path):rail::Repo::head(path));p.finish();
    });
}
void Dashboard::paint(QPainter& p,QSizeF size,qreal phase,bool solid){
    scene_.now=clock_.elapsed();
    const auto now=QDateTime::currentMSecsSinceEpoch();
    scene_.utc=now;
    for(const auto& entry:readers_)scene_.writableView(entry.first).nowMs=now;
    zones_=board::draw(p,size,scene_,expanded_,phase,solid,&bounds_);
}
board::Zone Dashboard::at(QPointF where) const{
    for(auto it=zones_.crbegin();it!=zones_.crend();++it)if(it->box.contains(where))return *it;
    return {};
}
QString Dashboard::destination(QPointF where) const{
    for(const auto& item:zones_)if(item.id.startsWith("move:")){
        const auto scale=item.box.height()/31.;
        if(item.box.adjusted(-6*scale,-2*scale,6*scale,154*scale).contains(where))
            return item.id;
    }
    return {};
}
void Dashboard::motion(bool on){
    if(motion_==on)return;
    motion_=on;
    if(!on){liftAnim_.stop();scene_.lift.clear();from_.clear();hovered_={};host_->update();}
}
void Dashboard::lift(QChar tile){
    if(!motion_||hovered_==tile)return;
    // The hit boxes stay fixed, even while their contents rise. Restart an
    // interrupted transition from its current value, not zero.
    liftAnim_.stop();
    from_=scene_.lift;hovered_=tile;
    if(!tile.isNull()&&!from_.contains(tile))from_.insert(tile,0.);
    if(!from_.isEmpty())liftAnim_.start();
}
void Dashboard::move(QPointF where){
    QChar tile;
    if(expanded_&&!scene_.pressed.startsWith("move:")){
        for(auto it=bounds_.cbegin();it!=bounds_.cend();++it)
            if(it.value().contains(where)){tile=it.key();break;}
    }
    lift(tile);
    auto item=at(where);
    if(item.id==scene_.hot&&!scene_.pressed.startsWith("move:"))return;
    scene_.hot=item.id;
    if(scene_.pressed.startsWith("move:")){
        scene_.dragOver=destination(where).mid(5);
        host_->setCursor(Qt::ClosedHandCursor);
    }else host_->setCursor(item.id.startsWith("move:")?Qt::OpenHandCursor:item.id.isEmpty()||item.id.startsWith("reset-info:")?
            Qt::ArrowCursor:Qt::PointingHandCursor);
    host_->setToolTip(item.tip.isEmpty()?QString():Qt::convertFromPlainText(item.tip));host_->update();
}
void Dashboard::leave(){
    lift({});
    const bool repaint=!scene_.hot.isEmpty()||!scene_.dragOver.isEmpty();
    scene_.hot.clear();scene_.dragOver.clear();host_->setToolTip({});host_->unsetCursor();
    if(repaint)host_->update();
}
void Dashboard::cancel(){
    scene_.pressed.clear();scene_.dragOver.clear();pressedRow_.reset();
}
void Dashboard::press(QPointF where){
    cancel();scene_.pressed=at(where).id;pressedAgent_=scene_.activeAgent();
    if(auto* row=target(scene_,scene_.pressed))pressedRow_=row->key;
    host_->update();
}
void Dashboard::release(QPointF where){
    const auto before=scene_.pressed;
    const auto id=before.startsWith("move:")?destination(where):at(where).id;
    auto captured=pressedRow_;cancel();leave();move(where);host_->update();
    if(before.isEmpty()||id.isEmpty())return;
    if(before!=id){
        if(before.startsWith("move:")&&id.startsWith("move:")){
            QString order=rail::Options::tiles(scene_.options.widgets);
            const auto from=order.indexOf(before.mid(5)),to=order.indexOf(id.mid(5));
            if(from>=0&&to>=0){order.remove(from,1);order.insert(to,before.mid(5));arrange(rail::Options::unfold(order,scene_.options.widgets));}
        }
        return;
    }
    if(auto* r=target(scene_,id)){
        if(!captured||r->key!=*captured||!scene_.options.reads(id.front())||
           (!scene_.mixed()&&id.front()!=scene_.activeAgent()))return;
        const auto k=id.front();
        if(scene_.mixed())scene_.focused=k;
        scene_.writableView(k).primary=*captured;
        if(k!='c')chosen_.insert(k,captured->chat);
        else if(hooks_.selected)hooks_.selected(*captured);
        follow();if(gitActive_)checkRepo();return;
    }
    click(id);
}
void Dashboard::scroll(QPointF where,int direction){
    const auto id=at(where).id;
    if(id.startsWith("project:"))click(direction>0?"project-next":"project-prev");
    else if(id.startsWith("copy-port:"))click(direction>0?"port-next":"port-prev");
    else if(target(scene_,id)&&scene_.flights().size()>3)
        click(QString(scene_.mixed()?QChar('*'):id[0])+(direction>0?"-next":"-prev"));
    // Never reinterpret a wheel over another tool as a page or tab switch.
}
void Dashboard::selectAgent(QChar next){
    if(pressing()||(next!='*'&&(!rail::Options::agent(next)||!scene_.options.widgets.contains(next))))return;
    scene_.agentTab=next=='*'?QChar():next;scene_.focused={};scene_.projects=false;
    scene_.offsets.remove(next);scene_.projectFirst=0;scene_.projectDetail.clear();
    follow();
    if(gitActive_)checkRepo();
    leave();zones_.clear();host_->update();
}
void Dashboard::cycleAgent(int by){
    const auto tabs=rail::Options::agents(scene_.options.widgets);
    if(tabs.size()<2||!by||pressing())return;
    const int n=int(tabs.size());
    selectAgent(tabs.at((tabs.indexOf(scene_.activeAgent())+by%n+n)%n));
}
void Dashboard::arrange(const QString& order){
    if(!hooks_.arrange||order==scene_.options.widgets||!rail::Options::validWidgets(order))return;
    const auto error=hooks_.arrange(order);
    if(!error.isEmpty())say(error);
}
void Dashboard::edit(){
    if(editor_){present(editor_);return;}
    if(!hooks_.arrange)return;
    auto order=scene_.options.widgets;
    editor_=board::editor(host_,order,[this,order](QString next){
        if(scene_.options.widgets!=order)return QStringLiteral("排列已变化，请重新打开组件设置。");
        return hooks_.arrange(next);
    });
    present(editor_);
}
void Dashboard::syncTranslator(){
    if(!translations_)return;
    const auto& s=*translations_;
    scene_.ai=s.ai;scene_.toChinese=s.target.startsWith("zh");
    scene_.sourceName=translation::languageName(s.source);
    scene_.targetName=translation::languageName(s.target);
    scene_.keyHint=s.hotkeys&&s.shortcutError.isEmpty()?s.shortcuts.join(" / "):QString{};
    host_->update();
}
void Dashboard::openTranslator(translation::Action action,QString text){
    if(!translations_||!translations_->enabled())return;
    if(!translate_){
        translate_=board::translator(host_,scene_.toChinese,scene_.ai,[this](bool,bool){syncTranslator();},translations_.get());
        connect(translate_,&QDialog::finished,this,[this]{syncTranslator();});
    }
    if(translations_->docked&&expanded_&&hooks_.collapse)hooks_.collapse();
    if(action!=translation::Action::Snip)present(translate_);
    translation::invoke(translate_,action,std::move(text));
}
void Dashboard::click(const QString& id){
    if(id.startsWith("tab:")){selectAgent(id.back());return;}
    if(id=="more"){if(hooks_.more)hooks_.more();return;}
    if(id=="sessions"||id=="costs"){showHistory({},id=="costs");return;}
    if(id.startsWith("session:")){showHistory(id.mid(8));return;}
    if(id=="ports-refresh"){checkPorts();return;}
    if(id.startsWith("copy-port:")){
        if(!visibleWidgets().contains('p'))return;
        for(const auto& port:std::as_const(scene_.ports.rows)){
            if(id.mid(10)!=port.key())continue;
            QGuiApplication::clipboard()->setText(port.address());
            say(QStringLiteral("已复制 ")+port.address());return;
        }
        say(QStringLiteral("端口已关闭"));return;
    }
    if(id=="swap"||id=="ai"||id=="machine"){
        if(translate_&&translate_->isVisible()){
            if(auto* button=translate_->findChild<QPushButton*>(id))button->click();
            present(translate_);return;
        }
        if(!translations_)return;
        auto& s=*translations_;
        if(id=="swap"){
            const auto previous=s.source;
            s.source=s.target;s.target=previous=="auto"?(s.source=="en"?"zh-CN":"en"):previous;
        }else s.ai=id=="ai";
        s.deferSave();syncTranslator();return;
    }
    if(id.startsWith("project:")||id.startsWith("usage-back")){
        if(pressedAgent_!=scene_.activeAgent()||!scene_.projects)return;
        const auto key=id.mid(8);
        scene_.projectDetail.clear();
        if(id.startsWith("project:")){
            for(const auto& group:rail::projectUsage(scene_.view(pressedAgent_))){
                if(group.id==key){scene_.projectDetail=key;break;}
            }
        }
        zones_.clear();host_->update();return;
    }
    if(id=="usage"){
        if(pressedAgent_!=scene_.activeAgent())return;
        if(scene_.mixed()&&!scene_.projects)scene_.focused=scene_.activeAgent();
        scene_.projects=!scene_.projects;scene_.projectFirst=0;scene_.projectDetail.clear();
        zones_.clear();host_->update();return;
    }
    if(id=="collapse"||id.startsWith("fold:")){if(hooks_.collapse)hooks_.collapse();return;}
    if(id=="lock"){scene_.locked=!scene_.locked;host_->update();return;}
    if(id=="manage"){edit();return;}
    if(id.startsWith("settings")){if(hooks_.settings)hooks_.settings();return;}
    if(id=="git-auto"){manual_.clear();scene_.manualGit=false;checkRepo(true);return;}
    if(id=="git-pick"){chooseRepo();return;}
    if(id=="git-refresh"){checkRepo(true);return;}
    if(id=="translate"||id=="translation-input"||id=="translation-output"||id=="translate-paste"||id=="translate-snip"){
        openTranslator(id=="translate-paste"?translation::Action::Paste:id=="translate-snip"?translation::Action::Snip:
                       translation::Action::Open);return;
    }
    const int delta=id.endsWith("-prev")?-1:1;
    if(id=="project-next"||id=="project-prev"){
        const int count=int(rail::projectUsage(scene_.view(scene_.activeAgent())).size());
        scene_.projectFirst=qBound(0,scene_.projectFirst+delta,qMax(0,count-3));
    }else if(id=="port-prev"||id=="port-next"){
        scene_.portFirst=qBound(0,scene_.portFirst+delta,qMax(0,int(scene_.ports.rows.size())-4));
    }else if(id.size()==6&&id[1]=='-'&&(id[0]=='*'||rail::Options::agent(id[0]))){
        auto& first=scene_.offsets[id[0]];
        const int count=int(scene_.flights().size());
        first=qBound(0,first+delta,qMax(0,count-3));
    }else if(id=="start"||id=="reset"||id.startsWith("mode")){
        auto& timer=scene_.timer;
        if(id.startsWith("mode")&&int(timer.mode)==id.mid(4).toInt())return;
        if(id=="start")timer.toggle(clock_.elapsed());
        else timer.reset(id=="reset"?timer.mode:static_cast<rail::Focus::Mode>(id.mid(4).toInt()));
        if(timer.running)focusTimer_.start();else focusTimer_.stop();
        onTimer();
    }
    host_->update();
}
} // namespace studio
