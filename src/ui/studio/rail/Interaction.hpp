#pragma once
#include "Ledger.hpp"
#include <utility>

namespace studio::rail {
class Interaction {
public:
    void press(Key key){pressed_=std::move(key);}
    bool release(const Key& key){
        const bool match=pressed_&&*pressed_==key;
        cancel();return match;
    }
    void cancel(){pressed_.reset();}
    void hover(bool inside,qint64 now);
    void setHoverEnabled(bool enabled);
    void toggle();
    void dismiss();
    bool expanded(qint64 now);
    bool manual() const {return manual_;}
    bool pointerInside() const {return inside_;}
    QVector<Key> order(const QVector<Key>& latest);
private:
    std::optional<Key> pressed_;
    QVector<Key> frozen_;
    qint64 deadline_=-1;
    bool inside_=false,hoverEnabled_=true,manual_=false,autoOpen_=false;
};
} // namespace studio::rail
