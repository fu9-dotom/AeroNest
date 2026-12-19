#pragma once
#include <QRect>
#include <Qt>
#include <algorithm>
namespace memo::geometry {
inline QRect constrain(QRect frame,const QRect& work,QSize minimum={260,160}) {
 if(work.isEmpty())return frame;
 const int w=std::clamp(frame.width(),std::min(minimum.width(),work.width()),work.width());
 const int h=std::clamp(frame.height(),std::min(minimum.height(),work.height()),work.height());
 return QRect(QPoint(std::clamp(frame.x(),work.left(),work.right()+1-w),std::clamp(frame.y(),work.top(),work.bottom()+1-h)),QSize(w,h));
}
inline QRect resize(QRect start,Qt::Edges edges,QPoint delta,const QRect& work) {
 if(work.isEmpty())return start;
 start=constrain(start,work);const int mw=std::min(260,work.width()),mh=std::min(160,work.height());
 if(edges.testFlag(Qt::LeftEdge))start.setLeft(std::clamp(start.left()+delta.x(),work.left(),start.right()+1-mw));
 if(edges.testFlag(Qt::RightEdge))start.setRight(std::clamp(start.right()+delta.x(),start.left()+mw-1,work.right()));
 if(edges.testFlag(Qt::TopEdge))start.setTop(std::clamp(start.top()+delta.y(),work.top(),start.bottom()+1-mh));
 if(edges.testFlag(Qt::BottomEdge))start.setBottom(std::clamp(start.bottom()+delta.y(),start.top()+mh-1,work.bottom()));
 return start;
}
}
