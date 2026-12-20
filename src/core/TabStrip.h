#pragma once
#include "CardVisualStyle.h"
#include "TabPosition.h"
#include <QVector>
#include <algorithm>

// DIPs shared by painting, click targets and overflow, also while folded.
namespace card_tabs {
enum class Command { Select, Merge, Detach, Dissolve, Create,
                     TabsTop, TabsLeft, TabsRight };
struct Label { QString id, text; bool grid=false; };
using Labels=QVector<Label>;
inline QString fallback(bool grid){
    return grid?QStringLiteral("快捷方式"):QStringLiteral("文件");
}
inline QFont labelFont(){
    auto font=card_visual::titleFont();font.setPixelSize(14);return font;
}
inline QFont pocketFont(){return labelFont();}
inline qreal pocketWidth(const QString& title){
    return qBound(112.,qCeil(card_text::advance(title,pocketFont()))+76.,184.);
}
inline QRectF pocketText(const QRectF& b){
    return {b.left()+56.,b.top()+6.,qMax(0.,b.width()-69.),44.};
}
constexpr int More=-2, None=-1;
struct Layout {
    int first=0,count=0;
    qreal left=0,top=0,width=0;
    QRectF more,rail,body;
    bool showCount=false;
    bool vertical()const{return !rail.isEmpty();}
    static constexpr qreal pitch=34.,rowHeight=30.;
    bool overRail(QPointF point)const{return vertical()&&rail.contains(point);}
    QRectF box(int index)const{
        if(index==More)return more;
        if(index<first||index>=first+count)return {};
        if(vertical())return {left,top+(index-first)*pitch,width,rowHeight};
        return {left+(index-first)*(width+4.),top,width,28.};
    }
    int hit(QPointF pt)const{
        if(!more.isEmpty()&&more.contains(pt))return More;
        for(int i=first;i<first+count;++i)if(box(i).contains(pt))return i;
        return None;
    }
};
struct Strip {
    Labels labels;
    Position position=Position::Top;
    int current=-1,hot=None,pressed=None;
    bool grouped()const{return labels.size()>1&&current>=0&&current<labels.size();}
    Layout layout(const QRectF& b)const{
        Layout out;out.body=b;
        if(!grouped())return out;
        const int n=int(labels.size());
        // Keep the compact horizontal selector on a folded group. The body
        // shares the original 42 DIP header; only its horizontal extent changes.
        if(position!=Position::Top&&b.width()>=216.&&b.height()>=128.){
            const bool left=position==Position::Left;
            const qreal width=std::min(b.width()-132.,qBound(88.,qreal(qRound(b.width()*.27)),148.));
            out.rail={left?b.left():b.right()-width,b.top()+42.,width,b.height()-42.};
            if(left)out.body.setLeft(out.rail.right());else out.body.setRight(out.rail.left());
            out.left=out.rail.left()+8.;out.top=out.rail.top()+8.;out.width=width-16.;
            out.showCount=b.width()>=242.;
            const int capacity=int((out.rail.height()-18.+4.)/Layout::pitch);
            out.count=n<=capacity?n:capacity-1; // last slot opens the complete list
            out.first=std::clamp(current-(out.count-1)/2,0,n-out.count);
            if(out.count<n)out.more={out.left,out.top+out.count*Layout::pitch,out.width,Layout::rowHeight};
            return out;
        }
        out.showCount=b.width()>=456.;
        out.left=b.left()+12.;out.top=b.top()+7.;
        auto available=b.width()-12.-(out.showCount?141.:72.);
        if(available<26.)return out;
        if(available<n*77.-4.){
            out.more={out.left+available-26.,out.top,26.,28.};
            available-=30.;
        }
        if(available<30.)return out;
        out.count=out.more.isEmpty()?n:std::min(n,std::max(1,int((available+4.)/74.)));
        out.first=std::clamp(current-(out.count-1)/2,0,n-out.count);
        out.width=std::min(144.,(available+4.)/out.count-4.);
        if(!out.more.isEmpty()&&out.count==n)out.more={};
        return out;
    }
    QRectF textBox(QRectF box)const{
        return box.adjusted(box.width()>=88.?23.:6.,0,-5.,0);
    }
    void paint(QPainter& p,const QRectF& b,const QColor& fg)const{
        const auto geometry=layout(b);
        const auto accent=card_visual::accentInk(fg);
        const bool light=fg.lightness()<128;
        p.save();p.setFont(labelFont());
        if(geometry.vertical()){
            const qreal x=position==Position::Left?geometry.rail.right():geometry.rail.left();
            auto line=fg;line.setAlpha(light?31:45);
            p.setPen(QPen(line,.8));
            p.drawLine(QPointF(x,geometry.rail.top()+8.),QPointF(x,geometry.rail.bottom()-12.));
        }
        for(int i=geometry.first;i<geometry.first+geometry.count;++i){
            const auto box=geometry.box(i);
            const bool active=i==current;
            if(active||i==hot||i==pressed){
                QColor fill=light?QColor(255,255,255):QColor(190,225,255);
                fill.setAlpha(i==pressed?(light?195:67):active?(light?151:48):(light?79:29));
                p.setBrush(fill);
                p.setPen(QPen(QColor(255,255,255,active?(light?145:65):18),.7));
                p.drawRoundedRect(box,9.,9.);
            }
            const auto ink=active?accent:fg;
            const auto& item=labels.at(i);
            const bool glyph=box.width()>=88.;
            if(glyph)card_visual::symbol(p,item.grid?card_visual::Symbol::Grid:card_visual::Symbol::Folder,
                                         {box.left()+5.,box.center().y()-7.,14.,14.},ink);
            const auto text=textBox(box);
            p.save();p.setClipRect(text,Qt::IntersectClip);
            card_visual::ink(p,text,(glyph?Qt::AlignLeft:Qt::AlignHCenter)|Qt::AlignVCenter|Qt::TextSingleLine,
                card_text::elide(item.text,p.font(),Qt::ElideRight,text.width()),ink);
            p.restore();
            if(active){
                p.setPen(Qt::NoPen);p.setBrush(accent);
                if(geometry.vertical()){
                    const qreal x=position==Position::Left?box.left()-1.:box.right()-2.;
                    p.drawRoundedRect(QRectF(x,box.center().y()-8.,3.,16.),1.5,1.5);
                }else p.drawRoundedRect(QRectF(box.center().x()-9.,box.bottom()+1.5,18.,2.),1.,1.);
            }
        }
        if(!geometry.more.isEmpty()){
            p.setPen(Qt::NoPen);
            if(hot==More||pressed==More){p.setBrush(card_visual::selectionTint(fg));p.drawRoundedRect(geometry.more,8.,8.);}
            p.setBrush(fg);
            for(int i=-1;i<=1;++i)p.drawEllipse(geometry.more.center()+QPointF(4.5*i,0),1.35,1.35);
        }
        p.restore();
    }
};
} // namespace card_tabs
