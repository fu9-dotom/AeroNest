#pragma once

#include "CardVisualStyle.h"
#include "TabStrip.h"
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QVector>
#include <QSet>
#include <QtMath>

namespace ac_glass_detail {
inline qreal smooth(qreal low, qreal high, qreal value)
{
    const qreal t = qBound<qreal>(0.0, (value - low) / (high - low), 1.0);
    return t * t * (3.0 - 2.0 * t);
}

inline QRectF centered(const QPointF &center, qreal width, qreal height)
{
    return QRectF(center.x() - width * 0.5, center.y() - height * 0.5, width, height);
}

inline void drawOriginal(QPainter &p, const QRectF &box, const QImage &image)
{
    if (image.isNull())
        return;
    const qreal scale = qMin(box.width() / image.width(), box.height() / image.height());
    p.drawImage(centered(box.center(), image.width() * scale, image.height() * scale), image);
}
}

inline QRectF glassFoldButton(const QRectF &bounds)
{
    return QRectF(bounds.right() - 34.0, bounds.top() + 5.0, 28.0, 28.0);
}
inline QRectF glassPinButton(const QRectF& bounds,bool compact=false) {
    return compact?QRectF(bounds.right()-14.,bounds.top(),14.,14.):
                   QRectF(bounds.right()-66,bounds.top()+5,28,28);
}
inline void glassDrawPin(QPainter& p,const QRectF& box,bool pinned,bool pending,
                          const card_appearance::Settings& appearance={}) {
    card_visual::action(p,card_visual::Symbol::Pin,box,card_visual::foreground(appearance),pinned,pending);
}
inline QRectF glassHeaderIconBox(const QRectF& bounds) {
    return QRectF(bounds.left()+13,bounds.top()+11,20,20);
}
inline QRectF glassHeaderTitleBox(const QRectF& bounds) {
    // On narrow cards the title takes precedence over the item count.
    const qreal reserved=bounds.width()<242.?116.:180.;
    return QRectF(bounds.left()+41,bounds.top()+5,qMax(0.,bounds.width()-reserved),32);
}
inline void glassDrawHeaderTitle(QPainter& p,const QRectF& box,const QString& title,
                                 const card_appearance::Settings& appearance) {
    if(title.isEmpty()||box.isEmpty())return;
    p.save();
    p.setClipRect(box,Qt::IntersectClip);
    card_visual::ink(p,box,Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,
        card_text::elide(title,p.font(),Qt::ElideRight,box.width()),card_visual::foreground(appearance));
    p.restore();
}
inline void glassDrawHeader(QPainter& p,const QRectF& bounds,card_visual::Symbol type,
                            const QString& title,int count,bool folded,bool pinned,bool pending,
                            const card_appearance::Settings& a,int selectedCount=0,const card_tabs::Strip* strip=nullptr) {
    p.save();
    const auto fg=card_visual::foreground(a);
    const bool grouped=strip&&strip->grouped();
    const auto tabs=grouped?strip->layout(bounds):card_tabs::Layout{};
    if(grouped)strip->paint(p,bounds,fg);
    if(!grouped||tabs.vertical()){
        card_visual::symbol(p,type,glassHeaderIconBox(bounds),fg);
        p.setFont(card_visual::titleFont());
        const auto label=tabs.vertical()||(folded&&title.isEmpty())
            ?card_tabs::fallback(type==card_visual::Symbol::Grid):title;
        glassDrawHeaderTitle(p,glassHeaderTitleBox(bounds),label,a);
    }
    if((grouped?tabs.showCount:bounds.width()>=242.)&&count>=0){
        const bool multi=selectedCount>1;
        auto font=card_visual::countFont();
        if(multi){font.setWeight(QFont::DemiBold);font.setPixelSize(12);}
        p.setFont(font);
        const auto text=multi?QStringLiteral("已选 %1").arg(selectedCount):QStringLiteral("%1 项").arg(count);
        card_visual::ink(p,QRectF(bounds.right()-136,bounds.top()+5,63,32),
                         Qt::AlignRight|Qt::AlignVCenter|Qt::TextSingleLine,
                         text,multi?card_visual::accentInk(fg):card_visual::secondaryInk(fg));
    }
    // Preserve native hit targets; align the visual centers at the title baseline.
    glassDrawPin(p,glassPinButton(bounds).translated(0,2),pinned,pending,a);
    card_visual::action(p,folded?card_visual::Symbol::Down:card_visual::Symbol::Up,
                        glassFoldButton(bounds).translated(0,2),fg);
    if(!folded)card_visual::divider(p,bounds,bounds.top()+41.5,fg);
    p.restore();
}

// Fixed top-left body origin and stable glyph sizes; shared by paint and hit testing.
inline constexpr qreal glassGridGlyphSize=40.0;
inline int glassGridColumns(const QRectF &bounds) {
    return qMax(1,qFloor((bounds.width()-32.0-80.0)/92.0)+1);
}
inline int glassGridRows(const QRectF &bounds) {
    return qMax(1,qFloor((bounds.height()-44.0-16.0-98.0)/108.0)+1);
}
inline int glassGridCapacity(const QRectF &bounds) {
    return glassGridColumns(bounds)*glassGridRows(bounds);
}
inline QRectF glassGridTile(const QRectF &bounds,int index) {
    const int columns=glassGridColumns(bounds);
    return QRectF(bounds.left()+16.0+(index%columns)*92.0,
                  bounds.top()+44.0+(index/columns)*108.0,80.0,98.0);
}
inline QRectF glassGridIconTile(const QRectF &bounds,int index) {
    const auto cell=glassGridTile(bounds,index);
    return QRectF(cell.left()+10.0,cell.top(),60.0,60.0);
}
inline QRectF glassGridLabel(const QRectF &bounds,int index) {
    const auto cell=glassGridTile(bounds,index);
    return QRectF(cell.left(),cell.top()+64.0,cell.width(),34.0);
}

// The folded launcher shows original logos on the glass, without inner tiles.
// Keep one logo centered, a pair on one line, or center the last of three.
inline void drawPocketContents(QPainter& p,const QPointF& center,const QVector<QImage>& icons,
                               const card_appearance::Settings& appearance) {
    using namespace ac_glass_detail;
    const int count=int(qMin<qsizetype>(4,icons.size()));
    if(!count){
        card_visual::symbol(p,card_visual::Symbol::Grid,centered(center,23.,23.),
                            card_visual::secondaryInk(card_visual::foreground(appearance)));
        return;
    }
    const qreal glyph=count==1?31.:18.;
    const qreal radius=count==1?8.26:4.285;
    // Align to the physical pixel grid to avoid a second blur at fractional DPI.
    const auto device=p.deviceTransform();
    const auto logical=device.inverted();
    const int px=qMax(1,qRound(glyph*device.m11()));
    for(int i=0;i<count;++i){
        const auto& original=icons.at(i);
        if(original.isNull())continue;
        const bool alone=count==1||(count==3&&i==2);
        const qreal dx=alone?0.:(i%2?11.:-11.);
        const qreal dy=count<=2?0.:(i<2?-11.:11.);
        const auto point=device.map(center+QPointF(dx,dy));
        const auto box=logical.mapRect(QRectF(qRound(point.x()-px*.5),qRound(point.y()-px*.5),px,px));
        QPainterPath crop;crop.addRoundedRect(box,radius,radius);
        p.save();
        p.setClipPath(crop,Qt::IntersectClip);
        const auto image=qMax(original.width(),original.height())>px
            ?original.scaled(px,px,Qt::KeepAspectRatio,Qt::SmoothTransformation):original;
        drawOriginal(p,box,image);
        p.restore();
    }
}

inline void drawPocketPin(QPainter& p,const QRectF& bounds,bool pinned,bool pending,
                          qreal reveal,const card_appearance::Settings& appearance) {
    const auto pos=glassPinButton(bounds,true).center();
    const bool light=card_visual::foreground(appearance).lightness()<128;
    const QColor accent=light?QColor("#1477c8"):QColor("#78cdff");
    if(pending)reveal=1.;
    p.save();
    if(pinned&&reveal<1.){
        p.setPen(QPen(QColor(251,254,255,225),.9));
        p.setBrush(accent);
        p.drawEllipse(pos,2.5,2.5);
    }
    if(reveal>.001){
        p.setOpacity(p.opacity()*reveal*(pending?.68:1.));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(8,31,61,50));p.drawEllipse(pos+QPointF(0,.6),6.85,6.85);
        p.setPen(QPen(QColor(255,255,255,185),.65));
        p.setBrush(pinned?accent:(light?QColor(245,251,255,249):QColor(29,55,85,249)));
        p.drawEllipse(pos,6.35,6.35);
        const auto ink=pinned?(light?QColor(Qt::white):QColor("#102f51")):card_visual::foreground(appearance);
        card_visual::symbol(p,card_visual::Symbol::Pin,ac_glass_detail::centered(pos,10.7,10.7),ink,pinned);
    }
    p.restore();
}

// Material layer only. The caller owns a transparent premultiplied target and
// supplies the eased phase and current window bounds; there is no idle animation.
inline void drawGlassCard(QPainter &p, const QRectF &bounds, qreal phase,
                          bool hover, const QVector<QImage> &icons,
                          const QStringList &labels = {}, const QString &title = {},
                          const card_appearance::Settings& appearance = {},
                          bool pinned=false,bool pinPending=false,
                          int hotIndex=-1,int total=-1,qreal hotAmount=1.,
                          int selectedIndex=-1,bool pressing=false,qreal pocketPinFade=0.,
                          const QSet<int>& selection={},int selectedCount=0,
                          const card_tabs::Strip* strip=nullptr)
{
    using namespace ac_glass_detail;
    if (bounds.width() < 4.0 || bounds.height() < 4.0)
        return;
    phase = qBound<qreal>(0.0, phase, 1.0);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const qreal corner=14.5+5.5*phase;
    const QPainterPath silhouette=card_visual::pane(p,bounds,corner,phase,appearance);

    const bool grouped=strip&&strip->grouped();
    if(grouped){
        p.save();p.setClipPath(silhouette,Qt::IntersectClip);
        glassDrawHeader(p,bounds,card_visual::Symbol::Grid,title,total,phase<.54,
                        pinned,pinPending,appearance,selectedCount,strip);
        p.restore();
    }
    const qreal miniOpacity=grouped?0.:1.-smooth(.08,.40,phase);
    if(miniOpacity>.001){
        p.save();
        p.setOpacity(miniOpacity);
        p.setClipPath(silhouette,Qt::IntersectClip);
        const auto center=QPointF(bounds.left()+28.,bounds.top()+28.);
        drawPocketContents(p,center,icons,appearance);
        p.setFont(card_tabs::pocketFont());
        glassDrawHeaderTitle(p,card_tabs::pocketText(bounds),title.isEmpty()?card_tabs::fallback(true):title,appearance);
        p.restore();
    }

    const qreal gridOpacity = smooth(0.30, 0.91, phase);
    if (gridOpacity > 0.001) {
        const auto body=grouped?strip->layout(bounds).body:bounds;
        const qreal glyph = glassGridGlyphSize;
        p.save();
        p.setOpacity(gridOpacity);
        p.setClipPath(silhouette, Qt::IntersectClip);
        if(!grouped)glassDrawHeader(p,bounds,card_visual::Symbol::Grid,title,
                        total<0?int(icons.size()):total,false,pinned,pinPending,appearance,selectedCount);
        const auto ink=card_visual::foreground(appearance);
        p.setFont(card_visual::labelFont());
        for (qsizetype i = 0; i < qMin<qsizetype>(glassGridCapacity(body), icons.size()); ++i) {
            const auto tile=glassGridIconTile(body,int(i));
            const auto label=glassGridLabel(body,int(i));
            const auto lines=i<labels.size()
                ?card_visual::twoLines(labels.at(i),p.font(),label.width()-1):QStringList{};
            const qreal hot=hover&&hotIndex==i?qBound(0.,hotAmount,1.):0.;
            const bool selected=i==selectedIndex||selection.contains(int(i));
            if(hot>0.||selected){
                // Stop just below the final line. The fixed hit grid never reflows.
                auto area=glassGridTile(body,int(i));
                area.setTop(tile.top()-1.);
                area.setBottom(lines.isEmpty()?tile.bottom()+1.:label.top()+17.*lines.size()+2.);
                card_visual::shortcutHighlight(p,area,ink,hot,selected,pressing&&i==selectedIndex);
            }
            card_visual::iconTile(p,tile,appearance);
            const qreal factor=card_visual::finish.lift?(pressing&&i==selectedIndex?.94:1.+.065*hot):1.;
            const qreal size=qBound(28.,glyph*card_visual::finish.scale*factor,51.);
            drawOriginal(p,centered(tile.center(),size,size),icons.at(i));
            if(!lines.isEmpty()) {
                p.save();p.setClipRect(label,Qt::IntersectClip);
                for(int line=0;line<lines.size();++line)
                    card_visual::ink(p,QRectF(label.left(),label.top()+line*17,label.width(),17),
                                     Qt::AlignHCenter|Qt::AlignVCenter|Qt::TextSingleLine,lines.at(line),ink);
                p.restore();
            }
        }
        p.restore();
    }

    if(!grouped&&phase<=.001&&(hover||pinned||pinPending||pocketPinFade>0.))
        drawPocketPin(p,bounds,pinned,pinPending,hover?1.:pocketPinFade,appearance);
    p.restore();
}

