#pragma once

#include "GlassPainter.h"
#include <QFontMetrics>
#include <QStringList>

namespace file_card {
inline constexpr int width=326, height=260, foldedHeight=42;
inline constexpr int header=42, rowHeight=38, visibleRows=6;
inline constexpr qreal glyphSize=22.0, glyphCenterInset=18.0;

inline QFont bodyFont(const card_appearance::Settings& appearance = {}) {
    auto font=card_visual::titleFont();
    font.setPixelSize(qBound(card_appearance::MinFileFontSize,appearance.fileFontSize,
                            card_appearance::MaxFileFontSize));
    font.setWeight(QFont::Normal);
    return font;
}
inline int rowHeightFor(const card_appearance::Settings& appearance = {}) {
    return qMax(rowHeight,qCeil(QFontMetricsF(bodyFont(appearance)).height())+14);
}

inline int rowsVisible(const QRectF &bounds,const card_appearance::Settings& appearance = {}) {
    return qMax(1,int((bounds.height()-header-12.0)/rowHeightFor(appearance)));
}

inline QRectF row(const QRectF &bounds,int rowIndex,const card_appearance::Settings& appearance = {}) {
    const int pitch=rowHeightFor(appearance);
    return QRectF(bounds.left()+12.0,bounds.top()+header+rowIndex*pitch,
                  qMax(1.0,bounds.width()-34.0),pitch);
}
inline QRectF titleBox(const QRectF &bounds) {
    return glassHeaderTitleBox(bounds);
}
inline QRectF labelBox(const QRectF &bounds,int rowIndex,const card_appearance::Settings& appearance = {}) {
    const auto box=row(bounds,rowIndex,appearance);
    return QRectF(box.left()+37,box.top(),box.width()-48,box.height());
}

inline QRectF track(const QRectF &bounds,const card_appearance::Settings& appearance = {}) {
    return QRectF(bounds.right()-16.0,bounds.top()+header+3.0,8.0,
                  qMax(8.0,rowsVisible(bounds,appearance)*rowHeightFor(appearance)-6.0));
}

// Keep the absolute row index for scrolling, hit testing and drag feedback.
// Resolve expensive labels and images only when a row actually paints.
template<class LabelAt, class IconAt>
inline void drawRows(QPainter &p,const QRectF &bounds,qreal phase,bool hover,const QString &name,
                 int count,LabelAt labelAt,IconAt iconAt,int first,int ghost,
                 const card_appearance::Settings& appearance = {},bool pinned=false,bool pinPending=false,
                 int hotIndex=-1,const QSet<int>& selection={},int pressedIndex=-1,int selectedCount=0,
                 const card_tabs::Strip* strip=nullptr) {
    using namespace ac_glass_detail;
    const auto body=strip?strip->layout(bounds).body:bounds;
    const int visible=rowsVisible(body,appearance);
    if(bounds.width()<4||bounds.height()<4)return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal radius=15.0+8.0*phase;
    const QPainterPath silhouette=card_visual::filePane(p,bounds,radius,appearance);
    p.setClipPath(silhouette,Qt::IntersectClip);

    glassDrawHeader(p,bounds,card_visual::Symbol::Folder,name,count,phase<.54,pinned,pinPending,appearance,selectedCount,strip);
    const auto fg=card_visual::foreground(appearance);
    const auto ink=[&](QRectF box,int align,const QString &text){card_visual::ink(p,box,align,text,fg);};

    const qreal content=smooth(.24,.94,phase);
    if(content>0.001){
        p.save();
        p.setOpacity(content);
        auto font=bodyFont(appearance);
        p.setFont(font);

        if(count==0){
            font.setPixelSize(13);
            p.setFont(font);
            ink(QRectF(body.left()+12,body.top()+header,body.width()-24,visible*rowHeightFor(appearance)),
                Qt::AlignCenter|Qt::TextWordWrap,body.width()<215.?QStringLiteral("拖入文档或文件夹"):QStringLiteral("把桌面的文档或文件夹拖到这里"));
        }
        for(int j=0;j<visible&&first+j<count;++j){
            const auto i=first+j;
            const auto box=row(body,j,appearance);
            if(box.top()>=body.bottom()-4)break;
            // The inset is purely visual: keep the entire row as a target.
            const auto wash=fg.lightness()<128?QColor(249,253,255,67):QColor(229,240,255,19);
            p.setPen(QPen(QColor(255,255,255,fg.lightness()<128?76:28),.7));
            p.setBrush(wash);
            p.drawRoundedRect(box.adjusted(0.,2.,0.,-2.),9,9);
            if(i==pressedIndex||selection.contains(i)){
                card_visual::shortcutHighlight(p,box.adjusted(0,1,0,-1),fg,0.,true,i==pressedIndex);
            }else if(i==ghost||(hover&&i==hotIndex)){
                p.setPen(i==ghost?QPen(QColor(215,239,255,148),.75):QPen(Qt::NoPen));
                p.setBrush(i==ghost?QColor(165,211,240,92):card_visual::selectionTint(fg));
                p.drawRoundedRect(box.adjusted(0,1,0,-1),8,8);
            }
            drawOriginal(p,centered(QPointF(box.left()+glyphCenterInset,box.center().y()),glyphSize,glyphSize),iconAt(i));
            const QRectF label=labelBox(body,j,appearance);
            ink(label,Qt::AlignLeft|Qt::AlignVCenter,
                card_text::elide(labelAt(i),font,Qt::ElideMiddle,label.width()));
        }
        if(hover&&count>visible){
            const auto r=track(body,appearance);
            const qreal thumb=qMin(r.height(),qMax(22.0,r.height()*visible/count));
            const qreal dy=(r.height()-thumb)*first/(count-visible);
            auto tint=fg;tint.setAlpha(113);
            p.setPen(Qt::NoPen);p.setBrush(tint);
            p.drawRoundedRect(QRectF(r.left()+2,r.top()+dy,4,thumb),2,2);
        }
        p.restore();
    }
    p.restore();
}

// Retain the previous API for callers that already have complete vectors.
inline void draw(QPainter &p,const QRectF &bounds,qreal phase,bool hover,const QString &name,
                 const QStringList &labels,const QVector<QImage> &icons,int first,int ghost,
                 const card_appearance::Settings& appearance = {},bool pinned=false,bool pinPending=false) {
    drawRows(p,bounds,phase,hover,name,int(labels.size()),
             [&](int i){ return labels.at(i); },[&](int i){ return icons.value(i); },
             first,ghost,appearance,pinned,pinPending);
}
}
