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
// Project both endpoints from the same user placement. In particular, a
// temporary shift during expansion must never become the next strip origin.
struct FoldFrames { QRect strip, panel; };
inline FoldFrames foldFrames(QPoint anchor,QSize expanded,const QRect& work) {
 const auto strip=constrain(QRect(anchor,QSize(std::min(360,expanded.width()),48)),work,{200,48});
 QRect panel(strip.topLeft(),expanded);
 if(!work.isEmpty()){
  // Keep the near edge flush when there is room to open upwards / left.
  // If neither direction fits, constrain the panel only, never the anchor.
  if(panel.bottom()>work.bottom()&&strip.bottom()+1-expanded.height()>=work.top())
   panel.moveBottom(strip.bottom());
  if(panel.right()>work.right()&&strip.right()+1-expanded.width()>=work.left())
   panel.moveRight(strip.right());
 }
 return {strip,constrain(panel,work)};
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
