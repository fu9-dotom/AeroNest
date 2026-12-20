#pragma once
#include "Protocol.h"
#include <algorithm>
#include <iterator>
#include <memory>

// A frame is a unit of transport only. Only the complete selection enters the
// existing desktop transaction, with one readback, one undo and one refresh.
namespace native_v3::transfer {
constexpr size_t StagingBytes=64u*1024u*1024u;
inline bool batchCommand(LONG command){
    return command==LONG(Command::HideBatch)||command==LONG(Command::RevealBatch);
}
inline Reply rejected(){
    Reply r; r.complete=r.othersUnchanged=r.originalStateVerified=true; r.hr=E_INVALIDARG; return r;
}

class Inbox {
    LONG command_=0,lastSerial_=0;
    POINT point_{};
    size_t bytes_=0,total_=0;
    std::vector<Item> staged_;
    ULONGLONG receipt_=0;
    size_t cursor_=0;
    std::vector<PlacedPoint> tail_;

    Reply reject(){clear();return rejected();}
    Reply more(const Request& req){
        if(!receipt_||req.rollbackToken!=receipt_||req.batchCount||req.batchBytes||
           req.batchOffset!=cursor_||req.batchTotal!=tail_.size()||cursor_>=tail_.size())
            return reject();
        const size_t end=std::min(cursor_+BatchMax,tail_.size());
        Reply r;r.complete=r.othersUnchanged=r.success=true;r.hr=S_OK;r.token=receipt_;
        r.placements.assign(tail_.begin()+cursor_,tail_.begin()+end);
        cursor_=end;
        if(cursor_==tail_.size())clear();
        return r;
    }
public:
    void clear(){*this=Inbox{};}
    template<class Apply>
    Reply accept(const Request& req,Apply&& apply){
        if(req.command==LONG(Command::PlacementPage))return more(req);
        if(!batchCommand(req.command))return reject();
        if(!req.batchOffset){
            clear();command_=req.command;point_=req.point;total_=req.batchTotal;
        }else if(!lastSerial_||std::int64_t(req.serial)!=std::int64_t(lastSerial_)+1)
            return reject();
        if(!total_||req.batchTotal!=total_||total_>StagingBytes/sizeof(BatchItemHeader)||
           req.batchOffset!=staged_.size()||staged_.size()>=total_||
           req.batchCount>total_-staged_.size()||req.batchBytes>StagingBytes-bytes_||
           req.command!=command_||req.point.x!=point_.x||req.point.y!=point_.y)return reject();
        std::vector<Item> frame;
        if(!decodeBatch(req.batch,req.batchBytes,req.batchCount,frame))return reject();
        lastSerial_=req.serial;bytes_+=req.batchBytes;
        if(staged_.empty())staged_=std::move(frame);
        else staged_.insert(staged_.end(),std::make_move_iterator(frame.begin()),std::make_move_iterator(frame.end()));
        if(staged_.size()<total_){
            Reply wait;wait.complete=wait.success=wait.originalStateVerified=wait.othersUnchanged=true;
            wait.hr=S_FALSE;
            return wait;
        }
        std::vector<Item> items=std::move(staged_);
        clear();
        // Do not run any native operation for an incomplete or invalid prefix.
        auto answer=apply(Command(req.command),req.point,items);
        if(answer.success&&answer.placements.size()>BatchMax){
            receipt_=answer.token;cursor_=BatchMax;
            tail_=std::move(answer.placements);
            answer.placements.assign(tail_.begin(),tail_.begin()+BatchMax);
        }
        return answer;
    }
};

template<class Send>
Reply send(Command command,const std::vector<Item>& items,POINT point,Send&& transmit){
    if(items.empty()||!batchCommand(LONG(command)))return rejected();
    // Validate and partition before sending the first frame. Long paths can
    // fill the byte budget even when there are only a few selected items.
    std::vector<size_t> ends;
    size_t bytes=0,frameBytes=0,first=0;
    for(size_t i=0;i<items.size();++i){
        const auto& it=items[i];
        if(it.key.empty()||it.key.size()>=TextMax||it.path.size()>=TextMax||
           it.key.find(L'\0')!=it.key.npos||it.path.find(L'\0')!=it.path.npos||
           it.child.size()>PidlMax||!pidlValid(it.child.data(),ULONG(it.child.size())))return rejected();
        const auto n=sizeof(BatchItemHeader)+(it.key.size()+it.path.size())*sizeof(wchar_t)+it.child.size();
        if(n>BatchBytesMax||n>StagingBytes-bytes)return rejected();
        if(i-first==BatchMax||n>BatchBytesMax-frameBytes){
            ends.push_back(i);first=i;frameBytes=0;
        }
        bytes+=n;frameBytes+=n;
    }
    ends.push_back(items.size());
    first=0;
    Reply result;
    for(const auto end:ends){
        auto req=std::make_unique<Request>();req->command=LONG(command);req->point=point;
        req->batchOffset=ULONG(first);req->batchTotal=ULONG(items.size());
        std::vector<Item> page;
        if(ends.size()>1)page.assign(items.begin()+first,items.begin()+end);
        if(!encodeBatch(ends.size()==1?items:page,req->batch,req->batchBytes,req->batchCount))return rejected();
        result=transmit(std::move(req));
        if(!result.complete||!result.success)return result;
        if(end!=items.size()&&(result.hr!=S_FALSE||!result.originalStateVerified||result.token))return rejected();
        first=end;
    }
    if(command!=Command::RevealBatch||items.size()<=BatchMax||!result.token)return result;
    // Subsequent reads are bound to the original receipt. Never publish a
    // partial list: a missing page will make the model roll back that receipt.
    if(result.placements.size()!=BatchMax){result.placements.clear();return result;}
    result.placements.reserve(items.size());
    while(result.placements.size()<items.size()){
        auto req=std::make_unique<Request>();req->command=LONG(Command::PlacementPage);
        req->rollbackToken=result.token;req->batchOffset=ULONG(result.placements.size());
        req->batchTotal=ULONG(items.size());
        auto page=transmit(std::move(req));
        if(!page.complete)return page;
        if(!page.success||page.token!=result.token||
           page.placements.size()!=std::min(BatchMax,items.size()-result.placements.size())){
            result.placements.clear();return result;
        }
        result.placements.insert(result.placements.end(),page.placements.begin(),page.placements.end());
    }
    return result;
}
} // namespace native_v3::transfer
