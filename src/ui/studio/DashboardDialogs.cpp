#include "Dashboard.hpp"
#include <QComboBox>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QPromise>
#include <QStackedWidget>
#include <QThreadPool>
#include <QBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QDateTime>
#include <QLineEdit>
#include <QTextDocument>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QWindow>
#include <utility>

namespace studio::board {
namespace {
using rail::Options;

class Manager : public QDialog {
    glass::Backdrop frost_{*this,[this]{ return glass::Shape{QRectF(rect()),21.}; }};
public:
    explicit Manager(QWidget* parent):QDialog(parent,Qt::Dialog|Qt::FramelessWindowHint){
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_DeleteOnClose);
        setAttribute(Qt::WA_QuitOnClose,false);
        setWindowTitle(QStringLiteral("AeroNest · 管理组件"));
        setObjectName("workspaceEditor");
        const auto available=(parent?parent->screen():screen())->availableGeometry().size();
        resize(qMin(514,available.width()-20),qMin(622,available.height()-24));
        setStyleSheet(QStringLiteral(R"(
          QLabel, QPushButton, QListWidget { color:#edf5ff; font:13px "Microsoft YaHei UI"; background:transparent; }
          QLabel#heading { font:bold 20px "Microsoft YaHei UI"; }
          QLabel#count { color:#94e1fe; font:12px "Microsoft YaHei UI"; background:#233e59; border-radius:11px; padding:3px 10px; }
          QLabel#error { color:#ffb998; }
          QListWidget { border:none; outline:0; padding:0; }
          QListWidget::item { background:transparent; padding:0; border:none; }
          QScrollBar:vertical { background:transparent; width:6px; }
          QScrollBar::handle:vertical {background:#536780;border-radius:3px;min-height:25px;}
          QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0px;}
          QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
          QPushButton { background:rgba(165,201,246,26); border:1px solid transparent; border-radius:10px; padding:7px 14px; }
          QPushButton:hover { background:rgba(185,216,255,54); }
          QPushButton:pressed { background:rgba(127,179,246,80); }
          QPushButton#reset { background:transparent; color:#bdcfe7; padding:7px 6px; }
          QPushButton#reset:hover { color:white; }
          QPushButton#close { background:transparent; color:#c5daef; padding:0; font:21px "Segoe UI"; }
          QPushButton#close:hover { background:rgba(239,171,167,40); color:#ffc0b3; }
          QPushButton#primary { color:#0c2038; background:#83dafa; font-weight:bold; padding:7px 20px; }
          QPushButton#primary:hover { background:#a6e8ff; }
          QPushButton#primary:pressed { background:#5dbada; }
          QPushButton:disabled { background:rgba(136,158,213,16); color:#7d8eab; }
          QPushButton:focus {border-color:#67c3eb;}
        )"));
    }
protected:
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const glass::Shape outline{QRectF(rect()),21.};
        glass::film(p,outline,glass::Finish::Translator,frost_.solid());
        QLinearGradient g(0,0,width(),height());
        g.setColorAt(0,QColor(43,77,119,74));g.setColorAt(.4,QColor(13,25,48,106));
        g.setColorAt(1,QColor(30,35,67,120));
        p.setPen(Qt::NoPen);p.setBrush(g);p.drawRoundedRect(outline.box,21.,21.);
    }
    void mousePressEvent(QMouseEvent* e) override{
        if(e->button()==Qt::LeftButton&&e->position().y()<84&&windowHandle()&&windowHandle()->startSystemMove()){
            e->accept();return;
        }
        QDialog::mousePressEvent(e);
    }
    bool nativeEvent(const QByteArray& type,void* msg,qintptr* result) override{
        frost_.nativeMessage(msg);return QDialog::nativeEvent(type,msg,result);
    }
};

QString detail(QChar id){
    switch(id.unicode()){
    case 'i':return QStringLiteral("读取反重力的本机会话状态");
    case 'h':return QStringLiteral("读取 Hermes 的本机会话状态与用量");
    case 'd':return QStringLiteral("读取 DSH 的本机会话状态与用量");
    case 'r':return QStringLiteral("搜索本机 Agent 近 30 天的会话");
    case 'b':return QStringLiteral("订阅配额和 API 费用估算");
    case 'p':return QStringLiteral("显示本机开发端口，点击复制地址");
    case 'g':return QStringLiteral("分支与改动");
    case 's':return QStringLiteral("资源与网速");
    case 't':return QStringLiteral("机器与 AI 翻译");
    case 'f':return QStringLiteral("番茄钟与正计时");
    default:return QStringLiteral("Agent 标签");
    }
}
QRectF toggleBox(const QRect& r){
    return {qreal(r.right()-50),r.y()+r.height()*.5-10,36.,20.};
}
class Component final:public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p,const QStyleOptionViewItem& o,const QModelIndex& index) const override{
        p->save();
        p->setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        const auto id=index.data(Qt::UserRole).toString().at(0);
        const auto tone=accent(id);
        const bool selected=o.state.testFlag(QStyle::State_Selected);
        const bool over=o.state.testFlag(QStyle::State_MouseOver);
        const bool on=index.data(Qt::CheckStateRole).toInt()==Qt::Checked;
        const auto r=QRectF(o.rect).adjusted(1,2,-1,-2);
        const auto cy=r.center().y(),left=r.left();
        p->setPen(selected?QPen(QColor(119,205,255,111),1.):QPen(Qt::NoPen));
        p->setBrush(selected?QColor(92,173,230,51):QColor(175,207,255,over?37:19));p->drawRoundedRect(r,12,12);
        p->setPen(Qt::NoPen);p->setBrush(QColor(169,193,218,over?220:129));
        for(int i:{0,1})for(int j:{-1,0,1})p->drawEllipse(QPointF(left+13.+4*i,cy+4*j),1.14,1.14);
        auto wash=tone;wash.setAlpha(26);
        p->setBrush(wash);p->drawRoundedRect(QRectF{left+29.,cy-14.,28.,28.},9.,9.);
        symbol(*p,id,{left+43.,cy},tone,1.12);
        const auto sw=toggleBox(o.rect);
        const auto room=sw.x()-left-78;
        QFont f(QStringLiteral("Microsoft YaHei UI"));f.setPixelSize(14);f.setWeight(QFont::DemiBold);
        p->setFont(f);p->setPen(on?QColor("#f4f8ff"):QColor("#b9c8dd"));
        p->drawText(QRectF{left+69,r.y(),room,r.height()},Qt::AlignVCenter|Qt::AlignLeft,
                    p->fontMetrics().elidedText(label(id),Qt::ElideRight,int(room)));
        p->setPen(Qt::NoPen);p->setBrush(on?QColor("#85deff"):QColor("#4a5a72"));p->drawRoundedRect(sw,10,10);
        p->setBrush(on?QColor("#10243b"):QColor("#c4d1e4"));p->drawEllipse(QPointF(sw.x()+(on?26:10),cy),7.,7.);
        p->restore();
    }
    bool editorEvent(QEvent* event,QAbstractItemModel* model,const QStyleOptionViewItem& o,const QModelIndex& index) override{
        if(event->type()==QEvent::MouseButtonRelease){
            auto* mouse=static_cast<QMouseEvent*>(event);
            if(mouse->button()!=Qt::LeftButton||!toggleBox(o.rect).adjusted(-8,-8,8,8).contains(mouse->position()))return false;
        }else if(event->type()==QEvent::KeyPress){
            auto* key=static_cast<QKeyEvent*>(event);
            if(key->key()!=Qt::Key_Space||key->isAutoRepeat())return false;
        }else return false;
        const bool on=index.data(Qt::CheckStateRole).toInt()==Qt::Checked;
        return model->setData(index,on?Qt::Unchecked:Qt::Checked,Qt::CheckStateRole);
    }
};
QLabel* message(const QString& text,const QString& name){
    auto* l=new QLabel(text);l->setTextFormat(Qt::PlainText);l->setObjectName(name);return l;
}
QPushButton* button(const QString& title,const QString& name){
    auto* b=new QPushButton(title);b->setObjectName(name);b->setCursor(Qt::PointingHandCursor);b->setAutoDefault(false);
    return b;
}
#include "Library.inc"

QDialog* editor(QWidget* owner,const QString& order,std::function<QString(QString)> save){
    auto* d=new Manager(owner);
    auto* v=new QVBoxLayout(d);v->setContentsMargins(20,16,20,18);v->setSpacing(8);
    auto* header=new QHBoxLayout;v->addLayout(header);
    auto* count=message({},"count");auto* close=button(QStringLiteral("×"),"close");close->setFixedSize(30,30);
    close->setAccessibleName(QStringLiteral("关闭"));QObject::connect(close,&QPushButton::clicked,d,&QDialog::reject);
    header->addWidget(message(QStringLiteral("管理组件"),"heading"));header->addSpacing(4);header->addWidget(count);
    header->addStretch();header->addWidget(close);
    auto* list=new QListWidget;v->addWidget(list,1);
    list->setObjectName("widgetOrder");list->setAccessibleName(QStringLiteral("组件顺序，空格键切换显示"));
    list->setItemDelegate(new Component(list));list->setMouseTracking(true);list->setUniformItemSizes(true);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setDragDropMode(QAbstractItemView::InternalMove);list->setDefaultDropAction(Qt::MoveAction);
    list->setSelectionMode(QAbstractItemView::SingleSelection);list->setSpacing(0);
    list->viewport()->setAutoFillBackground(false);
    auto* warning=message({},"error");warning->setWordWrap(true);warning->hide();v->addWidget(warning);
    auto* foot=new QHBoxLayout;foot->setSpacing(7);v->addLayout(foot);
    auto* up=button(QStringLiteral("上移"),"up");auto* down=button(QStringLiteral("下移"),"down");
    auto* reset=button(QStringLiteral("恢复默认"),"reset");
    auto* cancel=button(QStringLiteral("取消"),"cancel");auto* ok=button(QStringLiteral("应用"),"primary");
    foot->addWidget(up);foot->addWidget(down);foot->addWidget(reset);foot->addStretch();
    foot->addWidget(cancel);foot->addWidget(ok);
    auto refresh=[=]{
        int total=0;
        for(int i=0;i<list->count();++i)if(list->item(i)->checkState()==Qt::Checked)++total;
        count->setText(QStringLiteral("%1 / %2").arg(total).arg(list->count()));
        up->setEnabled(list->currentRow()>0);down->setEnabled(list->currentRow()>=0&&list->currentRow()<list->count()-1);
        if(total>0)warning->hide();
    };
    auto fill=[list,refresh](QString active){
        QSignalBlocker guard(list);
        list->clear();QString items=active;
        for(auto id:Options::catalog())if(!items.contains(id))items+=id;
        for(auto id:items){
            auto* item=new QListWidgetItem(label(id),list);item->setSizeHint({0,44});
            item->setData(Qt::UserRole,QString(id));item->setToolTip(label(id)+QStringLiteral(" · ")+detail(id));
            item->setData(Qt::AccessibleDescriptionRole,detail(id));
            item->setFlags((item->flags()|Qt::ItemIsUserCheckable|Qt::ItemIsDragEnabled)&~Qt::ItemIsDropEnabled);
            item->setCheckState(active.contains(id)?Qt::Checked:Qt::Unchecked);
        }
        list->setCurrentRow(0);list->scrollToTop();refresh();
    };
    fill(order);list->setFocus();
    auto move=[list,refresh](int delta){
        const int from=list->currentRow(),to=from+delta;
        if(from>=0&&to>=0&&to<list->count()){
            auto* it=list->takeItem(from);list->insertItem(to,it);list->setCurrentRow(to);list->scrollToItem(it);refresh();
        }
    };
    QObject::connect(list,&QListWidget::itemChanged,d,refresh);
    QObject::connect(list,&QListWidget::currentRowChanged,d,refresh);
    QObject::connect(list->model(),&QAbstractItemModel::rowsMoved,d,refresh);
    up->setToolTip(QStringLiteral("上移  Alt + ↑"));down->setToolTip(QStringLiteral("下移  Alt + ↓"));
    new QShortcut(QKeySequence(Qt::ALT|Qt::Key_Up),d,[move]{move(-1);});
    new QShortcut(QKeySequence(Qt::ALT|Qt::Key_Down),d,[move]{move(1);});
    QObject::connect(up,&QPushButton::clicked,d,[move]{move(-1);});
    QObject::connect(down,&QPushButton::clicked,d,[move]{move(1);});
    QObject::connect(reset,&QPushButton::clicked,d,[fill,warning]{fill(Options::defaults());warning->hide();});
    QObject::connect(cancel,&QPushButton::clicked,d,&QDialog::reject);
    QObject::connect(ok,&QPushButton::clicked,d,[list,d,save=std::move(save),warning]{
        QString next;
        for(int n=0;n<list->count();++n)if(list->item(n)->checkState()==Qt::Checked)
            next+=list->item(n)->data(Qt::UserRole).toString();
        const auto error=Options::validWidgets(next)&&save?save(next):QStringLiteral("请至少保留一个组件。");
        if(error.isEmpty())d->accept();else{warning->setText(error);warning->show();}
    });
    return d;
}

} // namespace studio::board
