#pragma once
#include <QPainter>
#include <QPainterPath>

namespace studio::board {
// The same vector mark is used by the miniature and full editors. The
// crossing has a break so the two directions remain legible at 100% DPI.
inline void exchangeGlyph(QPainter& p,QPointF center,QColor color,qreal size=18.){
    p.save();p.setRenderHint(QPainter::Antialiasing);p.translate(center);p.scale(size/20.,size/20.);
    p.setPen(QPen(color,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::NoBrush);
    QPainterPath a;
    a.moveTo(-8,-5);a.lineTo(-6,-5);a.cubicTo(-1,-5,1,5,6,5);a.lineTo(8,5);
    a.moveTo(5,2);a.lineTo(8,5);a.lineTo(5,8);
    a.moveTo(8,-5);a.lineTo(6,-5);a.quadTo(4,-5,1.9,-2.35);
    a.moveTo(-1.9,2.35);a.quadTo(-4,5,-6,5);a.lineTo(-8,5);
    a.moveTo(-5,2);a.lineTo(-8,5);a.lineTo(-5,8);
    p.drawPath(a);p.restore();
}
} // namespace studio::board
