#pragma once
#include "CardVisualStyle.h"
#include "WidgetWeather.hpp"
#include <QDateTime>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace glass_widgets::week_view {
// Independent of desktop coordinates. The same DIP geometry is used by the
// native card and by the offscreen renderer on every supported scale.
inline constexpr int width=306,height=192,folded=48;
inline QSize size(bool compact){return {width,compact?folded:height};}
inline QRect pin(bool compact){return {width-71,compact?8:5,30,32};}
inline QRect fold(bool compact){return {width-38,compact?8:5,30,32};}
inline QRect weatherBox(){return {width-108,29,98,76};}
inline QDate monday(QDate today){return today.addDays(1-today.dayOfWeek());}
inline QFont font(int pixels,QFont::Weight weight=QFont::Normal,bool digits=false){
    auto f=card_visual::labelFont();if(digits)f.setFamily(QStringLiteral("Segoe UI Variable Display"));
    f.setPixelSize(pixels);f.setWeight(weight);return f;
}
inline void weatherGlyph(QPainter& p,QPointF at,Conditions value){
    p.save();p.translate(at);p.setPen(Qt::NoPen);
    const bool clear=value.code==0,partly=value.code==1||value.code==2;
    if(clear||partly){
        p.save();p.translate(partly?QPointF(9,-6):QPointF(0,0));
        QLinearGradient sun(0,-14,0,15);
        sun.setColorAt(0,value.day?QColor("#fff29c"):QColor("#fffef7"));
        sun.setColorAt(1,value.day?QColor("#ffae1d"):QColor("#a7caff"));
        QPainterPath shape;const qreal r=clear?15.:12.;
        shape.addEllipse(QPointF(),r,r);
        if(!value.day){
            QPainterPath shadow;shadow.addEllipse(QPointF(6,-5),r*.88,r*.88);shape=shape.subtracted(shadow);
        }
        p.fillPath(shape,sun);p.restore();
    }
    if(!clear){
        p.translate(partly?-4:0,partly?5:-3);
        QPainterPath cloud;cloud.setFillRule(Qt::WindingFill);
        cloud.addEllipse(QPointF(-4,-3),10,10);cloud.addEllipse(QPointF(7,-1),8,8);
        cloud.addRoundedRect(QRectF(-19,-5,38,15),7.5,7.5);
        QLinearGradient mist(0,-12,0,10);mist.setColorAt(0,QColor("#ffffff"));mist.setColorAt(1,QColor("#dceeff"));
        p.fillPath(cloud.translated(0,2),QColor(16,65,106,32));p.fillPath(cloud,mist);
        if(value.code>=51){
            const bool snow=(value.code>=71&&value.code<=77)||value.code==85||value.code==86;
            if(value.code>=95){
                p.setBrush(QColor("#ffbf33"));p.drawPolygon(QPolygonF{{-1,6},{6,6},{1,12},{5,12},{-5,22},{-2,15},{-6,15}});
            }else for(int i=-1;i<=1;++i){
                if(snow){p.setBrush(Qt::white);p.drawEllipse(QPointF(i*9,15),2.1,2.1);}
                else {p.setPen(QPen(QColor("#3387e3"),2.5,Qt::SolidLine,Qt::RoundCap));p.drawLine(QPointF(i*9+1,13),QPointF(i*9-1,18));}
            }
        }else if(value.code>=45){
            p.setPen(QPen(QColor(234,247,255,220),2.,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(-14,14,12,14);p.drawLine(-9,18,15,18);
        }
    }
    p.restore();
}
inline void calendarGlyph(QPainter& p,QPointF at,int day){
    p.save();p.translate(at);p.setPen(Qt::NoPen);
    p.setBrush(QColor(22,62,100,25));p.drawRoundedRect(QRectF(-18,-15,36,35),9,9);
    QLinearGradient sheet(0,-12,0,18);sheet.setColorAt(0,QColor("#ffffff"));sheet.setColorAt(1,QColor("#ddeeff"));
    p.setBrush(sheet);p.drawRoundedRect(QRectF(-18,-17,36,35),9,9);
    p.setBrush(QColor("#2678db"));p.drawRoundedRect(QRectF(-18,-17,36,11),6,6);p.drawRect(QRectF(-18,-11,36,4));
    p.setPen(QPen(QColor("#bcdcff"),3.,Qt::SolidLine,Qt::RoundCap));p.drawLine(-9,-19,-9,-14);p.drawLine(9,-19,9,-14);
    p.setPen(QColor("#163b65"));p.setFont(font(16,QFont::Bold,true));
    p.drawText(QRectF(-18,-8,36,25),Qt::AlignCenter,QString::number(day));p.restore();
}
inline void paint(QPainter& p,const Week& state,QDateTime now,std::optional<Conditions> value,
                  bool hovering=false,QPoint mouse={-1,-1}){
    using namespace card_visual;
    p.save();p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
    const bool compact=state.collapsed;
    const QRectF b(QPointF(),size(compact));const auto fg=foreground(state.style),dim=secondaryInk(fg);
    filePane(p,b,compact?17:24,state.style);
    const auto today=now.date();const auto hour=now.time().toString("HH:mm");
    const auto names=QStringLiteral("一二三四五六日");
    const auto weekday=QStringLiteral("星期")+names.at(today.dayOfWeek()-1);
    const auto left=Qt::AlignVCenter|Qt::AlignLeft;
    if(compact){
        p.setFont(font(24,QFont::DemiBold,true));ink(p,{18,0,81,folded},left,hour,fg);
        p.setFont(font(13,QFont::Medium));ink(p,{101,0,129,folded},left,today.toString("M/d  ")+weekday,fg);
    }else{
        p.setFont(font(14,QFont::DemiBold));
        ink(p,{23,17,180,24},left,today.toString(QStringLiteral("yyyy 年 M 月")),dim);
        auto clockFont=font(52,QFont::DemiBold,true);clockFont.setLetterSpacing(QFont::AbsoluteSpacing,-1.25);
        p.setFont(clockFont);ink(p,{20,34,180,68},left,hour,fg);
        const auto point=QPointF(width-56,56);
        if(value)weatherGlyph(p,point,*value);else calendarGlyph(p,point,today.day());
        const QString summary=value?QStringLiteral("%1   %2°").arg(conditionsText(value->code)).arg(value->celsius):weekday;
        p.setFont(font(13,QFont::Medium));ink(p,{width-105,78,98,22},Qt::AlignCenter,summary,dim);
        divider(p,b.adjusted(5,0,-5,0),109,fg);
        const auto first=monday(today);
        const qreal pitch=(width-40.)/7.;
        for(int n=0;n!=7;++n){
            const auto day=first.addDays(n);const bool active=day==today;
            const qreal x=20+(n+.5)*pitch;
            if(active){
                p.setPen(Qt::NoPen);p.setBrush(QColor(16,93,175,24));p.drawRoundedRect(QRectF(x-16,125,32,54),16,16);
                QLinearGradient shade(0,122,0,176);shade.setColorAt(0,QColor("#3086ed"));shade.setColorAt(1,QColor("#1267cf"));
                p.setBrush(shade);p.drawRoundedRect(QRectF(x-16,122,32,54),16,16);
            }
            p.setFont(card_text::songFont(font(12,active?QFont::DemiBold:QFont::Normal)));p.setPen(active?QColor(Qt::white):dim);
            p.drawText(QRectF(x-16,124,32,22),Qt::AlignCenter,QString(names.at(n)));
            p.setFont(font(15,active?QFont::Bold:QFont::DemiBold,true));p.setPen(active?QColor(Qt::white):fg);
            p.drawText(QRectF(x-16,146,32,24),Qt::AlignCenter,QString::number(day.day()));
        }
    }
    if(compact||hovering||state.pinned)
        action(p,Symbol::Pin,pin(compact),fg,state.pinned,false,pin(compact).contains(mouse));
    if(compact||hovering)action(p,compact?Symbol::Down:Symbol::Up,fold(compact),fg,false,false,fold(compact).contains(mouse));
    p.restore();
}
} // namespace glass_widgets::week_view
