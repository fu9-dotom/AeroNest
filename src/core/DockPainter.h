#pragma once
#include "GlassPainter.h"
#include "RailLayout.h"

namespace aero_dock {
inline QFont railFont(int fileSize=0){
    auto f=card_visual::labelFont();
    // Keep a single baseline inside the narrow cell even at maximum file size.
    f.setPixelSize(fileSize?qBound(12,fileSize-3,15):12);
    return f;
}
// Keep a short suffix (e.g. .docx) visible when the column is too
// narrow. The full name remains the hover text and the stored item key.
inline QString fileCaption(const QString& name,const QFont& font,qreal room){
    if(card_text::advance(name,font)<=room)return name;
    const auto dot=name.lastIndexOf(u'.');
    if(dot>0&&dot+1<name.size()&&name.size()-dot<=7){
        const auto suffix=name.sliced(dot);
        const auto budget=room-card_text::advance(suffix,font);
        if(budget>0.){
            const auto stem=card_text::elide(name.first(dot),font,Qt::ElideRight,budget);
            if(stem.size()>1&&card_text::advance(stem+suffix,font)<=room)return stem+suffix;
        }
    }
    return card_text::elide(name,font,Qt::ElideMiddle,room);
}
inline void paint(QPainter& p,const QRectF& b,qreal phase,bool hover,
                  const QVector<QImage>& icons,const QStringList& names,
                  const card_appearance::Settings& settings,bool pinned,bool pending,
                  int hot,int total,qreal hotLevel,int down,qreal pinFade,
                  const QSet<int>& selected,int selectedCount,int offset,int pressedPage,
                  bool files,const QString& title){
    using namespace ac_glass_detail;
    if(b.isEmpty())return;
    if(phase<=.001){
        drawGlassCard(p,b,0.,hover,icons,{},title.isEmpty()?card_tabs::fallback(!files):title,settings,pinned,pending,
                      -1,total,1.,-1,false,pinFade);
        return;
    }
    p.save();
    p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing|QPainter::SmoothPixmapTransform);
    const auto path=card_visual::pane(p,b,14.5+phase*12.,phase,settings);
    p.setClipPath(path,Qt::IntersectClip);
    const auto fg=card_visual::foreground(settings);
    if(phase<.39){
        p.save();p.setOpacity(1.-smooth(.08,.39,phase));
        drawPocketContents(p,{b.left()+28.,b.top()+28.},icons,settings);
        p.setFont(card_tabs::pocketFont());
        glassDrawHeaderTitle(p,card_tabs::pocketText(b),title.isEmpty()?card_tabs::fallback(!files):title,settings);
        p.restore();
    }
    if(phase>.30&&b.height()>=header+footer+pitch-.51){
        p.setOpacity(smooth(.30,.88,phase));
        const int n=capacity(b);
        const int visible=qMin(n,int(icons.size()));
        // A quiet grip when idle. Keep all item and control bounds still on hover.
        const auto grip=handle(b).center();
        auto secondary=fg;secondary.setAlpha(hover?175:135);
        p.setPen(Qt::NoPen);p.setBrush(secondary);
        for(int j:{-1,1})for(int i=-1;i<=1;++i)
            p.drawEllipse(grip+QPointF(5*i,2.4*j),1.35,1.35);
        if(hover||pinned||pending)glassDrawPin(p,pin(b),pinned,pending,settings);
        if(hover)card_visual::action(p,card_visual::Symbol::Up,fold(b),fg);
        const QFont font=railFont(files?settings.fileFontSize:0);
        p.setFont(font);
        if(!total){
            const auto center=b.center();
            card_visual::symbol(p,card_visual::Symbol::Plus,centered(center-QPointF(0,26),23,23),secondary);
            card_visual::ink(p,centered(center+QPointF(0,12),b.width()-10,45),
                Qt::AlignCenter,files?QStringLiteral("拖入文件\n或文件夹"):QStringLiteral("拖入\n快捷方式"),fg);
        }
        for(int i=0;i<visible;++i){
            const auto tile=cell(b,i);
            const bool over=hover&&hot==i;
            if(over||selected.contains(i)||down==i)
                card_visual::shortcutHighlight(p,tile,fg,over?hotLevel:0.,selected.contains(i)||down==i,down==i);
            auto target=icon(b,i);
            const double grow=down==i?-1.8:over?1.25*hotLevel:0.;
            target.adjust(-grow,-grow,grow,grow);
            drawOriginal(p,target,icons.at(i));
            const auto text=label(b,i);
            card_visual::ink(p,text,Qt::AlignCenter|Qt::TextSingleLine,
                files?fileCaption(names.value(i),font,text.width()-2.):
                      card_text::elide(names.value(i),font,Qt::ElideRight,text.width()-2.),fg);
        }
        if(total>n&&hover){
            const qreal height=b.height()-header-footer;
            const qreal thumb=qBound(12.,height*n/total,height);
            const auto r=QRectF(b.right()-4.8,b.top()+header+(height-thumb)*offset/(total-n),2.5,thumb);
            auto track=fg;track.setAlpha(116);
            p.setPen(Qt::NoPen);p.setBrush(track);p.drawRoundedRect(r,1.25,1.25);
        }
        if(total>0){
            card_visual::divider(p,b,b.bottom()-footer,fg);
            if(total>n){
                for(int direction:{-1,1}){
                    const bool enabled=direction<0?offset>0:offset<total-n;
                    card_visual::action(p,direction<0?card_visual::Symbol::Up:card_visual::Symbol::Down,
                        pageButton(b,direction),fg,false,!enabled,enabled&&pressedPage==direction);
                }
            }
            const bool multi=selectedCount>1;
            auto foot=font;foot.setPixelSize(11);foot.setWeight(QFont::DemiBold);
            p.setFont(foot);
            const QRectF number=centered(QPointF(b.center().x(),b.bottom()-19.5),total>n?30.:b.width()-12,20.);
            if(multi){
                auto active=card_visual::accentInk(fg);active.setAlpha(40);
                p.setBrush(active);p.setPen(Qt::NoPen);p.drawRoundedRect(number,9,9);
            }
            const auto count=QString::number(multi?selectedCount:total);
            const auto caption=total>n?count:multi?QStringLiteral("已选 ")+count:count+QStringLiteral(" 项");
            card_visual::ink(p,number,Qt::AlignCenter|Qt::TextSingleLine,caption,multi?card_visual::accentInk(fg):fg);
        }
    }
    p.restore();
}
} // namespace aero_dock
