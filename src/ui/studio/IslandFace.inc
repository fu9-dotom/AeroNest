// Shared by the window and the labelled, disconnected settings illustration.
struct Island::Face {
    static QColor tint(rail::State s){
        using S=rail::State;
        switch(s){
        case S::Approval:case S::Input:case S::Hint:return QColor("#ffc36a");
        case S::Running:return QColor("#8fc7ff");
        case S::Done:return QColor("#51e9bb");
        case S::Failed:return QColor("#ff919e");
        default:return QColor("#aeb7c9");
        }
    }
    static QString status(rail::State s){
        using S=rail::State;
        switch(s){
        case S::Submitted:return QStringLiteral("已提交");
        case S::Running:return QStringLiteral("运行中");
        case S::Hint:return QStringLiteral("请求确认");
        case S::Approval:return QStringLiteral("等待确认");
        case S::Input:return QStringLiteral("等待回复");
        case S::Checking:return QStringLiteral("正在核对");
        case S::Done:return QStringLiteral("本轮完成");
        case S::Failed:return QStringLiteral("失败");
        case S::Interrupted:return QStringLiteral("已中断");
        default:return QStringLiteral("状态未知");
        }
    }
    static QString caption(const rail::Row& row,qint64 now){
        using S=rail::State;
        using A=rail::Activity;
        if(row.key.source==rail::Source::Local){
            if(row.state==S::Done)
                return now-row.lastActivity<5000?QStringLiteral("本轮结束"):QStringLiteral("待输入");
            if(row.state==S::Unknown)return QStringLiteral("暂无动态");
            if(row.state==S::Running)switch(row.activity){
                case A::Thinking:return QStringLiteral("思考中");
                case A::Command:return QStringLiteral("执行命令");
                case A::Editing:return QStringLiteral("编辑文件");
                case A::Compacting:return QStringLiteral("压缩上下文");
                case A::Tool:return QStringLiteral("使用工具");
                default:break;
            }
        }
        return status(row.state);
    }
    static QString context(const rail::Row& row){
        return row.contextPercent<0?QStringLiteral("—"):QStringLiteral("%1%").arg(row.contextPercent);
    }
    static QString description(const rail::Row& row,qint64 now){
        auto s=row.displayTitle()+QStringLiteral(" · ")+caption(row,now);
        if(row.key.source==rail::Source::Local){
            if(row.state==rail::State::Done)s+=QStringLiteral("\n本轮已结束，可继续输入");
            if(row.contextPercent>=0)s+=QStringLiteral("\n上下文占用：")+context(row);
            if(row.lastActivity>0){
                const auto time=QDateTime::fromMSecsSinceEpoch(row.lastActivity).toString("HH:mm:ss");
                s+=QStringLiteral("\n最近动态：")+time;
            }
        }
        return s;
    }
    static QString duration(const rail::Row& r,qint64 now){
        if(!r.since)return QStringLiteral("—");
        auto secs=qMax<qint64>(0,now-*r.since)/1000;
        if(rail::terminal(r.state))return secs<60?QStringLiteral("刚刚"):QStringLiteral("%1 分前").arg(secs/60);
        if(r.state!=rail::State::Running&&!rail::waiting(r.state))return QStringLiteral("—");
        if(secs>=3600)return QStringLiteral("%1h %2m").arg(secs/3600).arg(secs%3600/60);
        return QStringLiteral("%1:%2").arg(secs/60,2,10,QChar('0')).arg(secs%60,2,10,QChar('0'));
    }
    static void disk(QPainter& p,QPointF c,qreal radius,QColor color) {
        p.setPen(Qt::NoPen);p.setBrush(color);p.drawEllipse(c,radius,radius);
    }
    static void terminalGlyph(QPainter& p,QPointF center,QColor ink){
        auto glow=ink;glow.setAlpha(27);
        disk(p,center,10,glow);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink,1.25));
        p.drawEllipse(center,9.45,9.45);
        line(p,center+QPointF(-4,-3.25),center+QPointF(-.8,0),white,1.5);
        line(p,center+QPointF(-.8,0),center+QPointF(-4,3.25),white,1.5);
        line(p,center+QPointF(.5,3.25),center+QPointF(4.3,3.25),ink,1.6);
    }
    static void mark(QPainter& p,QPointF c,rail::State s,qreal phase){
        using S=rail::State;
        const auto ink=tint(s);
        auto halo=ink;halo.setAlpha(32);
        if(s==S::Running){
            halo.setAlpha(32+qRound(15*phase));
            disk(p,c,7.8+phase,halo);
            for(int i=0;i<3;++i){
                const auto foot=c+QPointF((i-1)*3,3.);
                line(p,foot,foot-QPointF(0.,2.+1.8*i+phase*1.2),ink,1.6);
            }
        }else if(s==S::Done){
            disk(p,c,10,halo);disk(p,c,7.75,ink);
            const QColor check("#092f27");
            line(p,c+QPointF(-3.4,0),c+QPointF(-1,2.4),check,1.75);
            line(p,c+QPointF(-1,2.4),c+QPointF(3.65,-2.45),check,1.75);
        }else if(rail::waiting(s)||s==S::Failed){
            disk(p,c,8.5,halo);
            line(p,c+QPointF(0,-4.1),c+QPointF(0,.7),ink,1.9);
            disk(p,c+QPointF(0,4),1.05,ink);
        }else if(s==S::Interrupted){
            disk(p,c,8.5,halo);plate(p,{c.x()-3,c.y()-3,6,6},1,ink);
        }else if(s==S::Unknown){
            disk(p,c,8.5,halo);text(p,{c.x()-7,c.y()-8,14,16},"?",12,ink,QFont::DemiBold,Qt::AlignHCenter);
        }else{
            disk(p,c,8.5,halo);
            for(int i=-1;i<2;++i)disk(p,c+QPointF(4*i,0),1.15,ink);
        }
    }
    // Each dot represents one of the first five visible sessions, not a quota.
    static void fleet(QPainter& p,const rail::View& v,QPointF start){
        for(int i=0;i<qMin(5,int(v.rows.size()));++i)
            disk(p,start+QPointF(6.25*i,0),2.05,tint(v.rows[i].state));
    }
    static void glass(QPainter& p,QRectF box,bool open,bool glow){
        const qreal radius=open?20:18;
        const auto r=box.adjusted(1,1,-1,-2);
        plate(p,r.translated(0,1.5),radius,QColor(3,5,10,92));
        QLinearGradient bg(r.topLeft(),r.bottomRight());
        bg.setColorAt(0,open?QColor(25,28,38,244):QColor(14,17,22,251));
        bg.setColorAt(.61,open?QColor(11,13,19,243):QColor(4,6,9,250));
        bg.setColorAt(1,open?QColor(13,18,24,245):QColor(9,12,16,249));
        QLinearGradient edge(r.topLeft(),r.bottomLeft());
        edge.setColorAt(0,QColor(221,232,255,78));
        edge.setColorAt(1,glow?QColor(18,231,169,244):QColor(197,218,241,41));
        p.setBrush(bg);p.setPen(QPen(edge,glow?1.4:1.0));p.drawRoundedRect(r,radius,radius);
        p.setBrush(Qt::NoBrush);
        if(!glow)return;
        // Keep the emerald edge inside the native bounds; the alert never creates
        // an invisible surrounding window or a click target outside the capsule.
        for(int i=1;i<=6;++i){
            p.setPen(QPen(QColor(26,225,165,35-5*i),1.15));
            p.drawRoundedRect(r.adjusted(i,i,-i,-i),radius-i,radius-i);
        }
    }
    static void compact(QPainter& p,QSizeF size,const rail::View& v,const rail::Row& row,qreal phase){
        using S=rail::State;
        const qreal w=size.width();
        const bool peek=size.height()>=56;
        const auto ink=tint(row.state);
        const auto elapsed=duration(row,v.nowMs);
        const bool timed=row.since&&(row.state==S::Running||rail::waiting(row.state));
        const auto step=caption(row,v.nowMs);
        const QColor muted("#bac2ce");
        terminalGlyph(p,{20,18.5},ink);
        text(p,{37,0,40,37},"Codex",12,muted,QFont::Medium);
        disk(p,{76.5,18.5},1.1,QColor("#828b9a"));
        const qreal trail=w-32;
        if(peek){
            // The lower line has room for both the human-readable state and age.
            const int n=qMin(5,int(v.rows.size()));
            const qreal dotX=trail-26-6.25*n;
            const bool multi=n>1;
            text(p,{84,0,(multi?dotX-8:trail-26)-84,37},row.displayTitle(),13,white,
                 QFont::DemiBold,Qt::AlignLeft,Qt::ElideMiddle);
            if(multi)fleet(p,v,{dotX,18.5});
            mark(p,{trail-11,18.5},row.state,phase);
            QString sub=timed?step+QStringLiteral("  ·  ")+elapsed:step;
            if(row.contextPercent>=0)sub+=QStringLiteral("  ·  上下文 ")+context(row);
            text(p,{10,32,w-20,22},sub,12,ink,QFont::Medium,Qt::AlignHCenter);
        }else{
            const bool timeOnly=row.key.source!=rail::Source::Local&&row.state==S::Running&&timed;
            const qreal sw=timeOnly&&elapsed.size()<=5?39.:step.size()>4?64.:55.;
            text(p,{84,0,trail-sw-90,37},row.displayTitle(),13,white,QFont::DemiBold,Qt::AlignLeft,Qt::ElideMiddle);
            text(p,{trail-sw,0,sw,37},timeOnly?elapsed:step,12,ink,QFont::DemiBold,Qt::AlignRight);
        }
        chevron(p,{w-17,18.5},false,muted);
    }
    static void draw(QPainter& p,QSizeF size,const rail::View& v,const QVector<rail::Key>& keys,
                     bool open,bool meters,int first,int hot,qreal phase,int cpu,int ram,
                     const QString& hint,const QString& colour,int transparency){
        using S=rail::State;
        p.save();p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        const qreal w=size.width(),h=size.height();
        const QColor muted("#a9b1bf"),soft("#ccd0d9");
        const auto* primary=v.primary?v.find(*v.primary):nullptr;
        const bool justEnded=primary&&primary->state==S::Done&&
            (primary->key.source!=rail::Source::Local||v.nowMs-primary->lastActivity<5000);
        if(colour==u"#101d33"&&transparency==32)glass(p,QRectF(QPointF(),size),open,!open&&justEnded);
        else studio::glass::film(p,{QRectF(QPointF(),size),open?20.:18.},
            open?studio::glass::Finish::Desk:studio::glass::Finish::Pill,false,QColor(colour),transparency);
        if(!open){
            if(!hint.isEmpty()){
                const auto warn=tint(S::Hint);
                mark(p,{20,h/2},S::Approval,0);
                text(p,{36,0,w-70,h},hint,12,warn,QFont::Medium,Qt::AlignHCenter);
                chevron(p,{w-17,h/2},false,muted);
            }else if(primary)compact(p,size,v,*primary,phase);
            p.restore();return;
        }
        terminalGlyph(p,{24,20},QColor("#8de5dc"));
        text(p,{41,0,51,40},"Codex",14,white,QFont::DemiBold);
        if(w>=310||!primary||primary->contextPercent<0)fleet(p,v,{96,20});
        if(primary&&primary->contextPercent>=0){
            const auto ctx=QStringLiteral("上下文 ")+context(*primary);
            const QColor accent=primary->contextPercent>=90?tint(S::Approval):QColor("#8de5dc");
            text(p,{w-177,0,91,40},ctx,12,accent,QFont::DemiBold,Qt::AlignRight);
        }
        if(v.rows.size()>5&&w>366)text(p,{133,0,52,40},QStringLiteral("× %1").arg(v.rows.size()),12,muted);
        text(p,{w-76,0,37,40},QStringLiteral("收起"),12,muted,QFont::Normal,Qt::AlignRight);
        chevron(p,{w-22,20},true,soft);
        const int count=qBound(0,int(keys.size())-first,5);
        if(count==0)
            text(p,{14,40,w-28,38},QStringLiteral("暂无任务"),13,soft,QFont::Normal,Qt::AlignHCenter);
        for(int i=0;i<count;++i){
            const qreal y=40.+38*i;
            const auto* r=v.find(keys.at(first+i));
            if(!r)continue;
            const auto ink=tint(r->state);
            const bool hover=i==hot;
            const bool primaryRow=primary&&r->key==primary->key&&r->key.source==rail::Source::Local;
            auto face=primaryRow?QColor(121,219,209,hover?39:25):QColor(236,240,255,hover?34:17);
            plate(p,{10,y+2,w-20,34},10,face);
            if(primaryRow)plate(p,{11,y+11,2.5,16},1.25,QColor("#8de5dc"));
            if(hover){
                p.setBrush(Qt::NoBrush);auto border=ink;border.setAlpha(82);
                p.setPen(QPen(border,1.));p.drawRoundedRect(QRectF{10.5,y+2.5,w-21,33},9.5,9.5);
            }
            mark(p,{28,y+19},r->state,phase);
            // No launch affordance. The last column is context usage;
            // elapsed time is omitted first when screen space is scarce.
            const bool local=r->key.source==rail::Source::Local;
            const bool showTime=!local||w>=360;
            const qreal ctxWidth=local?48.:0.;
            const qreal elapsedWidth=showTime?64.:0.;
            const qreal statusLeft=w-22-ctxWidth-elapsedWidth-68;
            text(p,{46,y,statusLeft-52,38},r->displayTitle(),14,white,QFont::Medium,Qt::AlignLeft,Qt::ElideMiddle);
            text(p,{statusLeft,y,66,38},caption(*r,v.nowMs),12,ink,QFont::Medium);
            if(showTime)text(p,{statusLeft+68,y,60,38},duration(*r,v.nowMs),12,soft,QFont::Normal,Qt::AlignRight);
            if(local){
                const QColor tone=r->contextPercent>=90?tint(S::Approval):primaryRow?QColor("#8de5dc"):muted;
                text(p,{w-63,y-1,41,36},context(*r),12,tone,QFont::Medium,Qt::AlignRight);
                if(r->contextPercent>=0){
                    plate(p,{w-58,y+29,36,2},1,QColor(255,255,255,35));
                    if(r->contextPercent>0)plate(p,{w-58,y+29,36.*r->contextPercent/100.,2},1,tone);
                }
            }
        }
        const qreal bottom=h-(meters?64.:36.);
        if(keys.size()>5){
            const qreal track=bottom-48;
            const qreal thumb=qMax(5.,track*5/keys.size());
            plate(p,{w-7,44+(track-thumb)*first/(keys.size()-5),2.6,thumb},1.3,QColor(206,216,234,147));
        }
        if(!hint.isEmpty()){
            text(p,{14,bottom,w-28,35},hint,12,tint(S::Hint),QFont::Medium,Qt::AlignHCenter);
        }else{
            const QString captions[]={QStringLiteral("运行中"),QStringLiteral("待处理"),QStringLiteral("已结束")};
            const int totals[]={v.running,v.waiting,v.ended()};
            const S kind[]={S::Running,S::Approval,S::Done};
            const auto span=(w-20)/3;
            for(int i=0;i<3;++i){
                const qreal mid=10+(i+.5)*span;
                const qreal labelWidth=totals[i]>=100?70.:62.;
                disk(p,{mid-labelWidth/2,bottom+16.5},2.5,totals[i]?tint(kind[i]):muted);
                text(p,{mid-labelWidth/2+8,bottom,labelWidth,33},captions[i]+QStringLiteral("  %1").arg(totals[i]),
                     12,soft,QFont::Medium,Qt::AlignLeft);
            }
        }
        if(meters){
            const auto value=[](int n){return n<0?QStringLiteral("—"):QString::number(n)+"%";};
            text(p,{12,h-31,w-24,26},QStringLiteral("CPU  %1     ·     内存  %2").arg(value(cpu),value(ram)),
                 12,muted,QFont::Medium,Qt::AlignHCenter);
        }
        p.restore();
    }
};

rail::View Island::example(){
    using namespace rail;
    View v;
    v.nowMs=300000;
    v.rows={{{Source::Owner,"demo-1","sample"},"LabNotes",1,State::Approval,258000},
            {{Source::Owner,"demo-2","sample"},"AeroNest",1,State::Running,94000},
            {{Source::Owner,"demo-3","sample"},"PaperKit",1,State::Done,299000}};
    constexpr int samples[]={44,27,68};
    for(int i=0;i<3;++i){
        v.rows[i].key.source=Source::Local;v.rows[i].contextPercent=samples[i];
        v.rows[i].lastActivity=v.rows[i].since.value_or(v.nowMs);
    }
    v.rows[1].activity=Activity::Editing;
    v.primary=v.rows.front().key;v.running=v.waiting=v.done=1;
    return v;
}

void Island::paintExample(QPainter& p,const QRectF& area,const QDateTime&,qreal phase,bool meters,QString colour,int transparency){
    const auto v=example();
    QVector<rail::Key> keys;for(const auto& r:v.rows)keys.push_back(r.key);
    p.save();
    const auto show=[&](bool open,qreal alpha){
        if(alpha<=0)return;
        const QSizeF size=open?QSizeF(440,190+(meters?28:0)):QSizeF(252,60);
        const auto zoom=qMin(1.,qMin(area.width()/size.width(),area.height()/size.height()));
        p.save();p.setOpacity(alpha);
        p.translate(area.center()-QPointF(size.width(),size.height())*zoom/2);p.scale(zoom,zoom);
        Face::draw(p,size,v,keys,open,meters,0,-1,.5,12,46,{},colour,transparency);
        p.restore();
    };
    show(false,1.-phase);show(true,phase);
    plate(p,{area.left()+3,area.top()+3,45,22},11,QColor(9,14,23,192));
    text(p,{area.left()+3,area.top()+3,45,22},QStringLiteral("示例"),11,white,QFont::Medium,Qt::AlignHCenter);
    p.restore();
}
