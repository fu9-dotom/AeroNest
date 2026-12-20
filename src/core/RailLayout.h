#pragma once
#include <QRectF>
#include <QtMath>

// Logical units. This module is also used by hit testing, marquee selection,
// keyboard navigation and persisted placement. Never rotate the painter.
namespace aero_dock {
// Toggle restores the previous standalone view. Explicit edges are idempotent.
enum class Placement { Toggle, Left, Right };
inline constexpr int width=88,side=38,pitch=66,header=36,footer=34;
inline constexpr int minimumHeight=header+2*pitch+footer;
inline constexpr int defaultHeight=header+9*pitch+footer;
inline constexpr int inset=14,snapDistance=32;
inline int capacity(const QRectF& b){
    // The native window is rounded once to a physical pixel.
    return qMax(1,qFloor((b.height()-header-footer+.51)/pitch));
}
inline double availableHeight(double workspace,double requested,bool fixed){
    if(workspace<=0.)return 0.;
    if(fixed)return qMin(workspace,qMax(double(minimumHeight),requested));
    const int n=qBound(2,qFloor((workspace-2*inset-header-footer)/pitch),9);
    return qMin(workspace,double(header+n*pitch+footer));
}
inline double edgeInset(double free){return qBound(0.,free/2.,double(inset));}
inline double edgeX(double workWidth,int edge,double fallback){
    const double free=qMax(0.,workWidth-width),pad=edgeInset(free);
    return edge<0?pad:edge>0?free-pad:fallback;
}
inline int edgeFor(double workWidth,double x){
    if(qAbs(x-edgeX(workWidth,1,0))<=1.)return 1;
    if(qAbs(x-edgeX(workWidth,-1,0))<=1.)return -1;
    return 0;
}
inline QRectF cell(const QRectF& b,int slot){
    const double slack=qMax(0.,b.height()-header-footer-capacity(b)*pitch);
    return {b.left()+7.,b.top()+header+slack*.5+slot*pitch+2.,qMax(0.,b.width()-14.),pitch-4.};
}
inline QRectF icon(const QRectF& b,int slot){
    const auto c=cell(b,slot);
    return {c.center().x()-side*.5,c.top()+2.,side,side};
}
inline QRectF label(const QRectF& b,int slot){auto c=cell(b,slot);c.setTop(c.top()+42.);return c;}
inline QRectF pin(const QRectF& b){return {b.left()+5,b.top()+7,24,26};}
inline QRectF fold(const QRectF& b){return {b.right()-29,b.top()+7,24,26};}
inline QRectF handle(const QRectF& b){return {b.center().x()-14,b.top()+6,28,29};}
inline QRectF pageButton(const QRectF& b,int direction){
    return {direction<0?b.left()+4:b.right()-30,b.bottom()-32,26,25};
}
inline int pageAt(const QRectF& b,QPointF p){
    return pageButton(b,-1).contains(p)?-1:pageButton(b,1).contains(p)?1:0;
}
// The last page may overlap its predecessor. Keep the final page full but
// make repeated page-up/page-down reversible even with a partial final page.
inline int adjacentPage(int offset,int count,int n,int step){
    if(n<1||count<=n)return 0;
    const int end=count-n;
    if(step>0)return qMin(end,(offset/n+1)*n);
    return qMax(0,((offset-1)/n)*n);
}
} // namespace aero_dock
