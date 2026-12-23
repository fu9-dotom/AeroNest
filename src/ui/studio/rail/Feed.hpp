#pragma once
#include "Event.hpp"
#include <QHash>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSet>
#include <QStringList>
#include <functional>

namespace studio::rail {
// This type is ONLY for an authorized, in-process source. IPC cannot supply these fields.
struct OwnerChange {
    QString chat, turn, project, request;
    enum Action { Started, Approval, Input, Resolved, FlagOn, FlagOff, Completed, Failed, Interrupted } what;
    QString localId;
    bool verifiedLocalMain=false;
};

// Only an authorized in-process host may project *one* known local main
// conversation and its current turn. No body, output, title or path. Assign
// sample before a read, not on delivery: slower replies may arrive out of order.
struct DesktopStatus {
    QString localId, turn, project, type, turnStatus;
    QStringList activeFlags;
    quint64 sample=0;
    bool verifiedLocalMain=false;
    // Raw waitingOnUserInput alone also covers non-blocking questions.
    bool blockingInputConfirmed=false;
};

class Feed final : public QObject {
public:
    Feed();
    ~Feed() override { stop(); }
    bool start(QString channel, std::function<void(Event)> receive, std::function<void()> lost);
    void stop();
    bool listening() const {return server_.isListening();}
    QString verifiedId(const QString& chat) const {return routes_.value(chat);}
    bool acceptOwner(const OwnerChange&);
    bool acceptDesktop(const DesktopStatus&);
    static QString defaultChannel();
    std::function<void(QString)> chatLost;
    // Called after the synchronous reducer. Ignored events must not change
    // which transport owns a turn or which conversation can be opened.
    std::function<bool(const Event&)> current;
private:
    friend class Runtime;
    bool bindStream(const QString& id);
    void unbindStream(const QString& id);
    bool acceptStream(Event e,bool navigable);
    QSet<QString> streamIds_;
    bool deliverOwner(const Event&, const QString& localId);
    void attach(QLocalSocket*);
    void drain(QLocalSocket*);
    struct Client {QByteArray pending; quint64 seq=0; QHash<QString,QString> chats;};
    QLocalServer server_;
    QHash<QLocalSocket*, Client> clients_;
    QHash<QString,QString> routes_;
    QHash<QString,quint64> observed_;
    std::function<void(Event)> receive_;
    std::function<void()> lost_;
    quint64 serial_=0;
};
} // namespace studio::rail
