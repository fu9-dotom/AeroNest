#include "Dashboard.hpp"
#include "ExchangeGlyph.hpp"
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QDateTime>
#include <QFileInfo>
#include <cmath>
#include <algorithm>

namespace studio::board {
QString label(QChar c){
    switch(c.unicode()){
    case 'c':return QStringLiteral("Codex");
    case 'a':return QStringLiteral("Claude Code");
    case 'i':return QStringLiteral("Antigravity");
    case 'h':return QStringLiteral("Hermes");
    case 'd':return QStringLiteral("DeepSeek Harness");
    case 'g':return QStringLiteral("Git");
    case 's':return QStringLiteral("系统");
    case 't':return QStringLiteral("翻译");
    case 'f':return QStringLiteral("专注计时");
    case 'm':return QStringLiteral("AI 编队");
    case 'r':return QStringLiteral("会话");
    case 'b':return QStringLiteral("配额与费用");
    case 'p':return QStringLiteral("端口");
    default:return {};
    }
}
namespace {
const QColor ink("#f8faff"),muted("#d1dcef"),dim("#b4c3dc"),blue("#8bd5ff"),mint("#71f0ca"),
    orange("#ffb48f"),gold("#ffd385"),iris("#c7c5ff"),pink("#ffa5b0");
const auto strong=QFont::DemiBold;
const int mid=Qt::AlignHCenter,right=Qt::AlignRight;
void plate(QPainter& p,QRectF r,double radius,QBrush fill,QColor edge=Qt::transparent){
    p.setPen(edge.alpha()?QPen(edge,.95):QPen(Qt::NoPen));p.setBrush(fill);p.drawRoundedRect(r,radius,radius);
}
void labelAt(QPainter& p,QRectF rect,const QString& value,int px,QColor colour,
             QFont::Weight weight=QFont::Normal,int align=Qt::AlignLeft){
    if(rect.width()<3)return;
    const auto normalized=value.simplified();
    const bool latin=std::all_of(normalized.cbegin(),normalized.cend(),[](QChar ch){return ch.unicode()<0x2e00;});
    QFont f(latin?QStringLiteral("Segoe UI"):QStringLiteral("Microsoft YaHei UI"));
    f.setPixelSize(px);f.setWeight(weight);p.setFont(f);p.setPen(colour);
    p.drawText(rect,Qt::AlignVCenter|Qt::TextSingleLine|align,p.fontMetrics().elidedText(
        normalized,Qt::ElideRight,qFloor(rect.width())));
}
void point(QPainter& p,QPointF c,qreal radius,QColor colour){
    p.setPen(Qt::NoPen);p.setBrush(colour);p.drawEllipse(c,radius,radius);
}
// Keep the vendor artwork intact. Each rendered size is cached in Qt's bounded
// pixmap cache, not re-opened or resampled on every pulse of the status dot.
void brand(QPainter& p,QChar k){
    const char* file=nullptr;
    switch(k.unicode()){
    case 'c':file="openai.png";break;
    case 'a':file="claude.png";break;
    case 'i':file="antigravity.png";break;
    case 'h':file="hermes.png";break;
    case 'd':file="deepseek.ico";break;
    default:return;
    }
    const auto tr=p.deviceTransform();
    // The 716px Blossom artwork has 180px transparent margins; match the
    // visible mark, not its artboard, to its neighbours.
    const qreal side=k=='c'?32.:k=='i'?19.:k=='h'?15.:16.;
    const int px=qBound(8,qRound(side*std::hypot(tr.m11(),tr.m12())),128);
    const QString key=QStringLiteral("aeronest.agent.%1.%2").arg(k).arg(px);
    QPixmap logo;
    if(!QPixmapCache::find(key,&logo)){
        const QImage src(QStringLiteral(":/studio/agents/")+QLatin1String(file));
        if(src.isNull()){
            labelAt(p,{-9,-9,18,18},QString(k.toUpper()),12,ink,strong,mid);
            return;
        }
        logo=QPixmap::fromImage(src.scaled(px,px,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        QPixmapCache::insert(key,logo);
    }
    const auto extent=QSizeF(logo.size()).scaled(side,side,Qt::KeepAspectRatio);
    const QRectF box(QPointF(-extent.width()/2,-extent.height()/2),extent);
    if(k=='d')point(p,{0,0},9.2,QColor("#f3f7ff"));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawPixmap(box,logo,QRectF(logo.rect()));
}
void glyph(QPainter& p,const QString& what,QPointF at,QColor color,double scale=1.){
    p.save();p.translate(at);p.scale(scale,scale);
    p.setPen(QPen(color,1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::NoBrush);
    const auto stroke=[&](qreal x,qreal y,qreal a,qreal b){p.drawLine(QPointF(x,y),QPointF(a,b));};
    const auto rect=[&](qreal x,qreal y,qreal w,qreal h,qreal r){p.drawRoundedRect(QRectF(x,y,w,h),r,r);};
    const auto ring=[&](qreal x,qreal y,qreal r){p.drawEllipse(QPointF(x,y),r,r);};
    if(what=="*"){
        for(int i:{-1,1})for(int j:{-1,1})rect(4.*i-2.5,4.*j-2.5,5,5,1.2);
    }else if(what=="chart"){
        stroke(-6,5,-6,1);stroke(-1.5,5,-1.5,-5);stroke(3,5,3,-1);stroke(7.5,5,7.5,-7);
    }else if(what=="b"){
        stroke(-8,0,-5,0);stroke(-5,0,-2,-6);stroke(-2,-6,1,6);stroke(1,6,4,-2);
        stroke(4,-2,6,0);stroke(6,0,8,0);
    }else if(what=="r"){
        QPainterPath b;b.moveTo(-5,-6);b.lineTo(5,-6);b.quadTo(7,-6,7,-4);b.lineTo(7,2);
        b.quadTo(7,4,5,4);b.lineTo(-1,4);b.lineTo(-5,7);b.lineTo(-5,4);
        b.quadTo(-7,4,-7,2);b.lineTo(-7,-4);b.quadTo(-7,-6,-5,-6);p.drawPath(b);
        stroke(-3,-2,3,-2);stroke(-3,1,0,1);
    }else if(what=="p"){
        rect(-7,-5.7,14,11.4,2);stroke(-4,1,-4,-1);stroke(0,1,0,-1);stroke(4,1,4,-1);
    }else if(what=="copy"){
        rect(-3,-3,10,11,2);QPainterPath x;x.moveTo(-3,4);x.lineTo(-5,4);x.quadTo(-7,4,-7,2);
        x.lineTo(-7,-5);x.quadTo(-7,-7,-5,-7);x.lineTo(1,-7);x.quadTo(3,-7,3,-5);x.lineTo(3,-3);p.drawPath(x);
    }else if(what.size()==1&&rail::Options::agent(what[0])){
        brand(p,what[0]);
    }else if(what=="g"){
        ring(-5,-5,2.1);ring(-5,5,2.1);ring(5,-5,2.1);stroke(-5,-3,-5,3);
        QPainterPath a;a.moveTo(5,-3);a.cubicTo(5,3,-2,-1,-4,3);p.drawPath(a);
    }else if(what=="cpu"||what=="s"){
        rect(-5.4,-5.4,10.8,10.8,2);rect(-2.3,-2.3,4.6,4.6,.6);
        for(int i=0;i<4;++i){for(int x:{-3,0,3})stroke(x,-6,x,-7.7);p.rotate(90);}
    }else if(what=="memory"){
        rect(-8,-4.8,16,9.5,1.7);
        for(int x:{-5,-2,1,4}){stroke(x,-1.5,x,1);stroke(x,5,x,6.7);}
    }else if(what=="down"||what=="up"){
        if(what=="down")p.rotate(180);stroke(0,7,0,-7);stroke(-5,-2,0,-7);stroke(0,-7,5,-2);
    }else if(what=="t"){
        rect(-6,-6,12,14,2);p.setBrush(QColor("#41477d"));rect(-2.8,-8,5.6,3,1.3);
        stroke(-2.5,1,3,1);stroke(.5,-1.6,3,1);stroke(.5,3.6,3,1);
    }else if(what=="pop"){
        stroke(-5,5,5,-5);stroke(-3,-5,5,-5);stroke(5,-5,5,3);
    }else if(what=="crop"){
        for(int i=0;i<4;++i){stroke(-7,-3,-7,-7);stroke(-7,-7,-3,-7);p.rotate(90);}
        stroke(-6,0,6,0);
    }else if(what=="f"){
        ring(0,1,6.5);stroke(0,-2,0,1);stroke(0,1,2,2);stroke(-2,-8,2,-8);stroke(5,-4,6.7,-5.7);
    }else if(what=="lock"||what=="free"){
        rect(-5.5,-1.5,11,8.4,2);
        p.drawArc(QRectF(-3.6,-7,7.2,7.2),0,180*16);stroke(-3.6,-3.5,-3.6,-1.5);
        if(what=="lock")stroke(3.6,-3.5,3.6,-1.5);stroke(0,2,0,3.4);
    }else if(what=="left"||what=="right"||what=="fold"||what=="expand"){
        p.rotate(what=="left"?-90:what=="right"?90:what=="expand"?180:0);
        stroke(-4,2,0,-2);stroke(0,-2,4,2);
    }else if(what=="add"){
        stroke(-5.5,0,5.5,0);stroke(0,-5.5,0,5.5);
    }else if(what=="more"){
        for(int i=-1;i<=1;++i)point(p,{i*5.,0},1.34,color);
    }else if(what=="refresh"){
        p.drawArc(QRectF(-6,-6,12,12),35*16,277*16);stroke(6,-7,5,-3);stroke(5,-3,1,-3);
    }else if(what=="find"){
        ring(-1.5,-1.5,5);stroke(2.5,2.5,6.5,6.5);
    }else if(what=="folder"){
        QPainterPath a;a.moveTo(-7,-5);a.lineTo(-2,-5);a.lineTo(.5,-3);a.lineTo(7,-3);a.lineTo(7,5);a.lineTo(-7,5);a.closeSubpath();p.drawPath(a);
    }else if(what=="switch"){
        stroke(-6,-3,5,-3);stroke(5,-3,2,-6);stroke(6,3,-5,3);stroke(-5,3,-2,6);
    }else if(what=="wave"){
        for(int i=-2;i<=2;++i){double h=i==-1?5:i==1?3.6:i==0?7:1.6;stroke(i*3.2,-h,i*3.2,h);}
    }
    p.restore();
}
void meter(QPainter& p,QRectF r,int pc,QColor color){
    plate(p,r,r.height()/2,QColor(159,188,240,49));if(pc<=0)return;
    r.setWidth(qMax(r.height(),r.width()*qMin(100,pc)/100.));plate(p,r,r.height()/2,color);
}
QString percent(int n){return n<0?QStringLiteral("—"):QString::number(n)+"%";}
QString tokens(qint64 n){
    if(n<0)return QStringLiteral("—");
    if(n<1000)return QString::number(n);
    return n<1000000?QString::number(n/1000.,'f',1)+"k":QString::number(n/1000000.,'f',2)+"M";
}
QString span(int n){
    if(n<=0)return QStringLiteral("窗口");
    if(n%1440==0)return QStringLiteral("%1 天").arg(n/1440);
    if(n%60==0)return QStringLiteral("%1 小时").arg(n/60);
    return QStringLiteral("%1 分钟").arg(n);
}
QColor colorFor(const rail::Row& r){
    using S=rail::State;
    if(rail::waiting(r.state)||r.state==S::Hint)return QColor("#ffcb51");
    if(r.state==S::Running&&r.activity==rail::Activity::Thinking)return QColor("#c5a6ff");
    if(r.state==S::Failed||r.state==S::Interrupted)return pink;
    if(r.state==S::Done)return mint;
    return r.state==S::Unknown?muted:blue;
}
QString status(const rail::Row& r){
    using S=rail::State;using A=rail::Activity;
    switch(r.state){
    case S::Running:
        switch(r.activity){
        case A::Editing:return QStringLiteral("编辑中");
        case A::Thinking:return QStringLiteral("思考中");
        case A::Tool:case A::Command:return QStringLiteral("执行中");
        case A::Compacting:return QStringLiteral("压缩中");
        default:return QStringLiteral("运行中");}
    case S::Input:return QStringLiteral("待输入");
    case S::Approval:return QStringLiteral("待确认");
    case S::Hint:return QStringLiteral("有提示");
    case S::Done:return QStringLiteral("已完成");
    case S::Failed:return QStringLiteral("失败");
    case S::Interrupted:return QStringLiteral("已中断");
    case S::Submitted:return QStringLiteral("已提交");
    case S::Checking:return QStringLiteral("确认中");
    default:return QStringLiteral("未知");
    }
}
const rail::Row* primary(const rail::View& v){return v.primary?v.find(*v.primary):nullptr;}
const rail::Row* quotaRow(const rail::View& v){
    const rail::Row* result=nullptr;
    for(const auto& r:v.rows)if((r.primaryLeft>=0||r.secondaryLeft>=0)&&
         (!result||result->limitsAt<r.limitsAt))result=&r;
    return result;
}
QString elapsed(const rail::Row& r,qint64 now){
    if(!r.since||now<*r.since||rail::terminal(r.state))return {};
    auto s=(now-*r.since)/1000;
    return QStringLiteral("%1:%2").arg(s/60,2,10,QLatin1Char('0')).arg(s%60,2,10,QLatin1Char('0'));
}
struct Canvas {
    QPainter& p;const Scene& s;double phase;
    QVector<Zone> zones;
    QPointF corner;
    QHash<QChar,QRectF>* tiles=nullptr;
    double w=0.;
    bool zone(const QRectF& r,const QString& id,const QString& tip={}){
        zones.append(Zone{r.translated(corner),id,tip});return s.hot==id;
    }
    void icon(QPointF at,QString name,QString id,QString tip,QColor col=muted,bool on=false,double px=24){
        const QRectF r(at.x()-px/2,at.y()-px/2,px,px);
        const bool hot=zone(r,id,tip);
        if(hot||on||s.pressed==id)plate(p,r,px*.38,QColor(142,177,245,s.pressed==id?88:hot?62:36));
        glyph(p,name,at,hot?ink:col,.97);
    }
    void action(QRectF r,const QString& title,const QString& id,QColor hue=blue,const QString& tip={}){
        bool hot=zone(r,id,tip.isEmpty()?title:tip);
        QColor bg=hue;bg.setAlpha(s.pressed==id?85:hot?66:31);
        plate(p,r,9,bg);labelAt(p,r,title,12,hot?ink:hue,strong,mid);
    }
    void tile(QPointF origin,double width,QChar kind){
        const QString tag(kind);
        const QChar shown=kind=='m'?s.activeAgent():kind;
        w=width;corner=origin;p.save();p.translate(corner);
        const bool target=s.dragOver==tag;
        const QRectF r(0,0,w,187);
        if(tiles)tiles->insert(kind,r.translated(origin));
        const auto hue=accent(shown);
        const auto lift=target?0.:s.lift.value(kind);
        if(lift>0){
            plate(p,r.translated(0,2),18,QColor(2,9,22,qRound(47*lift)));
            p.translate(0,-2.5*lift);
        }
        glass::tile(p,r,target);
        if(lift>0){
            QColor light=hue,edge=hue;light.setAlpha(qRound(32*lift));edge.setAlpha(qRound(125*lift));
            QLinearGradient fill(r.topLeft(),r.bottomRight());fill.setColorAt(0,light);
            fill.setColorAt(1,QColor(185,219,255,qRound(8*lift)));
            plate(p,r.adjusted(.5,.5,-.5,-.5),18,fill,edge);
        }
        const bool group=kind=='m'&&s.mixed()&&!s.projects;
        const auto title=group?label('m'):shown=='d'?QStringLiteral("DSH"):shown=='a'&&w<245?QStringLiteral("Claude"):
            shown=='i'&&w<245?QStringLiteral("反重力"):label(shown);
        const double rightEdge=kind=='p'?w-55:kind=='g'?w-82:kind=='f'?w-56:w-31;
        const bool hot=zone({6,2,rightEdge-6,31},"move:"+tag,QStringLiteral("拖动排序 · ")+title);
        if(kind!='m')glyph(p,QString(shown),{21,19},hue,1.);
        const double left=kind=='m'?13.:35.;
        const double reserved=kind=='m'?116.:kind=='t'?124.:kind=='g'?84.:kind=='f'||kind=='p'?62.:35.;
        labelAt(p,{left,4,w-left-reserved,29},title,w<210?13:14,hot?hue:ink,strong);
        icon({w-17,19},"fold","fold:"+tag,QStringLiteral("收起  ·  Esc"),dim,false,22);
        if(hot)for(int j=0;j<3;++j)point(p,{12.+4*j,5},1,hue);
        if(kind=='m')agent(shown);
        if(kind=='r')recent();
        if(kind=='b')budget();
        if(kind=='p')ports();
        if(kind=='g')git();
        if(kind=='s')system();
        if(kind=='t')translate();
        if(kind=='f')focus();
        p.restore();corner={};
    }
    void agent(QChar provider){
        const auto& view=s.view(provider);
        const auto tabs=rail::Options::agents(s.options.widgets);
        const bool mixed=s.mixed();
        const bool enabled=mixed?std::any_of(tabs.cbegin(),tabs.cend(),[&](auto k){return s.options.reads(k);}):s.options.reads(provider);
        const auto hue=accent(provider);
        const auto* main=primary(view);
        const bool projects=s.projects&&enabled&&!view.rows.isEmpty();
        const auto groups=projects?rail::projectUsage(view):QVector<rail::ProjectUsage>{};
        const auto selectedProject=std::find_if(groups.cbegin(),groups.cend(),
            [&](const auto& g){return g.id==s.projectDetail;});
        const bool inspecting=projects&&selectedProject!=groups.cend();
        const auto rows=projects?QVector<Flight>{}:s.flights();
        const int count=inspecting?1:projects?int(groups.size()):int(rows.size());
        const QChar filter=mixed?QChar('*'):provider;
        const int first=qBound(0,projects?s.projectFirst:s.offset(filter),qMax(0,count-3));
        const bool context=!projects&&main&&main->contextPercent>=0;
        const auto caption=projects?QStringLiteral("%1 个项目").arg(groups.size()):
            context?QStringLiteral("上下文 ")+percent(main->contextPercent):
            count?QStringLiteral("%1 项").arg(count):QString{};
        labelAt(p,{w-115,4,82,29},caption,12,context?(main->contextPercent>=75?QColor("#ffcb51"):hue):muted,strong,right);
        if(!enabled||(!projects&&rows.isEmpty())){
            labelAt(p,{8,54,w-16,24},enabled?QStringLiteral("暂无活跃会话"):QStringLiteral("未接入 Agent"),14,ink,strong,mid);
            action({(w-94)/2,93,94,28},enabled?QStringLiteral("接入设置"):QStringLiteral("去设置"),"settings:"+QString(provider),hue);
        }else{
            if(inspecting){
                const auto& g=*selectedProject;
                const QRectF back(9,35,w-18,23);
                if(zone(back,"usage-back",QStringLiteral("返回项目列表")+(g.folder.isEmpty()?QString{}:"\n"+g.folder)))
                    plate(p,back,6,QColor(175,200,244,28));
                glyph(p,"left",{20,46.5},hue,.83);
                labelAt(p,{31,35,w-112,23},g.name,12,ink,strong);
                labelAt(p,{w-83,35,69,23},g.measured?(g.partial?QStringLiteral("≥"):QString{})+tokens(g.tokens):
                    QStringLiteral("—"),13,hue,strong,right);
                const double cell=(w-26.)/3.;
                for(int index=0;index<3;index++){
                    const auto box=QRectF(10+index*(cell+3),60,cell,44);
                    const auto title=index==0?QStringLiteral("输入"):index==1?QStringLiteral("缓存命中"):QStringLiteral("输出");
                    const auto value=index==0?g.input:index==1?g.cached:g.output;
                    const auto known=index==1?g.cacheCounts:g.splits;
                    const auto prefix=known<g.sessions?QStringLiteral("≥"):QString{};
                    auto tip=known?title+" "+prefix+QString::number(value)+" tokens":QStringLiteral("数据源未报告此项");
                    if(index==1)tip+=QStringLiteral("\n缓存命中已计入输入，不再相加。");
                    if(zone(box,"usage-back:"+QString::number(index),tip+QStringLiteral("\n点击返回项目列表")))plate(p,box,8,QColor(141,164,232,35));
                    else plate(p,box,8,QColor(141,164,232,22));
                    labelAt(p,box.adjusted(1,1,-1,-23),title,10,muted,QFont::Normal,mid);
                    labelAt(p,box.adjusted(1,18,-1,-1),known?prefix+tokens(value):QStringLiteral("—"),12,
                        index==1?mint:ink,strong,mid);
                }
            }else if(projects){
                if(groups.isEmpty())labelAt(p,{8,39,w-16,63},QStringLiteral("此来源未提供项目用量"),12,muted,QFont::Normal,mid);
                for(int i=0;i<3&&first+i<count;++i){
                    const auto& g=groups.at(first+i);
                    const double y=35.+i*24;
                    const auto key="project:"+g.id;
                    const QRectF box(8,y,w-16,23);
                    auto tip=g.name+QStringLiteral(" · %1 个活跃会话").arg(g.sessions);
                    if(!g.folder.isEmpty())tip+="\n"+g.folder;
                    tip+="\n"+(g.measured?(g.partial?QStringLiteral("已知部分："):QStringLiteral("会话累计："))+
                         QString::number(g.tokens)+" tokens":QStringLiteral("未报告 Token 用量"));
                    tip+=QStringLiteral("\n仅统计近 30 分钟内活跃的会话，非独立订阅额度。\n点击查看输入、缓存和输出。");
                    if(zone(box,key,tip))plate(p,box,6,QColor(175,200,244,24));
                    if(g.tokens&&groups.front().tokens>0){
                        const auto ratio=double(g.tokens)/groups.front().tokens;
                        plate(p,{12,y+2,qMax(5.,(w-24)*ratio),19},6,QColor(hue.red(),hue.green(),hue.blue(),34));
                    }
                    QString name=g.name;
                    if(!g.folder.isEmpty()&&std::count_if(groups.cbegin(),groups.cend(),[&](const auto& x){return x.name==g.name;})>1)
                        name=g.folder.section('/',-2);
                    labelAt(p,{18,y,w-99,23},name,12,ink,QFont::Medium);
                    const auto amount=g.measured?(g.partial?QStringLiteral("≥"):QString{})+tokens(g.tokens):QStringLiteral("—");
                    labelAt(p,{w-76,y,60,23},amount,12,hue,strong,right);
                }
            }else{
                for(int i=0;i<3&&first+i<count;++i){
                    const auto slot=rows.at(first+i);
                    const auto& source=s.view(slot.agent);
                    const auto& r=source.rows.at(slot.index);
                    const double y=35.+24*i;
                    const QRectF hit(8,y,w-16,23);
                    const auto id=QString(slot.agent)+":"+QString::number(slot.index);
                    auto tip=r.displayTitle()+" · "+status(r)+"\n"+label(slot.agent);
                    if(!r.project.isEmpty())tip+=QStringLiteral(" · ")+r.project;
                    if(!r.model.isEmpty())tip+=" · "+r.model;
                    if(r.sessionTokens>=0)tip+=QStringLiteral("\n会话累计 %1 tokens").arg(r.sessionTokens);
                    if(r.turnTokens>0)tip+=QStringLiteral("\n最近一次 %1 tokens").arg(r.turnTokens);
                    if(r.contextPercent>=0)tip+=QStringLiteral("\n上下文 ")+percent(r.contextPercent);
                    if(zone(hit,id,tip)||s.pressed==id)plate(p,hit,7,QColor(157,184,233,s.pressed==id?65:39));
                    else if(mixed&&main==&r)plate(p,hit,7,QColor(155,191,245,19));
                    const auto color=colorFor(r);
                    if(r.state==rail::State::Running)point(p,{16,y+11.5},4.6+phase,QColor(color.red(),color.green(),color.blue(),39));
                    point(p,{16,y+11.5},3.,color);
                    glyph(p,QString(slot.agent),{30,y+11.5},accent(slot.agent),.78);
                    labelAt(p,{42,y,w-101,23},r.displayTitle(),13,main==&r?ink:QColor("#e3edff"),strong);
                    labelAt(p,{w-56,y,43,23},status(r),12,color,strong,right);
                }
            }
            const auto when=main?elapsed(*main,view.nowMs):QString();
            const bool cache=main&&main->sessionInput>0&&main->sessionCached>=0&&main->sessionCached<=main->sessionInput;
            const auto* quota=quotaRow(view);
            // Report measured cache reuse. No guessed TTL, reset time or task percentage.
            const bool showCache=!projects&&cache&&(mixed||!quota);
            const bool singleLine=showCache||(!projects&&!quota);
            const auto usageTip=projects?QStringLiteral("返回会话"):
                label(provider)+QStringLiteral(" · 项目用量与账号额度");
            const auto cachePc=cache?qBound(0,qRound(100.*main->sessionCached/main->sessionInput),100):-1;
            const auto detail=inspecting?QStringLiteral("%1 个会话 · Token").arg(selectedProject->sessions):
                projects?QStringLiteral("项目用量"):
                showCache?QStringLiteral("缓存命中 ")+percent(cachePc):
                main&&main->sessionTokens>=0?QStringLiteral("%1 tokens").arg(tokens(main->sessionTokens)):
                main&&main->turnTokens>0?QStringLiteral("%1 tokens").arg(tokens(main->turnTokens)):
                main&&!main->model.isEmpty()?main->model:QStringLiteral("项目用量");
            if(singleLine){
                const bool hasGauge=showCache||context;
                const double y=hasGauge?116.:121.;
                auto hint=usageTip;
                if(main&&!projects)hint=main->displayTitle()+(when.isEmpty()?QString{}:QStringLiteral(" · 已用 ")+when)+"\n"+hint;
                if(showCache)hint+=QStringLiteral("\n缓存命中 %1 / %2 输入 tokens").arg(main->sessionCached).arg(main->sessionInput);
                const bool hit=zone({9,109,w-18,41},"usage",hint);
                if(hit)plate(p,{9,109,w-18,41},8,QColor(168,197,247,24));
                labelAt(p,{13,y,w-101,21},detail,12,muted,QFont::Medium);
                labelAt(p,{w-82,y,49,21},when,12,mint,strong,right);
                glyph(p,"chart",{w-20,y+10.5},hit?ink:dim,.83);
                if(hasGauge)meter(p,{13,142,w-26,3.2},showCache?cachePc:main->contextPercent,showCache?mint:hue);
            }else{
                labelAt(p,{13,106,w-80,19},!projects&&!when.isEmpty()?when:detail,11,muted);
                const QRectF sw(w-68,106,58,19);
                const auto over=zone(sw,"usage",usageTip);
                if(over)plate(p,sw,7,QColor(hue.red(),hue.green(),hue.blue(),46));
                labelAt(p,sw,projects?QStringLiteral("返回会话"):QStringLiteral("项目用量"),11,over?ink:hue,strong,mid);
            }
            if(quota&&!singleLine){
                const bool pair=quota->primaryLeft>=0&&quota->secondaryLeft>=0;
                const double cell=pair?(w-34.)/2.:w-26.;
                for(int i=0;i<2;++i){
                    const int left=i?quota->secondaryLeft:quota->primaryLeft;
                    const int minutes=i?quota->secondaryMinutes:quota->primaryMinutes;
                    const auto reset=i?quota->secondaryReset:quota->primaryReset;
                    if(left<0)continue;
                    const double x=13+(pair?i*(cell+8.):0.);
                    const auto tone=left<=15?pink:i?blue:mint;
                    const auto window=minutes>0?span(minutes):(i?QStringLiteral("长期"):QStringLiteral("短期"));
                    const auto legend=!pair?QStringLiteral("账号 · %1剩余").arg(window):
                        (projects&&cell>99?QStringLiteral("账号 "):QString{})+window+
                        (cell>99&&!projects?QStringLiteral("剩余"):QString{});
                    labelAt(p,{x,125,cell-31,17},legend,10,muted);
                    labelAt(p,{x+cell-32,125,32,17},percent(left),11,tone,strong,right);
                    meter(p,{x,143,cell,3},left,tone);
                    auto tip=window+QStringLiteral("账号额度剩余：")+percent(left);
                    if(reset>0)tip+=QStringLiteral(" · 重置 ")+QDateTime::fromSecsSinceEpoch(reset).toString("MM-dd HH:mm");
                    zone({x,125,cell,23},"reset-info:"+QString::number(i),tip);
                }
            }
        }
        QString choices=tabs;
        if(tabs.size()>1)choices.prepend('*');
        const double unit=qMin(36.,(w-(count>3?51.:16.))/qMax(1,int(choices.size())));
        const double diameter=qMin(26.,unit-2.);
        double x=(w-unit*choices.size())*.5;
        for(const auto k:choices){
            const bool all=k=='*';
            const auto& feed=s.view(k);
            const auto tone=all?ink:accent(k);
            const bool selected=all?mixed:(!mixed&&k==provider);
            const QPointF center{x+unit*.5,165.5};x+=unit;
            const QRectF box(center.x()-diameter*.5,center.y()-diameter*.5,diameter,diameter);
            const auto tip=all?QStringLiteral("全部 Agent"):label(k)+QStringLiteral(" · %1 个会话").arg(feed.rows.size());
            const bool hot=zone({center.x()-unit*.5,151.,unit,29.},"tab:"+QString(k),tip);
            auto bg=tone;bg.setAlpha(selected?40:hot?32:12);
            auto edge=tone;edge.setAlpha(selected?110:0);
            plate(p,box,diameter*.5,bg,edge);
            p.save();p.setOpacity(p.opacity()*(selected||hot||feed.waiting||feed.running?1.:.83));
            glyph(p,QString(k),center,tone,qMin(.93,diameter/23.));p.restore();
            if(!all&&(feed.waiting||feed.running)){
                const QPointF dot{box.right()-2.,box.top()+2.};
                point(p,dot,3.5,QColor("#1c2940"));point(p,dot,2.3,feed.waiting?gold:iris);
            }
        }
        if(count>3){
            const auto prefix=projects?QStringLiteral("project"):QString(filter);
            icon({14,165.5},"left",prefix+"-prev",QStringLiteral("上一项"),first?ink:dim,false,22);
            icon({w-14,165.5},"right",prefix+"-next",QStringLiteral("下一项"),first+3<count?ink:dim,false,22);
        }
    }
    void budget(){
        const auto* sample=quotaRow(s.codex);
        if(s.options.localProgress&&s.options.wantsCodex()&&s.meteredQuota.limitsAt>0&&
           (!sample||s.meteredQuota.limitsAt>sample->limitsAt))sample=&s.meteredQuota;
        const auto current=sample&&sample->limitsAt>0?rail::freshLimits(*sample,s.utc):rail::Row{};
        const auto* r=sample&&sample->limitsAt>0?&current:sample;
        if(!r||(r->primaryLeft<0&&r->secondaryLeft<0)){
            labelAt(p,{10,57,w-20,28},s.options.reads('c')?QStringLiteral("尚无配额记录"):
                QStringLiteral("暂无订阅配额"),13,muted,QFont::Medium,mid);
        }else{
            int n=0;
            for(int i=0;i<2;++i){
                const auto left=i?r->secondaryLeft:r->primaryLeft;
                if(left<0)continue;
                const int minutes=i?r->secondaryMinutes:r->primaryMinutes;
                const auto reset=i?r->secondaryReset:r->primaryReset;
                const auto window=minutes>0?span(minutes):(i?QStringLiteral("长期"):QStringLiteral("短期"));
                const auto y=39.+49*n++;
                const auto tone=left<=15?pink:i?blue:mint;
                labelAt(p,{14,y,w-74,22},window+QStringLiteral("剩余"),12,muted);
                labelAt(p,{w-59,y,45,22},percent(left),15,tone,strong,right);
                meter(p,{14,y+27,w-28,5},left,tone);
                if(reset>0)zone({12,y,w-24,36},"reset-info:b"+QString::number(i),
                    QStringLiteral("重置 ")+QDateTime::fromSecsSinceEpoch(reset).toString("MM-dd HH:mm"));
            }
        }
        action({10,146,w-20,30},QStringLiteral("查看用量与费用"),"costs",mint);
    }
    void recent(){
        const auto& items=s.sessions;
        const auto count=int(items.size());
        if(!count){
            bool enabled=false;
            for(auto id:rail::Options::agents(s.options.widgets))
                enabled|=s.options.reads(id)&&(id!='c'||s.options.localProgress);
            labelAt(p,{8,63,w-16,32},s.checkingHistory?QStringLiteral("读取中…"):
                    s.historyUnavailable?QStringLiteral("索引暂不可用"):enabled?
                    QStringLiteral("近 30 天无记录"):QStringLiteral("未开启本机记录"),13,muted,QFont::Medium,mid);
        }
        for(int j=0;j<qMin(count,2);++j){
            const auto& note=items.at(j);
            const auto y=35.+j*55.;
            const auto title=note.title.isEmpty()?QStringLiteral("未命名会话"):note.title;
            const auto project=note.project.isEmpty()?label(note.agent):note.project;
            const auto when=rail::relativeTime(note.updated,s.utc);
            const auto rect=QRectF(9,y,w-18,50);
            const auto hint=label(note.agent)+" · "+project+"\n"+title+"\n"+
                QDateTime::fromMSecsSinceEpoch(note.updated).toString("MM-dd HH:mm");
            const auto hot=zone(rect,"session:"+note.identity(),hint);
            plate(p,rect,10,QColor(189,212,255,hot?43:19));
            glyph(p,QString(note.agent),{23,y+14},accent(note.agent),.8);
            labelAt(p,{35,y+2,w-112,23},project,12,mint,strong);
            labelAt(p,{w-80,y+2,62,23},when,11,dim,QFont::Normal,right);
            labelAt(p,{18,y+23,w-36,23},title,13,ink,QFont::Medium);
        }
        const auto foot=QRectF(9,148,w-18,29);
        const auto hot=zone(foot,"sessions",QStringLiteral("搜索会话 · 切换时间范围"));
        plate(p,foot,9,QColor(161,189,244,hot?55:27));
        labelAt(p,foot.adjusted(12,0,-12,0),count?QStringLiteral("全部 %1 条会话").arg(count):
            QStringLiteral("查看会话"),12,hot?ink:muted,strong,mid);
        glyph(p,"right",{w-25,162.5},muted,.76);
    }
    void ports(){
        icon({w-43,19},"refresh","ports-refresh",QStringLiteral("刷新本机端口"),s.checkingPorts?blue:dim,false,22);
        const auto& entries=s.ports.rows;
        if(entries.isEmpty()){
            const auto message=s.checkingPorts?QStringLiteral("刷新中…"):
                s.ports.available?QStringLiteral("暂无开发端口"):QStringLiteral("端口读取失败");
            labelAt(p,{7,81,w-14,32},message,13,muted,QFont::Medium,mid);
            return;
        }
        const int count=int(entries.size());
        const int first=qBound(0,s.portFirst,qMax(0,count-4));
        const double h=count>4?29.:35.;
        for(int i=0;i<4&&i+first<count;++i){
            const auto& port=entries.at(first+i);
            const double y=35+i*h;
            auto hit=QRectF(9,y,w-18,h-2.);
            auto tooltip=QStringLiteral("复制 %1\n%2 · PID %3").arg(port.address(),port.process).arg(port.pid);
            const auto hover=zone(hit,"copy-port:"+port.key(),tooltip);
            if(hover)plate(p,hit,8,QColor(151,205,244,36));
            auto cy=hit.center().y();
            point(p,{18,cy},3.,mint);
            labelAt(p,{29,cy-12,56,24},":"+QString::number(port.number),13,ink,strong);
            labelAt(p,{87,cy-12,w-126,24},port.process,12,muted,QFont::Medium);
            glyph(p,"copy",{w-23,cy},hover?ink:dim,.8);
        }
        if(count>4){
            icon({20,164.},"left","port-prev",QStringLiteral("上一项"),first?ink:dim);
            icon({w-20,164.},"right","port-next",QStringLiteral("下一项"),first+4<count?ink:dim);
            labelAt(p,{35,153,w-70,22},QStringLiteral("%1–%2 / %3").arg(first+1).arg(first+4).arg(count),11,muted,strong,mid);
        }
    }
    void git(){
        const auto& repo=s.repo;
        icon({w-42,20},"refresh","git-refresh",QStringLiteral("重新检查本地仓库"));
        icon({w-68,20},"folder","git-pick",QStringLiteral("选择受信任的仓库，读取 Git 状态"));
        if(repo.root.isEmpty()){
            glyph(p,"g",{w/2,69},dim,1.9);
            labelAt(p,{8,91,w-16,24},s.checking?QStringLiteral("正在读取…"):repo.reason.isEmpty()?
                QStringLiteral("尚未选择仓库"):repo.reason,13,ink,strong,mid);
            action({(w-104)/2,143,104,28},s.manualGit?QStringLiteral("恢复跟随"):QStringLiteral("选择仓库"),
                s.manualGit?"git-auto":"git-pick",mint);return;
        }
        labelAt(p,{15,37,w-30,23},QFileInfo(repo.root).fileName(),13,muted);
        plate(p,{13,63,w-26,34},10,QColor(84,211,165,24));
        glyph(p,"g",{31,80},mint,.84);
        labelAt(p,{45,63,w-69,34},repo.branch,14,mint,strong);
        if(repo.detailed){
            const double cw=(w-24)/3;
            int i=0;for(const auto& pair:{qMakePair(QStringLiteral("暂存"),repo.staged),qMakePair(QStringLiteral("修改"),repo.changed),
                     qMakePair(repo.conflicts?QStringLiteral("冲突"):QStringLiteral("新增"),repo.conflicts?repo.conflicts:repo.untracked)}){
                labelAt(p,{12+i*cw,102,cw,22},QString::number(pair.second),16,
                    i==2&&repo.conflicts?pink:ink,strong,mid);
                labelAt(p,{12+i*cw,125,cw,19},pair.first,11,muted,QFont::Normal,mid);++i;
            }
            glyph(p,"up",{21,163},mint,.7);glyph(p,"down",{62,163},blue,.7);
            labelAt(p,{30,150,29,26},QString::number(repo.ahead),12,ink,strong);
            labelAt(p,{71,150,w-153,26},QString::number(repo.behind),12,ink,strong);
        }else{
            labelAt(p,{8,103,w-16,26},repo.reason.isEmpty()?QStringLiteral("本地分支 · 只读"):repo.reason,12,muted,QFont::Normal,mid);
            if(!s.manualGit)action({13,142,w-26,30},QStringLiteral("选择仓库查看改动"),"git-pick",mint);
        }
        if(s.manualGit)action({w-80,150,68,26},QStringLiteral("恢复跟随"),"git-auto",mint);
    }
    void system(){
        point(p,{w-41,20},3.5,s.system.memory.isEmpty()?dim:mint);
        const auto& m=s.system;
        const double cell=(w-28)/2;
        int i=0;
        for(const QString& name:{QString("cpu"),QString("memory"),QString("up"),QString("down")}){
            const QString captions[]={QStringLiteral("CPU"),QStringLiteral("内存"),QStringLiteral("上传"),QStringLiteral("下载")};
            const QString values[]={percent(m.cpu),m.memory.isEmpty()?QStringLiteral("—"):m.memory,
                rail::Metrics::speed(m.upload),rail::Metrics::speed(m.download)};
            const QColor hue[]={blue,iris,orange,mint};
            const auto left=11+(i%2)*(cell+6),top=40.+(i/2)*70;
            plate(p,{left,top,cell,64},12,QColor(200,222,252,20));
            glyph(p,name,{left+cell/2-17,top+18},hue[i],.88);
            labelAt(p,{left+cell/2-3,top+5,cell/2+2,26},captions[i],11,muted,strong);
            labelAt(p,{left+2,top+28,cell-4,29},values[i],i==1?12:14,ink,strong,mid);++i;
        }
    }
    void translate(){
        plate(p,{w-122,8,66,24},10,QColor(8,15,34,78));
        const auto mode=[&](double x,double width,bool ai){
            const QRectF hit(x,10,width,20);
            const bool hot=zone(hit,ai?"ai":"machine",ai?QStringLiteral("AI 翻译"):QStringLiteral("机器翻译"));
            const bool on=s.ai==ai;
            if(hot||on)plate(p,hit,8,QColor(158,148,255,on?68:32));
            labelAt(p,hit,ai?QStringLiteral("AI"):QStringLiteral("机器"),11,on?ink:muted,strong,mid);
        };
        mode(w-120,35,false);mode(w-84,26,true);
        icon({w-42,20},"pop","translate",QStringLiteral("打开翻译窗口"),muted);
        const QRectF paste(11,39,w-22,101);
        const bool hot=zone(paste,"translate-paste",QStringLiteral("粘贴并翻译剪贴板文字"));
        QLinearGradient g(paste.topLeft(),paste.bottomRight());
        g.setColorAt(0,QColor(156,147,255,hot?100:66));
        g.setColorAt(1,QColor(112,118,240,hot?64:24));
        plate(p,paste,15,g,QColor(192,193,255,64));
        const auto shift=s.pressed=="translate-paste"?1.:0.;
        const auto y=s.keyHint.isEmpty()?77.:67.;
        plate(p,{w/2-17,y-17+shift,34,34},11,QColor(151,157,255,51),QColor(191,193,255,61));
        glyph(p,"t",{w/2,y+shift},QColor("#e1deff"),1.28);
        labelAt(p,{15,y+19+shift,w-30,26},QStringLiteral("粘贴并翻译"),14,ink,strong,mid);
        if(!s.keyHint.isEmpty())labelAt(p,{17,112,w-34,20},s.keyHint,10,QColor("#d5dafc"),QFont::Medium,mid);
        const double midX=(w-25)/2;
        const QRectF left(8,148,midX-21,28),rightBox(midX+14,148,midX-23,28);
        for(bool first:{true,false}){
            const auto box=first?left:rightBox;
            const bool hover=zone(box,first?"translation-input":"translation-output",QStringLiteral("选择语言"));
            labelAt(p,box,first?s.sourceName:s.targetName,11,hover?ink:muted,QFont::Medium,mid);
        }
        const QRectF swap(midX-13,149,26,26);
        if(zone(swap,"swap",QStringLiteral("交换翻译方向")))point(p,swap.center(),13,QColor(190,191,255,72));
        exchangeGlyph(p,swap.center(),iris,16.);
        icon({w-19,162},"crop","translate-snip",QStringLiteral("框选屏幕文字并翻译"),iris,false,21);
    }
    void focus(){
        using F=rail::Focus;
        const auto& f=s.timer;
        icon({w-42,20},"refresh","reset",QStringLiteral("重置计时"));
        const double width=(w-34)/3;
        const QString modes[]={QStringLiteral("专注"),QStringLiteral("休息"),QStringLiteral("正计时")};
        for(int i=0;i<3;i++){
            const QRectF b(13+(width+4)*i,41,width,25);const bool on=int(f.mode)==i;
            if(zone(b,"mode"+QString::number(i),modes[i])||on)plate(p,b,9,QColor(255,194,101,on?39:20));
            labelAt(p,b,modes[i],12,on?gold:muted,strong,mid);
        }
        labelAt(p,{12,68,w-24,53},f.display(s.now),34,ink,strong,mid);
        if(f.duration())meter(p,{17,122,w-34,4},qRound(100.*double(f.elapsed(s.now))/double(f.duration())),gold);
        const auto caption=f.running?QStringLiteral("暂停"):f.done?QStringLiteral("再来一次"):
                           f.elapsed(s.now)>0?QStringLiteral("继续"):QStringLiteral("开始");
        action({(w-120)/2,141,120,32},caption,"start",gold);
    }
    void bar(QSizeF size,int cols){
        const auto width=size.width();
        const auto items=rail::Options::tiles(s.options.widgets);
        if(items.isEmpty())return;
        const int n=int(items.size());
        const auto rows=(n+cols-1)/cols;
        // Balanced rows instead of a lone stretched tile at the bottom.
        int index=0;
        for(int row=0;row<rows;++row){
            const int cells=(n-index+rows-row-1)/(rows-row);
            const auto ids=items.mid(index,cells);
            const double base=(width-10.-10*cells)/cells;
            const double extra=ids.contains('m')&&cells>1?qBound(0.,(base-188.)*.75,qMin(24.,46./(cells-1))):0.;
            double left=10.;
            for(int j=0;j<cells;++j){
                const auto id=items.at(index++);
                const auto tw=base-extra+(id=='m'?extra*cells:0.);
                tile({left,9.+row*stride},tw,id);left+=tw+10.;
            }
        }
        const double y=size.height()-16;
        icon({22,y},s.locked?"lock":"free","lock",s.locked?QStringLiteral("取消保持展开"):QStringLiteral("保持面板展开"),s.locked?blue:muted,s.locked,22);
        labelAt(p,{42,y-11,width-143,22},s.notice.isEmpty()?(s.locked?QStringLiteral("已固定"):"AeroNest"):s.notice,
            11,s.notice.isEmpty()?dim:gold,strong);
        icon({width-81,y},"more","more",QStringLiteral("会话 · 配额与费用 · 设置"),muted,false,22);
        icon({width-51,y},"add","manage",QStringLiteral("管理组件和 Agent 标签"),ink,true,22);
        icon({width-21,y},"fold","collapse",QStringLiteral("收起"),muted,false,22);
    }
    void pill(QSizeF size){
        w=size.width();const auto h=size.height();
        const auto lead=s.spotlight();
        const auto k=lead.agent;
        const auto& feed=s.view(k);
        const auto* r=lead.index>=0?&feed.rows.at(lead.index):nullptr;
        const auto* quota=quotaRow(feed);
        const auto id=k.isNull()?rail::Options::tiles(s.options.widgets).front():k;
        const auto hue=accent(id);
        const auto state=r?colorFor(*r):s.timer.running?gold:mint;
        const auto midY=h*.5;
        const int remaining=quota?(quota->primaryLeft>=0?quota->primaryLeft:quota->secondaryLeft):-1;
        const QPointF a(19,midY),b(w-19,midY);
        if(remaining>=0){
            p.setBrush(Qt::NoBrush);
            const QRectF ring(a.x()-12,a.y()-12,24,24);
            p.setPen(QPen(QColor(162,187,220,55),1.95));p.drawEllipse(ring);
            if(remaining>0){
                p.setPen(QPen(remaining<16?pink:mint,1.95,Qt::SolidLine,Qt::RoundCap));
                p.drawArc(ring,90*16,-qRound(remaining*57.6));
            }
        }
        glyph(p,QString(id),a,hue,remaining<0?1.09:.94);
        p.save();p.setPen(QPen(QColor(192,208,240,53),1.));
        p.drawLine(QPointF(w/2.,midY-6),QPointF(w/2.,midY+6));p.restore();
        using S=rail::State;
        p.save();p.translate(b);
        if(r&&r->state==S::Running){
            p.setPen(QPen(state,2.4,Qt::SolidLine,Qt::RoundCap));
            for(int i=0;i<5;++i){
                const qreal d=1.2+(i==2?5.3:i%2?3.2:1.2)*(.55+.45*(i%2?phase:1.-phase));
                p.drawLine(QPointF((i-2)*3.7,-d),QPointF((i-2)*3.7,d));
            }
        }else if(r&&(rail::waiting(r->state)||r->state==S::Hint)){
            point(p,{0,0},8,QColor(252,194,69,35));
            labelAt(p,{-9,-10,18,20},"!",14,gold,QFont::Bold,mid);
        }else if(r&&rail::terminal(r->state)){
            point(p,{0,0},8.7,QColor(state.red(),state.green(),state.blue(),40));
            p.setPen(QPen(state,1.85,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if(r->state==S::Done)p.drawPolyline(QPolygonF{{-4.,0.},{-1.,3.},{4.4,-3.}});
            else{p.drawLine(-3,-3,3,3);p.drawLine(-3,3,3,-3);}
        }else if(s.timer.running)glyph(p,"f",{},gold);
        else{
            const auto ids=rail::Options::agents(s.options.widgets);
            if(ids.size()>1){
                const auto other=ids.at((ids.indexOf(k)+1)%ids.size());
                glyph(p,QString(other),{},accent(other),1.);
            }else glyph(p,"expand",{},muted,1.2);
        }
        p.restore();
    }

};
} // namespace

QColor accent(QChar id){
    switch(id.unicode()){
    case 'a':return orange;
    case 'i':return QColor("#8ce6ff");
    case 'h':return QColor("#ffd583");
    case 'd':return QColor("#96afff");
    case 'r':return mint;
    case 'b':return QColor("#7de1fa");
    case 'p':return QColor("#aebcff");
    case 'g':return mint;
    case 't':return iris;
    case 'f':return gold;
    default:return blue;
    }
}
void symbol(QPainter& p,QChar id,QPointF centre,QColor hue,qreal factor){glyph(p,QString(id),centre,hue,factor);}
QVector<Zone> draw(QPainter& p,QSizeF size,const Scene& s,bool expanded,qreal phase,bool solid,
                   QHash<QChar,QRectF>* tiles){
    p.save();p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform|QPainter::TextAntialiasing);
    if(tiles)tiles->clear();
    Canvas c{p,s,phase,{},{},tiles};
    const auto frame=layout(size,tileCount(s.options.widgets),expanded,s.options.scalePercent);
    glass::film(p,frame.surface,expanded?glass::Finish::Desk:glass::Finish::Pill,solid,QColor(s.options.tint),s.options.transparency);
    const qreal ratio=frame.scale;
    if(ratio<=0){p.restore();return {};}
    p.scale(ratio,ratio);
    if(expanded)c.bar({size.width()/ratio,frame.expandedHeight},frame.columns);
    else c.pill(size/ratio);
    // The same transform applies to the mouse, dragging, and the artwork.
    if(!qFuzzyCompare(ratio,1.)){
        QTransform map;map.scale(ratio,ratio);
        for(auto& z:c.zones)z.box=map.mapRect(z.box);
        if(tiles)for(auto& box:*tiles)box=map.mapRect(box);
    }
    p.restore();return c.zones;
}

void morph(QPainter& p,const Scene& s,QSizeF size,QSizeF pill,QSizeF panel,qreal mix,qreal phase,bool solid){
    const int n=tileCount(s.options.widgets),percent=s.options.scalePercent;
    const auto sheet=layout(panel,n,true,percent);
    const auto outlineShape=outline(size,pill,sheet,mix);
    p.save();
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform|QPainter::TextAntialiasing);
    glass::film(p,outlineShape,glass::Finish::Desk,solid,QColor(s.options.tint),s.options.transparency,1.-mix);
    QPainterPath mask;mask.addRoundedRect(outlineShape.box,outlineShape.radius,outlineShape.radius);
    p.setClipPath(mask,Qt::IntersectClip);
    // Layout at the two real endpoints only. Never squeeze letters or wrap
    // tiles across new rows as the window passes through narrow widths.
    const auto layer=[&](bool open,qreal alpha){
        if(alpha<=0.)return;
        const QSizeF full=open?panel:pill;
        const auto ratio=open?sheet.scale:qMin(pill.width()/compactWidth,pill.height()/pillHeight);
        if(ratio<=0.)return;
        const auto zoom=open?.97+.03*mix:1.-.07*mix;
        p.save();
        p.setOpacity(p.opacity()*alpha);
        p.translate((size.width()-full.width()*zoom)*.5,open?0.:(size.height()-full.height()*zoom)*.5);
        p.scale(ratio*zoom,ratio*zoom);
        Canvas canvas{p,s,phase,{},{},nullptr};
        if(open)canvas.bar({full.width()/ratio,sheet.expandedHeight},sheet.columns);
        else canvas.pill(full/ratio);
        p.restore();
    };
    const auto fade=[](qreal v){v=qBound(0.,v,1.);return v*v*(3.-2.*v);};
    layer(false,1.-fade(mix/.46));
    layer(true,fade((mix-.14)/.86));
    p.restore();
}

// This isolated example is used only inside the labelled settings preview.
// It never starts readers, timers, processes or a network client.
void preview(QPainter& p,QRectF area,const QString& order,qreal phase,const QImage& backdrop,QRectF scene,QString tint,int transparency,int percent,QSize viewport){
    Scene s;s.options.widgets=rail::Options::validWidgets(order)?order:rail::Options::defaults();
    s.options.tint=tint;s.options.transparency=transparency;
    s.options.localProgress=s.options.localClaude=true;s.claudeAvailable=true;
    auto add=[](rail::View& v,const QString& key,const QString& project,rail::State state){
        rail::Row r;
        r.title=project;r.project=QStringLiteral("演示工程");r.key={rail::Source::Local,key,"example"};r.state=state;r.since=10000;
        v.nowMs=144000;v.rows.append(r);if(!v.primary)v.primary=r.key;
    };
    using S=rail::State;
    add(s.codex,"one",QStringLiteral("调整灵动岛布局"),S::Running);
    add(s.codex,"two",QStringLiteral("修复缩放偏移"),S::Input);
    add(s.codex,"three","Notes",S::Done);
    auto& c=s.codex.rows.first();c.contextPercent=44;c.primaryLeft=83;c.secondaryLeft=62;c.turnTokens=38400;
    c.primaryMinutes=300;c.secondaryMinutes=10080;c.activity=rail::Activity::Editing;
    add(s.claude,"other","Web Studio",S::Running);
    add(s.claude,"ui","Design Kit",S::Done);
    auto& a=s.claude.rows.first();a.activity=rail::Activity::Thinking;a.model="Sonnet";a.turnTokens=12500;a.since=87000;
    for(auto id:QStringLiteral("ihd")){
        s.available.insert(id);auto& view=s.writableView(id);
        add(view,QString(id),QStringLiteral("整理项目文档"),S::Running);
        view.rows[0].sessionTokens=4288;
    }
    c.sessionInput=52440;c.sessionCached=44120;
    s.codex.running=1;s.codex.waiting=1;s.claude.running=1;
    s.utc=1700000000000LL;
    if(s.options.widgets.contains('c'))s.sessions.append({'c',"one","AeroNest",QStringLiteral("调整灵动岛布局"),s.utc-7*60000});
    if(s.options.widgets.contains('a'))s.sessions.append({'a',"other","Web Studio",QStringLiteral("修复登录页样式"),s.utc-3600000});
    s.ports.available=true;
    s.ports.rows={{3000,1,"node"},{5173,2,"node"},{8080,3,"python"}};
    s.repo.root="G:/example/AeroNest";s.repo.branch="feat/workspace";s.repo.staged=2;s.repo.changed=5;
    s.repo.untracked=1;s.repo.detailed=s.manualGit=true;s.repo.ahead=2;
    s.system={19,QStringLiteral("9.4 / 16 G"),8294,144384};
    s.timer.toggle(0);s.now=372000;
    const int count=tileCount(s.options.widgets);
    const qreal zoom=percent/100.;
    const bool sample=!viewport.isEmpty();
    const QRect work(QPoint(),sample?viewport:QSize(widthFor(count),height+44));
    const auto localPanel=QSizeF(centered(work,work,count,true,false,percent).size());
    if(area.isEmpty()||localPanel.isEmpty())return;
    // Fit to the same virtual screen for the entire slider gesture. Fitting
    // each new width separately would make a seven-tile sheet look constant.
    const auto basis=sample?qMin(qreal(work.width()),1.20*widthFor(count)):localPanel.width();
    const auto sceneScale=qMin(1.,qMin(area.width()/qMax(basis,localPanel.width()),area.height()/localPanel.height()));
    const auto pill=QSizeF(compactWidth,pillHeight)*qMin(1.1*zoom,qMin(area.width()/compactWidth,area.height()/pillHeight));
    const auto localPill=pill/sceneScale;
    const auto localSize=localPill*(1.-phase)+localPanel*phase;
    const auto size=localSize*sceneScale;
    s.options.scalePercent=percent;
    auto shape=outline(localSize,localPill,layout(localPanel,count,true,percent),phase);
    shape.box.setSize(shape.box.size()*sceneScale);
    shape.box.moveCenter(area.center());
    shape.radius*=sceneScale;
    glass::paintArtwork(p,shape,backdrop,scene);
    p.save();
    p.translate(area.center()-QPointF(size.width()/2.,size.height()/2.));
    p.scale(sceneScale,sceneScale);
    if(phase<=0.){
        p.scale(localPill.width()/compactWidth,localPill.height()/pillHeight);
        s.options.scalePercent=100;
        draw(p,{compactWidth,pillHeight},s,false,.4);
    }else if(phase>=1.)draw(p,localPanel,s,true,.4);
    else morph(p,s,localSize,localPill,localPanel,phase,.4,false);
    p.restore();
}
} // namespace studio::board
