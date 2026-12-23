// Shared command window for the history tile, the meter and the island menu.
// Included inside studio::board's anonymous namespace, next to Manager.
QString amount(qint64 n){
    if(n<0)return QStringLiteral("—");
    if(n<10000)return QString::number(n);
    if(n<100000000)return QString::number(n/10000.,'f',1)+QStringLiteral(" 万");
    return QString::number(n/100000000.,'f',2)+QStringLiteral(" 亿");
}
QString usd(const rail::Spend& s){
    if(!s.chargedTokens)return QStringLiteral("—");
    return (s.tokens>s.chargedTokens?QStringLiteral("≥ "):QString())+
        (s.dollars<.0001?QStringLiteral("< $0.0001"):"$"+QString::number(s.dollars,'f',s.dollars<.01?4:2));
}
QIcon tintIcon(QChar id){
    QPixmap pix(48,48);pix.setDevicePixelRatio(2.);pix.fill(Qt::transparent);
    QPainter p(&pix);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    symbol(p,id,{12,12},accent(id),1.18);p.end();
    return QIcon(pix);
}
QListWidget* listBox(const QString& name,QWidget* owner){
    auto* list=new QListWidget(owner);
    list->setObjectName(name);list->setMouseTracking(true);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->viewport()->setAutoFillBackground(false);list->setUniformItemSizes(true);
    return list;
}

class MeterButton final:public QPushButton {
    QString period_,cost_,units_;
    QColor hue_;
public:
    MeterButton(QString title,QColor hue):period_(title),hue_(hue){
        setAutoDefault(false);setCursor(Qt::PointingHandCursor);setCheckable(true);
        setFixedHeight(90);setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setAccessibleName(title);display({});
    }
    void display(const rail::Spend& s,bool pending=false){
        cost_=pending?QStringLiteral("…"):usd(s);
        units_=pending?QStringLiteral("统计中"):s.tokens?amount(s.tokens)+" tok":QStringLiteral("无用量记录");
        setAccessibleDescription(cost_+" · "+units_);
        setToolTip(pending?units_:Qt::convertFromPlainText(period_+" · "+cost_+"\n"+
            QString::number(s.tokens)+QStringLiteral(" tokens  ·  缓存 ")+amount(s.cached)));
        update();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        const bool on=isChecked();
        QColor tint=on?hue_:QColor("#bdcdf6");tint.setAlpha(on?31:underMouse()?32:17);
        QColor edge=hue_;edge.setAlpha(on?141:66);
        p.setPen(on||hasFocus()?QPen(edge,1.):QPen(Qt::NoPen));p.setBrush(tint);
        p.drawRoundedRect(QRectF(rect()).adjusted(1,1,-1,-1),13.,13.);
        auto text=[&](const QString& str,int y,int size,QColor c,bool bold=false){
            QFont f(QStringLiteral("Microsoft YaHei UI"));f.setPixelSize(size);
            f.setWeight(bold?QFont::DemiBold:QFont::Normal);
            while(f.pixelSize()>10&&QFontMetrics(f).horizontalAdvance(str)>width()-24)f.setPixelSize(f.pixelSize()-1);
            p.setPen(c);p.setFont(f);p.drawText(QRect(13,y,width()-24,26),Qt::AlignLeft|Qt::AlignVCenter,
              p.fontMetrics().elidedText(str,Qt::ElideRight,width()-24));
        };
        text(period_,6,13,QColor("#dae8f8"));
        text(cost_,31,21,hue_,true);
        text(units_,57,12,QColor("#b9cce1"));
    }
};

class Ranking final:public QStyledItemDelegate {
    QColor color_;
public:
    Ranking(QListWidget* owner,QColor c):QStyledItemDelegate(owner),color_(c){}
    void paint(QPainter* p,const QStyleOptionViewItem& o,const QModelIndex& index)const override{
        const auto r=o.rect.adjusted(1,2,-3,-2);
        p->save();p->setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        const bool hot=o.state.testFlag(QStyle::State_MouseOver);
        p->setPen(Qt::NoPen);p->setBrush(QColor(189,210,255,hot?32:14));p->drawRoundedRect(r,10,10);
        const auto price=index.data(Qt::UserRole+1).toString();
        QFont f(QStringLiteral("Microsoft YaHei UI"));f.setPixelSize(13);f.setWeight(QFont::DemiBold);
        p->setFont(f);p->setPen(color_);
        const auto money=qMin(r.width()/2,p->fontMetrics().horizontalAdvance(price)+4);
        p->drawText(r.adjusted(10,1,-10,-13),Qt::AlignRight|Qt::AlignVCenter,
                    p->fontMetrics().elidedText(price,Qt::ElideRight,money));
        p->setPen(QColor("#edf5ff"));
        p->drawText(r.adjusted(10,1,-money-18,-13),Qt::AlignLeft|Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data().toString(),Qt::ElideMiddle,qMax(1,r.width()-money-28)));
        auto track=QRectF(r.x()+11,r.bottom()-10,r.width()-22,4.);
        p->setPen(Qt::NoPen);p->setBrush(QColor(189,208,245,32));p->drawRoundedRect(track,2.,2.);
        track.setWidth(qMax(3.,track.width()*index.data(Qt::UserRole+2).toDouble()));
        p->setBrush(color_);p->drawRoundedRect(track,2.,2.);p->restore();
    }
};
void rank(QListWidget* list,const QHash<QString,rail::Spend>& values){
    auto keys=values.keys();
    double highest=0;
    for(const auto& v:values)highest=qMax(highest,v.dollars);
    const bool monetary=highest>0;
    auto value=[&](const QString& k){const auto& v=*values.constFind(k);return monetary?v.dollars:double(v.tokens);};
    std::sort(keys.begin(),keys.end(),[&](const auto& a,const auto& b){
        return value(a)==value(b)?a<b:value(a)>value(b);
    });
    if(!keys.isEmpty())highest=qMax(1.e-12,value(keys.first()));
    list->setUpdatesEnabled(false);
    const int offset=list->verticalScrollBar()->value();list->clear();
    for(const auto& k:std::as_const(keys)){
        const auto s=values.value(k);
        auto* item=new QListWidgetItem(k,list);item->setSizeHint({0,51});
        const auto right=s.chargedTokens?usd(s):amount(s.tokens)+" tok";
        item->setData(Qt::UserRole+1,right);item->setData(Qt::UserRole+2,value(k)/highest);
        item->setToolTip(Qt::convertFromPlainText(k+"  ·  "+usd(s)+"\n"+QString::number(s.tokens)+
             QStringLiteral(" tokens  ·  缓存 ")+amount(s.cached)));
        item->setData(Qt::AccessibleDescriptionRole,right);
    }
    list->verticalScrollBar()->setValue(offset);list->setUpdatesEnabled(true);
}
class UsagePane final:public QWidget {
    std::shared_ptr<std::atomic_bool> cancel_;
    QTimer meter_;
    std::shared_ptr<std::atomic_int> files_;
    std::shared_ptr<rail::UsageCache> cache_;
    std::function<void(const rail::Row&)> publish_;
    QString agents_;
    rail::Usage data_;
    rail::Row live_;
    QLabel* status_;
    QLabel* quota_;
    QListWidget* models_;
    QListWidget* projects_;
    QWidget* breakdown_;
    std::array<MeterButton*,rail::Periods> periods_{};
    int range_=rail::Month;
    void syncQuota(){
        auto q=rail::freshLimits(live_.limitsAt>data_.quota.limitsAt?live_:data_.quota,
                                 QDateTime::currentMSecsSinceEpoch());
        QStringList info;
        for(int i=0;i<2;++i){
            const int left=i?q.secondaryLeft:q.primaryLeft;
            if(left<0)continue;
            const auto minutes=i?q.secondaryMinutes:q.primaryMinutes;
            const auto reset=i?q.secondaryReset:q.primaryReset;
            const auto span=minutes<=0?(i?QStringLiteral("长期"):QStringLiteral("短期")):
              minutes%1440==0?QStringLiteral("%1 天").arg(minutes/1440):
              minutes%60==0?QStringLiteral("%1 小时").arg(minutes/60):QStringLiteral("%1 分钟").arg(minutes);
            auto s=span+QStringLiteral("剩余  %1%").arg(left);
            if(reset>0)s+="  ·  "+QDateTime::fromSecsSinceEpoch(reset).toString("MM-dd HH:mm")+QStringLiteral(" 重置");
            info<<s;
        }
        quota_->setText(info.isEmpty()?QStringLiteral("Codex  ·  暂无有效配额"):
                        QStringLiteral("Codex    ")+info.join(QStringLiteral("       |       ")));
    }
    void showPeriod(int n){
        range_=n;
        for(int j=0;j<rail::Periods;++j){
            periods_[j]->setChecked(j==range_);
            periods_[j]->display(data_.periods[j].total,cancel_&&!data_.at);
        }
        const auto& period=data_.periods[n];
        rank(models_,period.models);rank(projects_,period.projects);
        const auto sum=period.total;
        breakdown_->setVisible(sum.tokens>0);
        QString state;
        if(cancel_)state=QStringLiteral("正在统计本机用量…");
        else if(!agents_.contains('a')&&!agents_.contains('c'))state=QStringLiteral("请先启用 Codex 或 Claude Code 本机记录");
        else if(!sum.tokens)state=QStringLiteral("该时段没有可用的计量记录");
        else if(!sum.chargedTokens)state=QStringLiteral("缺少对应单价，仅显示 Token 用量");
        else state=QStringLiteral("API 估算（USD） · 非实际账单")+
                   (sum.chargedTokens<sum.tokens?QStringLiteral("  ·  未知单价未计入"):QString{});
        if(data_.partial)state+=QStringLiteral("  ·  部分记录不可用");
        status_->setText(state);
        syncQuota();
    }
public:
    UsagePane(const Library& cfg,QWidget* parent):QWidget(parent),cache_(cfg.usage),publish_(cfg.onQuota),agents_(cfg.providers){
        if(!cache_)cache_=std::make_shared<rail::UsageCache>();
        auto* main=new QVBoxLayout(this);main->setContentsMargins(0,0,0,0);main->setSpacing(10);
        auto* grid=new QGridLayout;grid->setSpacing(9);main->addLayout(grid);
        const QString titles[]={QStringLiteral("今日"),QStringLiteral("近 7 天"),QStringLiteral("近 30 天"),QStringLiteral("最近 1 小时")};
        const QColor colors[]={QColor("#6deed3"),QColor("#a8ceff"),QColor("#e2deff"),QColor("#ffd385")};
        const int cols=parent->window()->width()<610?2:4;
        for(int i=0;i<rail::Periods;++i){
            auto* card=periods_[i]=new MeterButton(titles[i],colors[i]);grid->addWidget(card,i/cols,i%cols);
            card->setObjectName("period"+QString::number(i));
            connect(card,&QPushButton::clicked,this,[this,i]{showPeriod(i);});
        }
        quota_=message({},"accountQuota");quota_->setWordWrap(true);main->addWidget(quota_);
        breakdown_=new QWidget;auto* split=new QHBoxLayout(breakdown_);
        split->setContentsMargins(0,0,0,0);split->setSpacing(16);
        auto lane=[&](QString name,QString id,QColor color){
            auto* v=new QVBoxLayout;split->addLayout(v,1);v->setSpacing(4);
            v->addWidget(message(name,"subhead"));
            auto* list=listBox(id,this);list->setItemDelegate(new Ranking(list,color));
            list->setAccessibleName(name);list->setSelectionMode(QAbstractItemView::NoSelection);
            v->addWidget(list,1);return list;
        };
        models_=lane(QStringLiteral("模型"),"modelSpend",QColor("#b9c8ff"));
        projects_=lane(QStringLiteral("项目"),"projectSpend",QColor("#72f0cc"));
        main->addWidget(breakdown_,1);
        status_=message({},"usageStatus");status_->setAlignment(Qt::AlignCenter);status_->setWordWrap(true);
        main->addWidget(status_);showPeriod(range_);
        meter_.setInterval(300);
        connect(&meter_,&QTimer::timeout,this,[this]{
            const auto done=files_?files_->load():0;
            if(cancel_&&done>0)status_->setText(QStringLiteral("统计中  ·  已检查 %1 份记录").arg(done));
        });
    }
    ~UsagePane()override{cancel();}
    void cancel(){
        meter_.stop();files_.reset();
        if(cancel_)cancel_->store(true);
        cancel_.reset();
    }
    bool busy()const{return bool(cancel_);}
    void limits(const rail::Row& r){live_=r;syncQuota();}
    void read(bool force=false){
        const auto now=QDateTime::currentMSecsSinceEpoch();
        if(cancel_||(!force&&data_.at&&now-data_.at<60000))return;
        if(!agents_.contains('c')&&!agents_.contains('a'))return;
        auto stop=cancel_=std::make_shared<std::atomic_bool>(false);
        auto files=files_=std::make_shared<std::atomic_int>(0);
        showPeriod(range_);meter_.start();
        auto* w=new QFutureWatcher<rail::Usage>(this);
        connect(w,&QFutureWatcher<rail::Usage>::finished,this,[this,w,stop]{
            w->deleteLater();if(stop!=cancel_||stop->load())return;
            meter_.stop();files_.reset();cancel_.reset();
            if(!w->isCanceled()){
                data_=w->result();
                if(publish_&&agents_.contains('c'))publish_(data_.quota);
            }
            showPeriod(range_);
        });
        QPromise<rail::Usage> promise;w->setFuture(promise.future());
        QThreadPool::globalInstance()->start([p=std::move(promise),stop,files,agents=agents_,cache=cache_,now]()mutable{
            p.start();p.addResult(cache->scan(agents,now,*stop,files.get()));p.finish();
        },-1);
    }
};
enum SessionRole { AgentRole=Qt::UserRole,ProjectRole,TitleRole,TimeRole,ChatRole,DetailRole,StampRole };
class SessionItem final:public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p,const QStyleOptionViewItem& o,const QModelIndex& index)const override{
        const auto who=index.data(AgentRole).toString().at(0);
        const auto title=index.data(TitleRole).toString();
        const auto project=index.data(ProjectRole).toString();
        const auto time=index.data(TimeRole).toString();
        const auto box=QRectF(o.rect).adjusted(0,2,-2,-2);
        const auto color=accent(who);
        const bool hot=o.state.testFlag(QStyle::State_MouseOver)||o.state.testFlag(QStyle::State_Selected);
        p->save();p->setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        p->setPen(Qt::NoPen);p->setBrush(QColor(159,200,255,hot?49:18));p->drawRoundedRect(box,11,11);
        auto wash=color;wash.setAlpha(28);p->setBrush(wash);
        const auto at=QPointF(box.x()+25.,box.center().y());
        p->drawEllipse(at,15.,15.);symbol(*p,who,at,color);
        const auto line=[&](QString value,QRectF rect,QColor ink,int size,bool right=false){
            QFont font(QStringLiteral("Microsoft YaHei UI"));
            font.setPixelSize(size);font.setWeight(size>12?QFont::DemiBold:QFont::Normal);p->setFont(font);p->setPen(ink);
            p->drawText(rect,Qt::AlignVCenter|Qt::TextSingleLine|(right?Qt::AlignRight:Qt::AlignLeft),
                        p->fontMetrics().elidedText(value,Qt::ElideRight,qFloor(rect.width())));
        };
        line(title,{box.left()+53,box.top()+6,box.width()-161,24},QColor("#f2f8ff"),14);
        line(time,{box.right()-99,box.top()+6,84,24},QColor("#c8d9ed"),12,true);
        const auto owner=label(who);
        const auto legend=project==owner?owner:owner+"   /   "+project;
        const auto detail=index.data(DetailRole).toString();
        const auto width=detail.isEmpty()?0.:qMin(box.width()*.48,258.);
        line(legend,{box.left()+53,box.top()+30,box.width()-width-70,22},color,12);
        if(width>0)line(detail,{box.right()-width-15,box.top()+30,width,22},QColor("#c8d9ed"),12,true);
        p->restore();
    }
};
// Qt omits the native arrow when the popup trigger is borderless. Draw one
// vector mark so high-DPI and dark Windows themes get the same contrast.
class ProjectPicker final:public QComboBox {
    void paintEvent(QPaintEvent* event)override{
        QComboBox::paintEvent(event);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#c7dbf6"),1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.translate(width()-17.,height()*.5);
        if(view()->isVisible())p.rotate(180.);
        p.drawPolyline(QPolygonF{QPointF(-4.,-1.8),QPointF(0.,2.),QPointF(4.,-1.8)});
    }
};
class HistoryWindow final:public Manager {
    Library cfg_;
    QLineEdit* search_;
    QLabel *count_,*empty_;
    QListWidget* list_;
    QPushButton *recent_,*week_,*month_,*sessionsTab_,*costTab_;
    QComboBox* project_;
    QHash<QChar,QPushButton*> agents_;
    QChar agent_;
    QStackedWidget* pages_;
    UsagePane* usage_;
    bool busy_=false,unavailable_=false;
    rail::History displayed_;
    qint64 displayedAt_=-1;
    qint64 period_=rail::monthMs;
    void filter(){
        const auto words=search_->text().simplified().split(' ',Qt::SkipEmptyParts);
        const auto project=project_->currentData().toString();
        int n=0;
        for(int i=0;i<list_->count();++i){
            auto* item=list_->item(i);
            const auto combined=item->text();
            const bool match=displayedAt_-item->data(StampRole).toLongLong()<period_&&
                (agent_.isNull()||QString(agent_)==item->data(AgentRole).toString())&&
                (project.isEmpty()||project==item->data(ProjectRole).toString())&&
                std::all_of(words.cbegin(),words.cend(),[&](const QString& w){return combined.contains(w,Qt::CaseInsensitive);});
            if(item->isHidden()==match)item->setHidden(!match);
            n+=int(match);
        }
        for(auto it=agents_.cbegin();it!=agents_.cend();++it)it.value()->setChecked(it.key()==agent_);
        month_->setChecked(period_==rail::monthMs);week_->setChecked(period_==rail::weekMs);
        recent_->setChecked(period_==1800000);
        count_->setText(QStringLiteral("%1 条").arg(n));
        empty_->setText(busy_?QStringLiteral("读取中…"):unavailable_?QStringLiteral("索引暂不可用，请刷新"):
            !displayed_.isEmpty()?QStringLiteral("没有匹配的会话"):
            cfg_.providers.isEmpty()?QStringLiteral("请在设置中开启本机 Agent"):QStringLiteral("近 30 天无会话记录"));
        empty_->setVisible(n==0);list_->setVisible(n>0);
    }
    void select(bool costs){
        sessionsTab_->setChecked(!costs);costTab_->setChecked(costs);
        pages_->setCurrentIndex(costs?1:0);
        if(costs)usage_->read();
        else{usage_->cancel();search_->setFocus();}
    }
    void buildBrowser(){
        auto* body=new QWidget;pages_->addWidget(body);
        auto* outer=new QVBoxLayout(body);outer->setContentsMargins(0,0,0,0);outer->setSpacing(10);
        auto* row=new QHBoxLayout;row->setSpacing(6);outer->addLayout(row);
        row->addWidget(message(QStringLiteral("会话记录"),"subhead"));
        count_=message({},"count");row->addWidget(count_);row->addStretch();
        auto period=[&](QString title,QString id,qint64 span){
            auto* b=button(title,id);b->setCheckable(true);b->setProperty("chip",true);
            b->setEnabled(!cfg_.providers.isEmpty()||span==rail::monthMs);
            connect(b,&QPushButton::clicked,this,[this,span]{period_=span;filter();list_->scrollToTop();});
            row->addWidget(b);return b;
        };
        recent_=period(QStringLiteral("30 分钟"),"recent",1800000);
        week_=period(QStringLiteral("近 7 天"),"week",rail::weekMs);
        month_=period(QStringLiteral("近 30 天"),"month",rail::monthMs);
        auto* tools=new QGridLayout;tools->setSpacing(8);outer->addLayout(tools);
        const bool narrow=width()<685;
        search_=new QLineEdit;
        search_->setObjectName("sessionSearch");search_->setClearButtonEnabled(true);
        search_->setPlaceholderText(QStringLiteral("搜索标题、项目或模型"));
        search_->setAccessibleName(QStringLiteral("搜索会话"));search_->setMinimumWidth(90);
        tools->addWidget(search_,0,0,1,narrow?2:1);
        auto* bar=new QHBoxLayout;bar->setSpacing(5);tools->addLayout(bar,narrow?1:0,narrow?0:1);
        auto chip=[&](QChar k){
            auto* b=button(k.isNull()?QStringLiteral("全部"):QString(),"agent-"+(k.isNull()?"all":QString(k)));
            b->setCheckable(true);b->setProperty("chip",true);
            if(!k.isNull()){
                b->setFixedSize(33,33);b->setIcon(tintIcon(k));b->setIconSize({23,23});
                b->setStyleSheet("padding:0px;border-radius:16px;");
                b->setAccessibleName(label(k));b->setToolTip(label(k));
            }
            agents_.insert(k,b);bar->addWidget(b);
            connect(b,&QPushButton::clicked,this,[this,k]{agent_=k;filter();list_->scrollToTop();});
        };
        chip({});
        for(const auto k:cfg_.providers)chip(k);
        project_=new ProjectPicker;project_->setObjectName("projectFilter");project_->setAccessibleName(QStringLiteral("筛选项目"));
        project_->addItem(QStringLiteral("全部项目"),QString{});project_->setMinimumContentsLength(5);project_->setMaxVisibleItems(12);
        project_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        project_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);project_->setMinimumWidth(108);
        tools->addWidget(project_,narrow?1:0,narrow?1:2);tools->setColumnStretch(0,3);tools->setColumnStretch(narrow?1:2,2);
        list_=listBox("sessionList",this);list_->setItemDelegate(new SessionItem(list_));
        list_->setSelectionMode(QAbstractItemView::SingleSelection);
        outer->addWidget(list_,1);
        empty_=message({},"empty");empty_->setAlignment(Qt::AlignCenter);
        outer->addWidget(empty_,1);
        connect(search_,&QLineEdit::textChanged,this,[this]{filter();list_->scrollToTop();});
        connect(project_,&QComboBox::currentIndexChanged,this,[this]{filter();list_->scrollToTop();});
        new QShortcut(QKeySequence::Find,this,[this]{select(false);search_->selectAll();});
        filter();
    }
public:
    HistoryWindow(QWidget* host,Library cfg):Manager(host),cfg_(std::move(cfg)){
        const auto bounds=(host?host->screen():screen())->availableGeometry();
        resize(qMin(828,bounds.width()-16),qMin(560,bounds.height()-18));
        setWindowTitle(QStringLiteral("AeroNest · 会话与用量"));setObjectName("sessionHistory");
        setStyleSheet(styleSheet()+QStringLiteral(R"(
          QLabel#subhead {font:bold 15px "Microsoft YaHei UI";}
          QLabel#accountQuota {color:#baf4ef;background:rgba(82,209,198,23);border-radius:11px;padding:9px 12px;}
          QLabel#usageStatus {color:#c0d1e7;font-size:12px;}
          QLineEdit,QComboBox {color:#eef6ff;font:13px "Microsoft YaHei UI";border-radius:11px;
              padding:8px 11px;background:rgba(159,195,248,22);border:1px solid rgba(159,195,248,33);}
          QLineEdit:focus,QComboBox:focus {border-color:rgba(142,210,255,160);}
          QComboBox {padding-right:25px;}
          QComboBox::drop-down {border:0px;width:26px;}
          QComboBox::down-arrow {image:none;width:0px;height:0px;}
          QComboBox QAbstractItemView {background:#162740;color:white;selection-background-color:#334f70;
              border:1px solid #44617f;outline:0px;padding:6px;}
          QPushButton[chip="true"] {border-radius:14px;padding:5px 11px;}
          QPushButton:checked {color:#94e6ff;background:rgba(94,191,254,51);}
          QPushButton[tab="true"] {border-radius:16px;padding:7px 18px;font-weight:bold;}
          QPushButton[tab="true"]:checked {background:#69eadb;color:#072635;}
        )"));
        auto* main=new QVBoxLayout(this);
        main->setContentsMargins(20,15,20,18);main->setSpacing(14);
        auto* header=new QHBoxLayout;header->setSpacing(7);main->addLayout(header);
        if(width()>=635){
            auto* brand=message("AeroNest","heading");brand->setFixedWidth(156);header->addWidget(brand);
        }
        header->addStretch();
        sessionsTab_=button(QStringLiteral("会话"),"sessionsTab");
        costTab_=button(QStringLiteral("配额与费用"),"costsTab");
        for(auto* tab:{sessionsTab_,costTab_}){
            tab->setCheckable(true);tab->setProperty("tab",true);header->addWidget(tab);
            connect(tab,&QPushButton::clicked,this,[this,tab]{select(tab==costTab_);});
        }
        header->addStretch();
        auto* refresh=button(QStringLiteral("刷新"),"refresh");
        auto* settings=button(QStringLiteral("设置"),"settings");
        settings->setVisible(bool(cfg_.settings));
        auto* close=button(QStringLiteral("×"),"close");close->setFixedSize(30,30);
        close->setAccessibleName(QStringLiteral("关闭"));
        for(auto* b:{refresh,settings,close})header->addWidget(b);
        pages_=new QStackedWidget;main->addWidget(pages_,1);
        buildBrowser();usage_=new UsagePane(cfg_,pages_);pages_->addWidget(usage_);
        connect(refresh,&QPushButton::clicked,this,[this]{
            if(cfg_.reload)cfg_.reload();
            if(pages_->currentIndex()==1)usage_->read(true);
        });
        connect(settings,&QPushButton::clicked,this,[this]{
            auto open=cfg_.settings;reject();if(open)open();
        });
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(this,&QDialog::finished,this,[this]{usage_->cancel();});
        new QShortcut(QKeySequence::Refresh,this,[refresh]{refresh->click();});
        select(false);
    }
    void reveal(const QString& id,bool costs){
        select(costs);
        if(id.isEmpty()||costs)return;
        for(int i=0;i<list_->count();++i){
            auto* item=list_->item(i);
            if(item->data(ChatRole).toString()!=id)continue;
            if(item->isHidden()){
                agent_={};period_=rail::monthMs;
                project_->setCurrentIndex(0);search_->clear();filter();
            }
            list_->setCurrentItem(item);
            list_->scrollToItem(item,QAbstractItemView::EnsureVisible);
            break;
        }
    }
    void refresh(const rail::History& notes,qint64 now,bool busy,const rail::Row& quota,bool unavailable){
        usage_->limits(quota);
        if(displayedAt_>=0&&now>=displayedAt_&&now-displayedAt_<15000&&busy==busy_&&unavailable==unavailable_&&displayed_==notes)return;
        displayedAt_=now;displayed_=notes;busy_=busy;unavailable_=unavailable;
        if(pages_->currentIndex()==1&&!busy)usage_->read();
        const auto scroll=list_->verticalScrollBar()->value();
        const auto top=list_->itemAt(4,4);
        const auto anchor=top?top->data(ChatRole).toString():QString{};
        const auto offset=top?list_->visualItemRect(top).top():0;
        const auto selected=list_->currentItem()?list_->currentItem()->data(ChatRole).toString():QString{};
        QSet<QString> unique;
        list_->setUpdatesEnabled(false);
        while(list_->count()>notes.size())delete list_->takeItem(list_->count()-1);
        QListWidgetItem* hold=nullptr;
        for(int i=0;i<notes.size();++i){
            const auto& n=notes.at(i);
            const auto provider=label(n.agent);
            const auto project=n.project.isEmpty()?provider:n.project;
            const auto title=n.title.isEmpty()?QStringLiteral("未命名会话"):n.title;
            const auto id=n.identity();
            unique.insert(project);
            auto* it=i<list_->count()?list_->item(i):new QListWidgetItem(list_);
            it->setSizeHint({0,63});it->setData(AgentRole,QString(n.agent));
            it->setData(TitleRole,title);it->setData(ProjectRole,project);it->setData(ChatRole,id);
            it->setData(StampRole,n.updated);it->setData(TimeRole,rail::relativeTime(n.updated,now));
            QStringList details;
            if(!n.model.isEmpty())details<<n.model;
            if(n.tokens>=0)details<<amount(n.tokens)+" tok";
            it->setData(DetailRole,details.join("   ·   "));
            it->setText((provider+" · "+project+" · "+title+" "+n.model).trimmed());
            it->setToolTip(Qt::convertFromPlainText(it->text()+"\n"+QDateTime::fromMSecsSinceEpoch(n.updated).toString("yyyy-MM-dd HH:mm")));
            if(id==selected)list_->setCurrentItem(it);
            if(id==anchor)hold=it;
        }
        if(!project_->view()->isVisible()){
            QSignalBlocker guard(project_);
            const auto value=project_->currentData();
            QStringList keys=unique.values();keys.sort(Qt::CaseInsensitive);
            project_->clear();project_->addItem(QStringLiteral("全部项目"),QString{});
            for(const auto& key:std::as_const(keys))project_->addItem(key,key);
            project_->setCurrentIndex(qMax(0,project_->findData(value)));
        }
        filter();
        if(scroll>0&&hold&&!hold->isHidden()){
            list_->scrollToItem(hold,QAbstractItemView::PositionAtTop);
            auto* bar=list_->verticalScrollBar();bar->setValue(bar->value()-offset);
        }else list_->verticalScrollBar()->setValue(scroll);
        list_->setUpdatesEnabled(true);
    }
};
} // namespace

QDialog* history(QWidget* host,Library cfg){return new HistoryWindow(host,std::move(cfg));}
void focusHistory(QDialog* d,const QString& id,bool costs){
    if(d)static_cast<HistoryWindow*>(d)->reveal(id,costs);
}
void updateHistory(QDialog* d,const rail::History& notes,qint64 now,bool busy,const rail::Row& quota,bool unavailable){
    if(d)static_cast<HistoryWindow*>(d)->refresh(notes,now,busy,quota,unavailable);
}
