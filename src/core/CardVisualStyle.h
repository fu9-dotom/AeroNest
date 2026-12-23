#pragma once

#include <QFont>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QStringList>
#include <QTextLayout>
#include <cstdint>
#include "CardAppearance.h"
#include "CardText.h"

#define AC_GLASS_VISUAL_STYLE_2026 1
#define CARD_CLEAR_MATERIAL_2026 1
#define CARD_CLEAR_TILE_2026 1

// Paint-only helpers. Every effect is clipped to the supplied native target.
namespace card_visual {
// Per-GUI-thread paint policy: the Windows desktop icon metrics, card
// ownership, stored colour, hit boxes and scroll geometry remain untouched.
enum class Surface { Classic, Mist, Crystal };
struct Finish {Surface surface=Surface::Classic;qreal scale=1.;bool lift=false;};
inline thread_local Finish finish;
inline constexpr const char* kMaterialStyle="AERONEST_ICE_V4";
// Only the material is configurable: the layered window stays at alpha 255,
// and glyphs, labels, borders and input geometry are never faded with it.
inline QColor materialColor(const QColor& base,int referenceAlpha,
                            const card_appearance::Settings& settings) {
    const auto tint=settings.color;
    const auto blend=[](int source,int user){return qRound(source*.24+user*.76);};
    const qreal transparency=settings.transparency/100.0;
    // At 0% every material pixel is opaque; the gentle opacity gradient
    // returns as transparency increases, rather than fading the whole window.
    const qreal gradient=1.0+transparency*(base.alpha()/qreal(referenceAlpha)-1.0);
    const int alpha=qBound(1,qRound(255.0*(1.0-transparency)*gradient),255);
    return QColor(blend(base.red(),tint.red()),blend(base.green(),tint.green()),
                  blend(base.blue(),tint.blue()),alpha);
}
// A single deterministic 16 KiB texture, shared by both card shapes. It adds
// quiet material grain without screen sampling, native blur, or an idle timer.
inline const QImage& frostGrain() {
    static const QImage texture=[] {
        QImage image(64,64,QImage::Format_ARGB32_Premultiplied);
        std::uint32_t seed=0x6d2b79f5u;
        for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x){
            seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
            const unsigned alpha=1+(seed>>8)%3;
            // RGB channels must already be premultiplied by alpha.
            const unsigned tone=(seed&1u)?alpha:0u;
            image.setPixel(x,y,qRgba(tone,tone,tone,alpha));
        }
        return image;
    }();
    return texture;
}
inline void frostFinish(QPainter& painter,const QPainterPath& shape) {
    painter.save();
    painter.setClipPath(shape,Qt::IntersectClip);
    painter.fillPath(shape,QBrush(frostGrain()));
    painter.restore();
}
inline QFont labelFont() {
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(13);
    font.setWeight(QFont::Medium);
    font.setHintingPreference(QFont::PreferFullHinting);
    return font;
}
inline QFont titleFont() {
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(16);
    font.setWeight(QFont::DemiBold);
    font.setHintingPreference(QFont::PreferFullHinting);
    return font;
}
inline QColor foreground(const card_appearance::Settings& settings={}) {
    // Pick ink from the material tint, not a screenshot/poll of the wallpaper.
    const auto linear=[](qreal v){return v<=.04045?v/12.92:qPow((v+.055)/1.055,2.4);};
    const auto c=settings.color;
    const qreal luminance=.2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());
    return luminance>.30?QColor(21,45,67):QColor(246,250,255);
}
inline QStringList twoLines(const QString& text,const QFont& font,qreal width,
                            card_text::Style style=card_text::Style::Song) {
    if(text.isEmpty()||width<=0)return {};
    const card_text::Faces faces(text,font,style);
    QTextLayout layout(text,faces.base);
    faces.apply(layout);
    QTextOption options;
    options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(options);
    layout.beginLayout();
    QStringList lines;
    for(int row=0;row<2;++row) {
        auto line=layout.createLine();
        if(!line.isValid())break;
        line.setLineWidth(width);
        const auto remaining=text.mid(line.textStart());
        lines.push_back(row==1?card_text::elide(remaining,font,Qt::ElideRight,width,style):
                        text.mid(line.textStart(),line.textLength()).trimmed());
    }
    layout.endLayout();
    return lines;
}
inline void ink(QPainter& painter,const QRectF& box,int alignment,const QString& text,
                const QColor& foreground=QColor(28,43,58),
                card_text::Style style=card_text::Style::Song) {
    card_text::paint(painter,box,alignment,text,foreground,style);
}
inline QColor secondaryInk(const QColor& fg) {
    return fg.lightness()<128 ? QColor("#415e78") : QColor("#c7dcf1");
}
inline QColor accentInk(const QColor& fg) {
    return fg.lightness()<128 ? QColor("#0759a8") : QColor("#acdfff");
}
inline QColor alertInk(const QColor& fg) {
    return fg.lightness()<128 ? QColor("#94352f") : QColor("#ffb6ac");
}
inline QColor selectionTint(const QColor& fg) {
    return fg.lightness()<128 ? QColor(26,96,155,28) : QColor(184,220,255,39);
}
inline QFont countFont() {
    auto f=labelFont();f.setWeight(QFont::Normal);return f;
}

// All offsets are logical pixels. The same paths are used by the QWidget
// memo and the two independent native, per-pixel-alpha windows.
enum class Symbol { Grid, Folder, Checklist, Pin, Up, Down, Clock, Pen, Plus, Right };
inline void symbol(QPainter& p,Symbol glyph,const QRectF& box,QColor color,bool selected=false) {
    if(box.isEmpty())return;
    p.save();p.setRenderHint(QPainter::Antialiasing);
    p.translate(box.center());
    const auto scale=qMin(box.width(),box.height())/20.;
    p.scale(scale,scale);
    p.setPen(QPen(color,1.55,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    QPainterPath path;
    auto line=[&](qreal x,qreal y,qreal xx,qreal yy){path.moveTo(x,y);path.lineTo(xx,yy);};
    switch(glyph){
    case Symbol::Grid:
        for(int i=0;i<4;++i)path.addRoundedRect(QRectF((i%2)*10.-8.5,(i/2)*10.-8.5,7,7),1.8,1.8);
        break;
    case Symbol::Folder:
        path.moveTo(-9,-5.5);path.quadTo(-9,-7.5,-7,-7.5);path.lineTo(-3,-7.5);
        path.lineTo(0,-4.5);path.lineTo(7,-4.5);path.quadTo(9,-4.5,9,-2.5);
        path.lineTo(9,5.5);path.quadTo(9,7.5,7,7.5);path.lineTo(-7,7.5);
        path.quadTo(-9,7.5,-9,5.5);path.closeSubpath();break;
    case Symbol::Checklist:
        path.addRoundedRect(QRectF(-8.8,-8.8,17.6,17.6),4,4);
        for(double y:{-3.,3.}){path.moveTo(-5.5,y);path.lineTo(-4,y+1.35);
            path.lineTo(-1.7,y-1.35);line(.9,y,5.3,y);}
        break;
    case Symbol::Pin:
        if(!selected)p.rotate(35);
        line(-4.5,-6.7,4.5,-6.7);
        path.moveTo(-3.3,-6.6);path.lineTo(-3.3,-2.3);path.lineTo(-6,1.4);
        path.lineTo(6,1.4);path.lineTo(3.3,-2.3);path.lineTo(3.3,-6.6);
        line(0,1.4,0,8);break;
    case Symbol::Up:case Symbol::Down:case Symbol::Right:
        if(glyph==Symbol::Down)p.rotate(180);else if(glyph==Symbol::Right)p.rotate(90);
        path.moveTo(-5,2.4);path.lineTo(0,-2.4);path.lineTo(5,2.4);break;
    case Symbol::Clock:
        path.addEllipse(QPointF(0,0),8.,8.);
        path.moveTo(0,-4.5);path.lineTo(0,0);path.lineTo(3,2);break;
    case Symbol::Pen:
        path.moveTo(-6.5,2.7);path.lineTo(-7.5,7.5);path.lineTo(-2.7,6.5);
        path.lineTo(7.3,-3.5);path.quadTo(8.1,-4.6,6.1,-6.4);
        path.quadTo(4.4,-8.3,3.2,-7.1);path.closeSubpath();line(1,-4.9,5,-.9);break;
    case Symbol::Plus:line(-6.8,0,6.8,0);line(0,-6.8,0,6.8);break;
    }
    p.drawPath(path);p.restore();
}
inline void action(QPainter& p,Symbol glyph,QRectF area,QColor fg,
                   bool selected=false,bool pending=false,bool hot=false) {
    p.save();p.setRenderHint(QPainter::Antialiasing);
    if(pending)p.setOpacity(p.opacity()*.45);
    if(selected||hot){
        p.setPen(Qt::NoPen);p.setBrush(selectionTint(fg));
        p.drawRoundedRect(area.adjusted(2,2,-2,-2),6,6);
    }
    const qreal side=area.width()<24.?14.:19.;
    QRectF box(0,0,side,side);box.moveCenter(area.center());
    symbol(p,glyph,box,selected?accentInk(fg):fg,selected);
    p.restore();
}
inline void divider(QPainter& p,const QRectF& bounds,qreal y,const QColor& fg) {
    p.save();auto c=fg;c.setAlpha(fg.lightness()<128?36:44);p.setPen(QPen(c,.8));
    p.drawLine(QPointF(bounds.left()+14,y),QPointF(bounds.right()-14,y));p.restore();
}

// Only tidy display aliases for shell links. Paths, sort keys, and filenames
// in the file list must stay exact. Never erase an arbitrary extension.
inline QString shortcutLabel(const QString& path,QString text) {
    if(!path.endsWith(QStringLiteral(".lnk"),Qt::CaseInsensitive))return text;
    const auto trimSuffix=[&](const QString& suffix) {
        if(text.size()<=suffix.size()||!text.endsWith(suffix,Qt::CaseInsensitive))return false;
        auto stem=text.left(text.size()-suffix.size()).trimmed();
        if(stem.isEmpty())return false;
        text=stem;return true;
    };
    trimSuffix(QStringLiteral(".lnk"));
    if(trimSuffix(QStringLiteral(" - 快捷方式"))||trimSuffix(QStringLiteral(" - Shortcut")))
        trimSuffix(QStringLiteral(".exe"));
    return text;
}

inline QPainterPath pane(QPainter& p,const QRectF& bounds,qreal corner,qreal phase,
                         const card_appearance::Settings& settings={}) {
    // The shadow is contained inside the existing window: no extra surface
    // or screen sampling. At zero transparency the entire fill is opaque.
    const QRectF skin=bounds.adjusted(.9,.9,-.9,-.9);
    QPainterPath shape;shape.addRoundedRect(skin,corner,corner);
    const bool light=foreground(settings).lightness()<128;
    QLinearGradient fill(skin.topLeft(),skin.bottomRight());
    const auto tint=[&](int r,int g,int b,int a){
        auto color=materialColor(QColor(r,g,b,a),100,settings);
        if(finish.surface==Surface::Crystal&&settings.transparency>0){
            const qreal shift=1.-.28*qMin(1.,settings.transparency/40.);
            color.setAlpha(qMax(1,qRound(color.alpha()*shift)));
        }
        return color;
    };
    fill.setColorAt(0,light?tint(255,255,255,138):tint(85,100,124,129));
    fill.setColorAt(.28,light?tint(240,251,255,108):tint(33,52,78,108));
    fill.setColorAt(.54,light?tint(209,236,255,100):tint(15,34,62,100));
    fill.setColorAt(1,light?tint(217,241,255,110):tint(7,19,42,102));
    p.save();
    // A hairline underside, not a second opaque fill under the user's tint.
    p.strokePath(shape.translated(0,.48),QPen(QColor(4,20,48,26),.82));
    p.fillPath(shape,fill);
    if(finish.surface==Surface::Mist){
        // More visual separation from the wallpaper; use the user's tint,
        // never a sampled copy of the desktop.
        auto mist=settings.color;mist.setAlpha(80);p.fillPath(shape,mist);
        QLinearGradient veil(skin.topLeft(),skin.bottomLeft());
        veil.setColorAt(0,light?QColor(248,252,255,68):QColor(19,32,53,82));
        veil.setColorAt(1,light?QColor(224,237,251,30):QColor(22,36,60,30));
        p.fillPath(shape,veil);
    }
    if(finish.surface==Surface::Crystal){
        QLinearGradient gloss(skin.topLeft(),skin.bottomRight());
        gloss.setColorAt(0,QColor(252,255,255,65));
        gloss.setColorAt(.25,QColor(237,251,255,9));
        gloss.setColorAt(.65,QColor(236,248,255,0));
        gloss.setColorAt(1,QColor(129,212,255,37));
        p.fillPath(shape,gloss);
        p.strokePath(shape,QPen(QColor(235,253,255,100),1.6));
    }else frostFinish(p,shape);
    QLinearGradient edge(skin.topLeft(),skin.bottomRight());
    edge.setColorAt(0,QColor(251,255,255,light?168:137));
    edge.setColorAt(.40,QColor(232,249,255,68));
    edge.setColorAt(.85,QColor(157,207,248,44));
    edge.setColorAt(1,QColor(209,235,255,qRound(88.-21.*phase)));
    p.strokePath(shape,QPen(QBrush(edge),.9));p.restore();
    return shape;
}
inline QPainterPath filePane(QPainter& p,const QRectF& bounds,qreal corner,
                             const card_appearance::Settings& settings={}) {
    return pane(p,bounds,corner,1.,settings);
}
// Paint the whole hit cell, not just the glyph. Keep the image and text at
// full opacity, and use an ice-blue wash on dark glass or azure on pale glass.
inline void shortcutHighlight(QPainter& p,const QRectF& cell,const QColor& ink,
                              qreal hover,bool selected,bool pressed) {
    if(!selected&&hover<=0.)return;
    const bool pale=ink.lightness()<128;
    const int alpha=selected?(pressed?78:49):qRound(24.*hover);
    const QColor wash=pale?QColor(25,112,202,alpha):QColor(194,222,255,alpha);
    p.save();
    p.setBrush(wash);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(cell,7.,7.);
    p.restore();
}
inline void iconTile(QPainter& painter,const QRectF& tile,
                     const card_appearance::Settings& settings={}) {
    painter.save();
    QLinearGradient fill(tile.topLeft(),tile.bottomRight());
    fill.setColorAt(0,materialColor(QColor(235,253,255,32),100,settings));
    fill.setColorAt(1,materialColor(QColor(12,36,52,40),100,settings));
    painter.setBrush(fill);
    painter.setPen(QPen(QColor(224,249,255,66),.8));
    painter.drawRoundedRect(tile,12,12);
    painter.restore();
}

}
