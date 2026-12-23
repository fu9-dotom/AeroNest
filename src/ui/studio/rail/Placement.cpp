#include "Placement.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace studio::rail {
Placement place(QRect work,const std::vector<QRect>& cards,qreal scale,bool avoidFps,int heightDip,int panelWidth,int minimum){
    if(!std::isfinite(scale)||scale<=0||scale>16||work.isEmpty())return {};
    const auto px=[scale](int dip){return int(std::ceil(scale*dip));};
    const auto y=work.top()+px(avoidFps?44:10);
    const int gap=px(12);
    // Intervals are half-open. Prefer an unshrunk panel even when it is off centre.
    auto choose=[&](int minimum,int preferred,int h){
        if(work.width()<minimum || y+h>work.bottom()+1)return QRect{};
        std::vector<std::pair<int,int>> occupied;
        for(const QRect& c:cards){
            if(c.isEmpty())continue;
            auto box=c.adjusted(-gap,-gap,gap,gap).intersected(work);
            if(box.isEmpty() || box.bottom()<y || box.top()>=y+h)continue;
            occupied.emplace_back(box.left(),box.right()+1);
        }
        std::sort(occupied.begin(),occupied.end());
        QRect best;
        int distance=std::numeric_limits<int>::max();
        int start=work.left();
        auto gapEnding=[&](int end){
            const int width=std::min(preferred,end-start);
            if(width<minimum || width<best.width())return;
            const int x=std::clamp(work.left()+(work.width()-width)/2,start,end-width);
            const int d=std::abs(2*(x-work.left())+width-work.width());
            if(width>best.width()||d<distance){best=QRect(x,y,width,h);distance=d;}
        };
        for(auto [l,r]:occupied){gapEnding(l);start=std::max(start,r);}
        gapEnding(work.right()+1);
        return best;
    };
    Placement result;
    const int pw=px(252),ph=px(38);
    if(heightDip>=38&&heightDip<=4096&&minimum>=252&&panelWidth>=minimum&&panelWidth<=4096)
        result.panelPx=choose(px(minimum),px(panelWidth),px(heightDip));
    auto& p=result.panelPx;
    result.pillPx=p.isEmpty()?choose(pw,pw,ph):QRect(p.x()+(p.width()-pw)/2,y,pw,ph);
    return result;
}

QRect logical(QRect physical,QPoint origin,qreal scale){
    if(physical.isEmpty()||!std::isfinite(scale)||scale<=0)return {};
    auto d=physical.topLeft()-origin;
    return {origin+QPoint(qRound(d.x()/scale),qRound(d.y()/scale)),
            QSize(qRound(physical.width()/scale),qRound(physical.height()/scale))};
}
} // namespace studio::rail
