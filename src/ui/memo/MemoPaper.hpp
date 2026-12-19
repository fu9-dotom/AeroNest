#pragma once
#include "MemoTypes.hpp"
#include <QFont>
#include <QFontDatabase>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <algorithm>

namespace memo::paper {
// All dimensions are logical pixels. The tape belongs to the same translucent
// window: it never creates another desktop window or alters the saved bounds.
inline constexpr int top=14, header=40, textStart=22, rowPad=11;
inline bool lightPaper(const QColor& c) {
    return c.red()*299+c.green()*587+c.blue()*114>=137000;
}
inline QColor ink(const Style& style) {
    if(!lightPaper(style.color))return QColor("#FFF9EB");
    return style.color==QColor("#FFF3BF")?QColor("#383222"):QColor("#202737");
}
inline QColor quiet(const QColor& text) {
    if(text.lightness()>128)return QColor("#D6DFED");
    return text==QColor("#383222")?QColor("#706038"):QColor("#38495C");
}
inline QColor blue(const QColor& text) {
    return text.lightness()<128?QColor("#215A9D"):QColor("#B5DEFF");
}
inline QColor alert(const QColor& text) {
    return text.lightness()<128?QColor("#A33129"):QColor("#FFD2C9");
}
inline QColor faint(QColor c,int alpha) { c.setAlpha(alpha);return c; }

inline QFont ui(int px,QFont::Weight weight=QFont::Normal) {
    QFont f;
    f.setFamilies({QStringLiteral("Segoe UI Variable Text"),QStringLiteral("Segoe UI"),
                   QStringLiteral("Microsoft YaHei UI")});
    f.setPixelSize(px);f.setWeight(weight);
    return f;
}
inline QFont writing(int px,bool bold=false) {
    // Standard Windows, optional Chinese fonts and Office have different
    // family names. Resolve once, without probing files or installing fonts.
    static const auto family=[]{
        for(const auto* name:{"STKaiti","华文楷体","KaiTi","楷体","FangSong","仿宋"}){
            const QString item=QString::fromUtf8(name);
            if(QFontDatabase::hasFamily(item))return item;
        }
        return QStringLiteral("Microsoft YaHei UI");
    }();
    QFont f;f.setFamilies({family,QStringLiteral("Microsoft YaHei UI"),QStringLiteral("Segoe UI")});
    f.setPixelSize(px);f.setWeight(bold?QFont::Bold:QFont::Normal);
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}
inline const QImage& tooth() {
    // Fixed 16 KiB tile. Reuse the same flecks on every repaint and scale.
    static const QImage tile=[]{
        QImage image(64,64,QImage::Format_ARGB32_Premultiplied);
        quint32 seed=3407;
        for(int y=0;y<64;++y){
            auto* line=reinterpret_cast<QRgb*>(image.scanLine(y));
            for(int x=0;x<64;++x){
                seed=seed*1664525u+1013904223u;
                const int a=int(seed>>30);
                line[x]=(seed&0x10000u)?qRgba(a,a,a,a):qRgba(0,0,0,a);
            }
        }
        return image;
    }();
    return tile;
}
inline void washi(QPainter& p,qreal center) {
    p.save();p.translate(center,top+1);p.rotate(-3.5);
    QPainterPath strip;strip.moveTo(-41,-11);strip.lineTo(41,-11);
    for(int i=1;i<=8;++i)strip.lineTo(i%2?39.5:41.,-11.+i*2.75);
    strip.lineTo(-41,11);
    for(int i=1;i<=8;++i)strip.lineTo(i%2?-39.5:-41.,11.-i*2.75);
    strip.closeSubpath();
    p.fillPath(strip,QColor(255,216,126,167));
    p.setClipPath(strip,Qt::IntersectClip);
    p.setPen(QPen(QColor(255,249,204,48),2.6));
    for(int i=-47;i<50;i+=6)p.drawLine(i+4,-13,i-5,13);
    p.restore();
}
inline void sheet(QPainter& p,const QRectF& bounds,const Style& style,bool folded) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF page=bounds.adjusted(.5,folded?.5:top+.5,-.5,folded?-.5:-5.5);
    if(page.height()<1){p.restore();return;}
    const qreal radius=folded?8.:10.;
    const QColor c=style.color;
    const bool cream=c==QColor("#FFF3BF");
    const int alpha=qRound(255*(1.-style.transparency/100.));
    QPainterPath face;face.addRoundedRect(page,radius,radius);
    if(!folded){
        // Only paint the exposed edge. Multiple translucent full-size sheets
        // would change the user's opacity setting in the middle of the page.
        p.save();
        auto edge=page.adjusted(2.,0.,-1.,5.);
        QPainterPath leaves;leaves.addRoundedRect(edge,radius,radius);
        p.setClipPath(leaves.subtracted(face),Qt::IntersectClip);
        QLinearGradient lip(0,page.bottom(),0,edge.bottom());
        lip.setColorAt(0,faint(c.darker(122),alpha));lip.setColorAt(.52,faint(c,alpha));
        lip.setColorAt(.65,faint(c.darker(108),alpha));lip.setColorAt(1,faint(c.lighter(106),alpha));
        p.fillRect(QRectF(edge.left(),page.bottom()-radius,edge.width(),radius+6),lip);
        p.restore();
    }
    QLinearGradient wash(page.topLeft(),page.bottomRight());
    wash.setColorAt(.04,faint(cream?QColor("#FFF8D7"):c.lighter(105),alpha));
    wash.setColorAt(.73,faint(c,alpha));
    wash.setColorAt(1.,faint(cream?QColor("#FFEB9F"):c.darker(104),alpha));
    p.fillPath(face,wash);
    if(!folded){
        p.save();p.setOpacity(alpha/255.);p.fillPath(face,QBrush(tooth()));p.restore();
    }
    p.setPen(QPen(QColor(255,255,251,qMin(alpha,132)),.85));p.setBrush(Qt::NoBrush);
    p.drawPath(face);
    if(!folded)washi(p,page.center().x());
    p.restore();
}
inline void stroke(QPainter& p,qreal left,qreal y,qreal span,QColor color) {
    if(span<3)return;
    p.save();p.setRenderHint(QPainter::Antialiasing);
    const qreal lift=qMin(3.5,span*.05);
    QPainterPath mark;mark.moveTo(left,y+lift*.6);
    mark.cubicTo(left+span*.2,y-lift*.37,left+span*.75,y-lift,left+span,y-lift*.2);
    mark.cubicTo(left+span*.66,y-lift*.2,left+span*.27,y+1,left,y+lift*.6);
    p.fillPath(mark,color);p.restore();
}
inline void eye(QPainter& p,QPointF center,QColor color,bool visible) {
    p.save();p.translate(center);
    p.setBrush(Qt::NoBrush);p.setPen(QPen(color,1.45,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if(visible) {
        QPainterPath lid;lid.moveTo(-7.4,0);lid.cubicTo(-3.2,-7.,3.4,-7.,7.4,0);
        lid.cubicTo(3.4,7.,-3.2,7.,-7.4,0);p.drawPath(lid);
        p.drawEllipse(QPointF(),2.,2.);
    } else {
        QPainterPath lid;lid.moveTo(-7.4,-2.);lid.cubicTo(-3.2,4.,3.4,4.,7.4,-2.);
        p.drawPath(lid);p.drawLine(0,3,0,5);p.drawLine(-5,1,-7,3);p.drawLine(5,1,7,3);
    }
    p.restore();
}
} // namespace memo::paper
