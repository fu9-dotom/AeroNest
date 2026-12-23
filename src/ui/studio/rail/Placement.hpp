#pragma once
#include <QRect>
#include <vector>

namespace studio::rail {
struct Placement {QRect pillPx, panelPx;};
Placement place(QRect workPx, const std::vector<QRect>& cardsPx, qreal scale, bool avoidFps, int heightDip,int panelWidth=440,int minimum=288);
// On Windows the screen origin is already in virtual-desktop coordinates.
QRect logical(QRect physical, QPoint screenOrigin, qreal scale);
} // namespace studio::rail
