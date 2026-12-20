#pragma once
#include "NativeLayoutStore.h"
#include <algorithm>

namespace card_tabs {
using native_layout::Workspace;
using native_layout::TabGroup;
using native_layout::CardState;

inline const CardState* find(const Workspace& w,const QString& id){
    for(const auto& c:w.cards)if(c.id==id)return &c;
    return nullptr;
}
inline QStringList pagesOf(const Workspace& w,const QString& id){
    const auto* g=groupFor(w,id);
    return g?g->pages:QStringList{id};
}
inline bool activate(Workspace& w,const QString& current,const QString& page){
    for(auto& g:w.groups)if(g.active==current&&g.pages.contains(page)){
        g.active=page;
        return true;
    }
    return false;
}
inline bool setPosition(Workspace& w,const QString& current,Position position){
    for(auto& g:w.groups)if(g.active==current){
        g.position=position;
        w.version=native_layout::versionForWrite(w);
        return true;
    }
    return false;
}

// Merge two distinct visible hosts. The caller stays selected and its frame
// is retained. No row, native item, title, shelf preference or order is copied.
inline bool join(Workspace& w,const QString& here,const QString& other,
                 Position initialPosition=Position::Top){
    const auto* c=find(w,here);
    if(!c||here==other||!find(w,other)||!pageVisible(w,here)||!pageVisible(w,other))return false;
    const auto* parent=groupFor(w,here);
    TabGroup g=parent?*parent:TabGroup{{here},here,c->anchorDip,c->expandedSizeDip,false,c->pinned};
    // A dock can seed the first group. Subsequent joins keep the user's
    // explicit tab choice, including when the incoming page was a rail.
    if(!parent)g.position=initialPosition;
    if(g.pages.contains(other))return false;
    g.pages.append(pagesOf(w,other));
    g.collapsed=false;
    // Same minimum across file and grid pages so a switch never moves a grip.
    g.expandedSizeDip=g.expandedSizeDip.expandedTo({250.,160.});
    w.groups.removeIf([&](const TabGroup& old){return old.active==here||old.active==other;});
    w.groups.append(std::move(g));
    w.version=native_layout::versionForWrite(w);
    return true;
}
// Removing a page affects one group only. Pick its right neighbour (then
// left at the end); a singleton resumes its standalone presentation.
inline bool detach(Workspace& w,const QString& page,bool all=false){
    for(auto it=w.groups.begin();it!=w.groups.end();++it){
        auto& g=*it;
        const auto i=g.pages.indexOf(page);
        if(i<0)continue;
        if(all||g.pages.size()==2)w.groups.erase(it);
        else{
            g.pages.removeAt(i);
            if(g.active==page)g.active=g.pages.at(std::min(i,g.pages.size()-1));
        }
        return true;
    }
    return false;
}
} // namespace card_tabs
