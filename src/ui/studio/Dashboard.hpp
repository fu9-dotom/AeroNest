#pragma once
#include "Frost.hpp"
#include "rail/Progress.hpp"
#include "rail/SessionCatalog.hpp"
#include "rail/Usage.hpp"
#include <QVariantAnimation>
#include "rail/Options.hpp"
#include "rail/Tools.hpp"
#include <QDialog>
#include <QElapsedTimer>
#include <QImage>
#include <functional>
#include <algorithm>
#include <QPointer>
#include <QTimer>
#include <map>
#include <tuple>

namespace studio {
namespace translation { class Session; enum class Action; }
struct WorkspaceHooks {
    std::function<QString(QString)> arrange;
    std::function<void()> settings,collapse;
    std::function<void(QString)> finished;
    std::function<void(const rail::Key&)> selected;
    QString layout;
    std::function<void()> more;
};

namespace board {
// A single sheet, never a pager. Reflow at narrow widths, with the same
// coordinate model used to paint, hit-test, and reserve the native window.
inline constexpr int height=228, stride=197, tileLimit=8;
inline int widthFor(int columns){return qMax(274,48+214*qBound(1,columns,tileLimit));}
inline int minimumWidth(int columns){return qMax(252,10+198*qBound(1,columns,tileLimit));}
inline int columnsFor(qreal width,int n){return qBound(1,int((width-10.)/198.),qMax(1,n));}
inline int heightFor(int n,int columns){return height+stride*((qMax(1,n)-1)/qMax(1,columns));}
inline int tileCount(const QString& order){return int(rail::Options::tiles(order).size());}
inline constexpr int compactWidth=78, pillHeight=36;
struct Layout {
    glass::Shape surface;
    qreal scale;
    qreal expandedHeight;
    int columns=1;
};
inline Layout layout(QSizeF size, int count, bool expanded, int percent=100) {
    const qreal zoom=percent/100.;
    if(!expanded){
        const auto ratio=qMin(zoom,qMin(size.width()/compactWidth,size.height()/pillHeight));
        return {{QRectF(QPointF(),size),size.height()/2.},ratio,size.height()};
    }
    // Short or high-DPI screens: choose the row count that keeps the text largest.
    // Use the whole available width; don't leave invisible margins over desktop icons.
    count=qBound(1,count,tileLimit);
    int columns=columnsFor(size.width()/zoom,count);
    qreal ratio=0.;
    for(int n=columns;n<=count;++n){
        const auto scale=qMin(zoom,qMin(size.width()/minimumWidth(n),size.height()/heightFor(count,n)));
        if(scale>ratio){columns=n;ratio=scale;}
        if(ratio>=zoom)break;
    }
    const auto needed=qreal(heightFor(count,columns));
    return {{{0,0,size.width(),needed*ratio},24.*ratio},ratio,needed,columns};
}
QString label(QChar widget);
QColor accent(QChar widget);
void symbol(QPainter&,QChar id,QPointF center,QColor tint,qreal factor=1.);
inline QRect centered(QRect screen,QRect work,int count,bool expanded,bool avoid,int percent=100){
    // Coordinates are logical pixels on the current monitor, including negative origins.
    if(work.isEmpty())return {};
    const int gap=avoid?44:10;
    const auto zoom=percent/100.;
    const int compactHeight=qRound(pillHeight*zoom);
    const int width=qMin(work.width(),qRound((expanded?widthFor(count):compactWidth)*zoom));
    const int top=work.y()+qMin(qMax(work.height()-compactHeight,0),gap);
    const int room=work.bottom()+1-top;
    const int frameHeight=expanded?qCeil(layout({qreal(width),qreal(room)},count,true,percent).surface.box.height()):compactHeight;
    const int left=qBound(work.left(),screen.x()+(screen.width()-width)/2,work.right()+1-width);
    return {left,top,width,qMin(frameHeight,room)};
}
// Identical mask for native blur and painted material throughout a transition.
inline glass::Shape outline(QSizeF size, QSizeF pill, const Layout& panel, qreal mix){
    if(mix>=1.)return panel.surface;
    const qreal r=pill.height()/2.;
    return {QRectF(QPointF(),size),r+(panel.surface.radius-r)*mix};
}
struct Zone {QRectF box;QString id,tip;};
inline int priority(const rail::Row& r){
    if(rail::waiting(r.state)||r.state==rail::State::Hint)return 4;
    if(r.state==rail::State::Running||r.state==rail::State::Submitted)return 3;
    if(r.state==rail::State::Failed||r.state==rail::State::Interrupted)return 2;
    return 1;
}
struct Flight {QChar agent;int index;};
struct Scene {
    rail::Options options;
    rail::View codex,claude;
    bool claudeAvailable=false,locked=false,manualGit=false,checking=false,projects=false;
    QHash<QChar,rail::View> others;
    QHash<QChar,int> offsets;
    QSet<QChar> available;
    rail::View& writableView(QChar k){
        if(k=='c')return codex;
        if(k=='a')return claude;
        return others[k];
    }
    const rail::View& view(QChar k) const{
        if(k=='c')return codex;
        if(k=='a')return claude;
        static const rail::View empty;
        const auto it=others.constFind(k);
        return it==others.cend()?empty:it.value();
    }
    bool ready(QChar k)const{return k=='c'||(k=='a'?claudeAvailable:available.contains(k));}
    int offset(QChar k)const{return offsets.value(k);}
    int projectFirst=0;
    QString projectDetail;
    rail::Repo repo;
    rail::Metrics system;
    rail::DevPorts ports;
    int portFirst=0;
    bool checkingPorts=false,checkingHistory=false,historyUnavailable=false;
    QHash<QChar,qreal> lift;
    rail::History sessions;
    rail::Row meteredQuota;  // Validated local meter result; never persisted.
    qint64 utc=0;
    rail::Focus timer;
    QChar automatic;
    QString sourceName=QStringLiteral("自动检测"),targetName=QStringLiteral("简体中文"),keyHint;
    bool toChinese=true,ai=false;
    QChar agentTab;  // An explicit choice stays selected across background updates.
    QChar focused;
    bool mixed() const {
        return agentTab.isNull()&&rail::Options::agents(options.widgets).size()>1;
    }
    QVector<Flight> flights() const;
    // The compact display follows urgent work without switching the user's
    // filter or modifying any provider's selected session.
    Flight spotlight() const;
    bool precedes(Flight,Flight) const;
    QChar activeAgent() const{
        const auto tabs=rail::Options::agents(options.widgets);
        if(tabs.contains(agentTab))return agentTab;
        if(tabs.contains(focused)&&!view(focused).rows.isEmpty())return focused;
        if(tabs.contains(automatic))return automatic;
        if(codex.primary&&tabs.contains('c'))return 'c';
        return tabs.isEmpty()?QChar{}:tabs.front();
    }
    qint64 now=0;
    QString hot,pressed,notice,dragOver;
};
QVector<Zone> draw(QPainter&,QSizeF,const Scene&,bool expanded,qreal phase,bool solid=false,
                   QHash<QChar,QRectF>* tiles=nullptr);
void morph(QPainter&,const Scene&,QSizeF size,QSizeF pill,QSizeF panel,qreal mix,qreal phase,bool solid);
void preview(QPainter&,QRectF,const QString& order,qreal phase,
             const QImage& backdrop={},QRectF scene={},QString tint="#101d33",int transparency=32,int percent=100,QSize viewport={});
struct Library {
    QString providers;
    std::function<void()> reload,settings;
    std::shared_ptr<rail::UsageCache> usage;
    std::function<void(const rail::Row&)> onQuota;
};
QDialog* history(QWidget* host,Library);
void updateHistory(QDialog*,const rail::History&,qint64 now,bool loading,const rail::Row& quota={},bool unavailable=false);
void focusHistory(QDialog*,const QString& identity,bool costs=false);
QDialog* editor(QWidget* host,const QString& order,std::function<QString(QString)> save);
QDialog* translator(QWidget* host,bool toChinese=true,bool ai=false,
                     std::function<void(bool,bool)> changed={},translation::Session* prefs=nullptr);
} // namespace board

class Dashboard final : public QObject {
public:
    Dashboard(QWidget* host,WorkspaceHooks hooks);
    ~Dashboard() override;
    void apply(const rail::Options&);
    void appearance(const rail::Options& o){
        scene_.options.tint=o.tint;scene_.options.transparency=o.transparency;
    }
    void display(const rail::Options& o){scene_.options.scalePercent=o.scalePercent;}
    void paintTransition(QPainter& p,QSizeF size,QSizeF pill,QSizeF panel,qreal mix,qreal phase,bool solid){
        board::morph(p,scene_,size,pill,panel,mix,phase,solid);
    }
    void setView(const rail::View&);
    void visibility(bool visible,bool expanded,bool paused);
    void paint(QPainter&,QSizeF,qreal phase,bool solid=false);
    void move(QPointF);
    void press(QPointF);
    void release(QPointF);
    void cancel();
    void cycleAgent(int direction);
    void scroll(QPointF,int direction);
    void edit();
    void motion(bool on);
    void command(const QString& action){click(action);}
    void leave();
    int tileCount() const{return board::tileCount(scene_.options.widgets);}
    int width() const{return board::widthFor(tileCount());}
    QChar agent() const{return scene_.activeAgent();}
    bool editing() const{return (history_&&history_->isVisible())||(editor_&&editor_->isVisible())||(translate_&&translate_->isVisible())||(picker_&&picker_->isVisible());}
    bool pressing()const{return !scene_.pressed.isEmpty();}
    bool locked()const{return scene_.locked;}
    bool running()const{return scene_.view(scene_.activeAgent()).running>0;}
    bool animationNeeded() const;
    bool pollingClaude() const{return readers_.count('a')>0;}
    bool polling(QChar id)const{return readers_.count(id)>0;}
    bool sampling() const{return metricsTimer_.isActive();}
    bool samplingPorts() const{return portsTimer_.isActive();}
    bool samplingHistory() const{return historyTimer_.isActive();}
    QString visibleWidgets() const;
private:
    void resync();
    void say(QString text);
    void click(const QString& id);
    void openTranslator(translation::Action action,QString text={});
    void syncTranslator();
    void chooseRepo();
    void checkRepo(bool force=false);
    void follow();
    void sample();
    void checkPorts();
    void stopHistory();
    void readHistory();
    void mergeHistory();
    void showHistory(const QString& identity={},bool costs=false);
    QString historyProviders() const;
    void onTimer();
    void arrange(const QString& order);
    board::Zone at(QPointF) const;
    QWidget* host_;
    WorkspaceHooks hooks_;
    board::Scene scene_;
    QVector<board::Zone> zones_;
    QHash<QChar,QRectF> bounds_;
    void lift(QChar tile);
    QVariantAnimation liftAnim_;
    QHash<QChar,qreal> from_;
    QChar hovered_;
    bool motion_=true;
    std::shared_ptr<rail::UsageCache> usage_;
    QElapsedTimer clock_;
    QTimer metricsTimer_,gitTimer_,focusTimer_,banner_,portsTimer_,historyTimer_;
    quint64 portsGeneration_=0;
    bool portsPending_=false;
    std::shared_ptr<std::atomic_bool> historyCancel_;
    rail::History older_;
    qint64 refreshed_=-1;
    QPointer<QDialog> history_;
    qint64 last_=-1;
    bool samplingPending_=false;
    quint64 sampleGeneration_=0;
    void selectAgent(QChar id);
    QString destination(QPointF)const;
    rail::Counters counters_;
    QPointer<QDialog> editor_,translate_,picker_;
    std::unique_ptr<translation::Session> translations_;
    std::map<QChar,std::unique_ptr<rail::ProgressPoller>> readers_;
    QHash<QChar,QString> chosen_;
    std::optional<rail::Key> pressedRow_;
    QChar pressedAgent_;
    QString manual_,watch_;
    quint64 generation_=0;
    bool visible_=false,expanded_=false,paused_=false,gitActive_=false;
};
} // namespace studio
