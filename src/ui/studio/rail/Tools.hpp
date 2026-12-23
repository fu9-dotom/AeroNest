#pragma once
#include <QHash>
#include <QString>
#include <QUrl>
#include <QVector>
#include <optional>

namespace studio::rail {

// The clock is supplied by the owner; time does not depend on paint frequency.
class Focus final {
public:
    enum Mode { Work, Rest, Stopwatch };
    Mode mode=Work;
    bool running=false,done=false;
    qint64 duration() const {return mode==Work ? 1500000 : mode==Rest ? 300000 : 0;}
    qint64 elapsed(qint64 now) const;
    QString display(qint64 now) const;
    void reset(Mode);
    void toggle(qint64 now);
    bool tick(qint64 now);
private:
    qint64 held_=0,since_=0;
};

// Read-only desktop diagnostics. No network I/O, no connection attempts.
struct DevPort {
    quint16 number=0;
    quint32 pid=0;
    QString process;
    bool v6=false;
    QString address() const {
        return (v6?QStringLiteral("[::1]:"):QStringLiteral("127.0.0.1:"))+QString::number(number);
    }
    QString key() const {return address()+"@"+QString::number(pid);}
};
struct DevPorts {
    QVector<DevPort> rows;
    bool available=false;
    static bool development(const QString& executable,quint16 port);
    static DevPorts collect();
};

struct Counters {
    quint64 idle=0,total=0;
    quint64 ram=0,available=0;
    struct Link {quint64 in=0,out=0;};
    QHash<quint64,Link> links;
    static Counters system();
};
struct Metrics {
    int cpu=-1;
    QString memory;
    qint64 upload=-1,download=-1;
    static Metrics delta(const Counters& old,const Counters& next,qint64 ms);
    static QString speed(qint64 bytes);
};

// Passive lookup only reads a local .git/HEAD. Status via Git for Windows
// runs only for a working tree explicitly chosen by the user.
struct Repo {
    QString root,branch,reason;
    int ahead=0,behind=0,staged=0,changed=0,untracked=0,conflicts=0;
    bool detailed=false;
    static Repo head(const QString& path);
    static Repo status(const QString& path);
    static bool parse(QByteArrayView data,Repo& result);
};

class Translate final {
public:
    static constexpr int limit=500;
    static std::optional<QUrl> request(const QString& plain,bool toChinese);
    static QString reply(QByteArrayView bytes);
};
} // namespace studio::rail
