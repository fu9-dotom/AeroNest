#pragma once
#include "Ledger.hpp"
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>

namespace studio::rail {
enum class Format { Codex, Claude, Antigravity, Hermes, DeepSeek };
struct ProjectUsage {
    QString name,folder;
    int sessions=0,measured=0;
    qint64 tokens=0;
    bool partial=false;
    QString id; // normalized folder key, not a list position
    qint64 input=0,output=0,cached=0;
    int splits=0,cacheCounts=0;
};
QVector<ProjectUsage> projectUsage(const View& view);
QString sessionTitle(QString text);
QString agentRoot(Format format);
bool localDirectory(const QString& path);

// A local snapshot has no route, request handle, prompt or tool output.
struct ProgressBatch {
    View view;
    bool available=false;
    int reads=0;
    qint64 bytes=0;
};

// Only touched by one worker at a time. cancel() is safe on the UI thread.
class ProgressIndex final {
public:
    explicit ProgressIndex(QString sessionsDirectory,Format format=Format::Codex);
    ~ProgressIndex();
    void cancel(){cancelled_.store(true);}
    ProgressBatch scan(qint64 nowUtcMs);
private:
    struct Cache;
    std::unique_ptr<Cache> cache_;
    std::atomic_bool cancelled_{false};
};

// Created only after separate opt-in. Its lifetime is a cancellation generation.
class ProgressPoller final : public QObject {
public:
    explicit ProgressPoller(std::function<void(ProgressBatch)> deliver,Format format=Format::Codex);
    ~ProgressPoller() override;
    void request();
private:
    std::shared_ptr<ProgressIndex> index_;
    std::function<void(ProgressBatch)> deliver_;
    QTimer timer_;
    bool pending_=false;
};
} // namespace studio::rail
