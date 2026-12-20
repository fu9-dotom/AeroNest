#pragma once
#include "Protocol.h"
#include <algorithm>
#include <cstdint>
#include <tuple>
#include <vector>

namespace native_v3::group_drop {
namespace detail {
inline bool planCells(RECT work,POINT spacing,int icon,bool align,POINT anchor,POINT drop,
                      const std::vector<POINT>& occupied,std::size_t count,std::vector<POINT>& output){
    using I = std::int64_t;
    const I sx=std::max<LONG>(spacing.x,icon),sy=std::max<LONG>(spacing.y,icon);
    if(sx<=0||sy<=0||sx>1000000||sy>1000000)return false;
    const I left=work.left,top=work.top,right=I(work.right)-sx,bottom=I(work.bottom)-sy;
    if(left>right||top>bottom||left< -1000000||top< -1000000||right>1000000||bottom>1000000)return false;
    const I px=std::clamp<I>(drop.x,left,right),py=std::clamp<I>(drop.y,top,bottom);
    const auto start=[](I low,I origin,I step){return low+((origin-low)%step+step)%step;};
    const I x0=start(left,align?anchor.x:px,sx),y0=start(top,align?anchor.y:py,sy);
    if(x0>right||y0>bottom)return false;
    const I cols=(right-x0)/sx+1,rows=(bottom-y0)/sy+1;
    if(cols*rows>262144 || static_cast<std::size_t>(cols*rows)<count)return false;
    std::vector<unsigned char> blocked(std::size_t(cols*rows),0);
    // Only the four neighbours of an existing icon can overlap its footprint.
    for(auto p:occupied){
        const I dx=I(p.x)-x0,dy=I(p.y)-y0;
        if(dx<=-sx||dy<=-sy||dx>=cols*sx||dy>=rows*sy)continue;
        for(I j=std::max<I>(0,dy/sy);j<rows&&j*sy<dy+sy;++j)
            for(I i=std::max<I>(0,dx/sx);i<cols&&i*sx<dx+sx;++i)
                if(i*sx>dx-sx&&j*sy>dy-sy)blocked[std::size_t(j*cols+i)]=1;
    }
    struct Candidate { I distance; int direction; POINT point; };
    std::vector<Candidate> cells;
    cells.reserve(blocked.size());
    for(I j=0;j<rows;++j)for(I i=0;i<cols;++i){
        if(blocked[std::size_t(j*cols+i)])continue;
        const I x=x0+i*sx,y=y0+j*sy,dx=x-px,dy=y-py;
        cells.push_back({dx*dx+dy*dy,(dy<0?2:0)+(dx<0?1:0),{LONG(x),LONG(y)}});
    }
    if(cells.size()<count)return false;
    // The item actually dragged owns the closest cell. The remaining items
    // keep their relative card order in reading order around the anchor.
    std::partial_sort(cells.begin(),cells.begin()+count,cells.end(),[](auto& a,auto& b){
        return std::tie(a.distance,a.direction,a.point.y,a.point.x)<
               std::tie(b.distance,b.direction,b.point.y,b.point.x);
    });
    std::vector<POINT> out;out.reserve(count);
    for(std::size_t i=0;i<count;++i)out.push_back(cells[i].point);
    std::sort(out.begin()+1,out.end(),[](POINT a,POINT b){return std::tie(a.y,a.x)<std::tie(b.y,b.x);});
    output.swap(out);
    return true;
}
} // namespace detail

// Plan privately in desktop client pixels. A failed plan does not publish
// even a prefix. With snap disabled, preserve the exact cursor position
// first. If that lattice wastes the last free row/column on a tight screen,
// try the items' old alignment and the work-area origin before giving up.
inline bool plan(RECT work,POINT spacing,int icon,DWORD flags,POINT anchor,POINT drop,
                 const std::vector<POINT>& occupied,std::size_t count,std::vector<POINT>& output){
    if(count<2||(flags&FWF_AUTOARRANGE))return false;
    const auto tryCells=[&](bool align,POINT at){
        return detail::planCells(work,spacing,icon,align,at,drop,occupied,count,output);
    };
    if(flags&FWF_SNAPTOGRID)return tryCells(true,anchor);
    return tryCells(false,drop)||tryCells(true,anchor)||tryCells(true,{work.left,work.top});
}
} // namespace native_v3::group_drop
