#include "Interaction.hpp"
#include <utility>

namespace studio::rail {
void Interaction::setHoverEnabled(bool enabled){
    hoverEnabled_=enabled;
    if(!enabled){autoOpen_=false;deadline_=-1;}
}
void Interaction::hover(bool inside,qint64 now){
    if(inside_==inside)return;
    inside_=inside;
    if(!inside_)frozen_.clear();
    deadline_=-1;
    if(!hoverEnabled_||manual_)return;
    if(inside_!=autoOpen_)deadline_=now+(inside_?380:580);
}
bool Interaction::expanded(qint64 now){
    if(deadline_>=0&&now>=deadline_&&!pressed_){
        deadline_=-1;
        autoOpen_=inside_&&hoverEnabled_;
    }
    return manual_||autoOpen_;
}
void Interaction::toggle(){
    if(manual_||autoOpen_){dismiss();return;}
    deadline_=-1;manual_=true;
}
void Interaction::dismiss(){
    manual_=autoOpen_=false;deadline_=-1;
    cancel();frozen_.clear();
}
QVector<Key> Interaction::order(const QVector<Key>& latest){
    if(!inside_){frozen_.clear();return latest;}
    // Keep stable positions on a status change, not empty slots for vanished
    // tasks. Replace a turn in-place only after any held mouse button is up.
    if(pressed_)return frozen_;
    QVector<Key> kept;
    kept.reserve(latest.size());
    for(const auto& visible:std::as_const(frozen_)){
        for(const auto& item:latest)
            if(visible.source==item.source&&visible.chat==item.chat){
                kept.push_back(item);break;
            }
    }
    for(const auto& key:latest)if(!kept.contains(key))kept.push_back(key);
    frozen_=std::move(kept);
    return frozen_;
}
} // namespace studio::rail
