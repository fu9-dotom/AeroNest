#pragma once
#include "Event.hpp"
#include <QJsonObject>
#include <QSet>
#include <functional>

namespace studio::rail {
// Chosen by the authorized host, never by a hook or a frame. In particular,
// an ephemeral App Server thread does not imply a desktop deep link.
struct StreamBinding {
    QString localId, project;
    bool verifiedLocalMain=false, navigable=false;
};

// One ordered, metadata-only projection from a client which already owns the
// thread. No filesystem, session discovery, JSON-RPC transport or replies.
// The host assigns the sequence BEFORE queueing work on the UI thread.
class CodexStream {
public:
    using Sink=std::function<bool(quint64,const QJsonObject&)>;
    // Use only on the authorized producer side, before handing data to the UI.
    // The downstream sink still rejects any unprojected payload.
    static Sink projectFromHost(const StreamBinding&,Sink metadata);
    explicit CodexStream(StreamBinding binding);
    bool valid() const;
    bool detached() const {return detached_;}
    std::optional<Event> next(quint64 sequence,const QJsonObject& frame);
private:
    StreamBinding binding_;
    QString turn_;
    QSet<QString> retired_;
    quint64 last_=0;
    bool closing_=false, detached_=false;
};
} // namespace studio::rail
