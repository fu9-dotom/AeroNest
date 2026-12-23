#pragma once
#include "Feed.hpp"
#include "CodexStream.hpp"
#include "Progress.hpp"
#include <memory>
#include <QElapsedTimer>
#include <QTimer>

namespace studio::rail {
// Single-threaded owner of the transport and reducer. Only registered UI actions
// opt in. Constructing settings/preview never creates a running receiver.
class Runtime final : public QObject {
public:
    using Publish=std::function<void(const View&)>;
    Runtime(QString channel,Publish publish);
    ~Runtime() override;
    void configure(bool enabled,bool consent,bool localProgress=false);
    void stop();
    void suspend();
    void resume();
    bool quiet(bool);
    bool muted() const {return quiet_;}
    const View& view() const {return last_;}
    bool suspended() const {return suspended_;}
    quint64 generation() const {return epoch_;}
    void select(const Key&);
    // In-process, same-thread hand-off only. The desktop app does not
    // register an owner without a verified, authorized host.
    std::function<bool(const OwnerChange&)> ownerSink();
    std::function<bool(const DesktopStatus&)> desktopSink();
    CodexStream::Sink streamSink(const StreamBinding&);
    bool listening() const {return feed_.listening();}
    bool connected() const {return local_?localStatus_==Signal::Recent:hookConnected_||ledger_.hasLiveOwner();}
    enum class Signal {None,Hints,Confirmed,Located,Searching,Unavailable,Idle,Recent};
    Signal signalQuality() const;
    QString verified(const Key&) const;
    void refresh();
private:
    template<class T> std::function<bool(const T&)> sink(bool (Feed::*)(const T&));
    void schedule();
    void preferLocal();
    std::unique_ptr<ProgressPoller> poller_;
    std::optional<Key> selected_;
    Signal localStatus_=Signal::None;
    bool local_=false;
    QString channel_;
    Publish publish_;
    Feed feed_;
    Ledger ledger_;
    View last_;
    QTimer update_;
    QElapsedTimer clock_;
    QHash<QString,quint64> streams_;
    quint64 epoch_=1,streamSerial_=0;
    bool hookConnected_=false,suspended_=false,configured_=false,quiet_=false;
};
} // namespace studio::rail
