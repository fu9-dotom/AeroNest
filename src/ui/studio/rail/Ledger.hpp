#pragma once
#include "Event.hpp"
#include <QHash>
#include <QSet>
#include <QVector>

namespace studio::rail {
struct Key {
    Source source=Source::Hook;
    QString chat,turn;
    bool operator==(const Key& b)const{return source==b.source&&chat==b.chat&&turn==b.turn;}
    bool operator!=(const Key& b)const{return !(*this==b);}
};
enum class State { Submitted,Running,Hint,Approval,Input,Checking,Done,Failed,Interrupted,Unknown };
inline bool waiting(State s){return s==State::Approval||s==State::Input;}
inline bool terminal(State s){return s==State::Done||s==State::Failed||s==State::Interrupted;}

enum class Activity { None, Thinking, Tool, Command, Editing, Compacting };
struct Row {
    Key key;
    QString project;
    int number=0;
    State state=State::Submitted;
    std::optional<qint64> since;
    bool numbered=false;
    // Local rows use UTC milliseconds; push rows retain the monotonic ledger clock.
    Activity activity=Activity::None;
    int contextPercent=-1; // -1 is unknown, not 0% and not task completion.
    qint64 lastActivity=0;
    // Only transient display metadata; no transcript content enters the view.
    QString folder,model;
    int primaryLeft=-1,secondaryLeft=-1;
    int primaryMinutes=0,secondaryMinutes=0;
    qint64 primaryReset=0,secondaryReset=0;
    qint64 turnTokens=-1,limitsAt=0;
    // Never substitute an agent's prompt, model output or repository path for a name.
    QString title;
    qint64 sessionTokens=-1; // a cumulative session counter, not an account entitlement
    // Input includes cached tokens; output includes reasoning. These are subsets, not addends.
    qint64 sessionInput=-1,sessionOutput=-1,sessionCached=-1;
    QString label() const {
        const auto& name=title.isEmpty()?project:title;
        return numbered?name+QStringLiteral(" · %1").arg(number):name;
    }
    QString displayTitle() const {
        if(key.source!=Source::Local||!title.isEmpty())return label();
        return QStringLiteral("未命名会话")+(numbered?QStringLiteral(" · %1").arg(number):QString{});
    }
};
struct View {
    QVector<Row> rows;
    std::optional<Key> primary;
    int running=0,waiting=0,done=0;
    qint64 nowMs=0;
    const Row* find(const Key&) const;
    // Finished includes errors and interruptions, without counting them as successes.
    int ended() const {
        int total=0;
        for(const auto& r:rows)total+=int(terminal(r.state));
        return total;
    }
};

// The caller provides a monotonic clock. All records are process-local.
class Ledger {
public:
    void apply(const Event&,quint64 epoch,qint64 nowMs);
    void invalidate(quint64 nextEpoch);
    void disconnectHook(const QString& chat,qint64 nowMs);
    void silence();
    void select(Key);
    bool current(const Key&) const;
    bool accepted(const Event&) const;
    bool hasLiveOwner() const;
    void detachOwner(const QString& chat,qint64 nowMs);
    void clear();
    View snapshot(qint64 nowMs);
private:
    struct Request {State type; qint64 since;};
    struct Record {
        Row row;
        quint64 lastEvent=0;
        qint64 touched=0,created=0,notifyUntil=0,chosen=0;
        std::optional<qint64> started;
        QHash<QString,Request> requests;
        QSet<QString> resolved;
        void unknown(qint64 when);
        void activity();
        void updateRequests();
        bool expire(qint64 now);
    };
    void prune(qint64);
    // A quiet, uncompleted turn can be revived by fresh activity. Keep just
    // its identity and concrete resolutions, not a row, reminder or timer.
    struct Dormant {Source source; QString turn; QSet<QString> resolved;};
    QHash<QString,Dormant> dormant_;
    QHash<QString,Record> active_;
    // Provisional history cannot retire an owner's turn, even after a rebind.
    QHash<QString,QSet<QString>> retired_,retiredHints_;
    QHash<QString,QHash<QString,int>> numbers_;
    quint64 epoch_=1,hookSeq_=0,ownerSeq_=0;
    qint64 now_=0,choice_=0;
    int allocated_=0;
};
} // namespace studio::rail
