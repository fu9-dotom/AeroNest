#pragma once
#include <QString>

namespace card_tabs {
// A group owns its tab position. The label text is horizontal on every edge.
enum class Position { Top, Left, Right };

inline QString positionName(Position position){
    switch(position){
    case Position::Top:   return QStringLiteral("top");
    case Position::Left:  return QStringLiteral("left");
    case Position::Right: return QStringLiteral("right");
    }
    return {};
}

inline bool readPosition(const QString& name,Position& out){
    if(name==u"top")out=Position::Top;
    else if(name==u"left")out=Position::Left;
    else if(name==u"right")out=Position::Right;
    else return false;
    return true;
}
} // namespace card_tabs
