#pragma once
#include <QDialog>
#include <QJsonObject>
#include <functional>
#include <memory>

namespace studio {
// Commands may select an existing card; no user-entered path, script or
// shell verb ever crosses this boundary.
struct WindowHooks {
    std::function<QJsonObject()> snapshot;
    std::function<QString(const QJsonObject&)> command;
    std::function<void()> classic;
    // Read the Windows login shortcut only when its page is actually opened.
    std::function<void()> syncStartup;
};
class StudioWindow final:public QDialog {
public:
    StudioWindow(QString cache,WindowHooks hooks);
    ~StudioWindow()override;
    void present();
    void refresh();
    bool ready()const;
    void shutdown();
protected:
    void resizeEvent(QResizeEvent*)override;
    void showEvent(QShowEvent*)override;
    void hideEvent(QHideEvent*)override;
private:
    struct Bridge;
    std::unique_ptr<Bridge> bridge_;
    WindowHooks hooks_;
    QString cache_;
    QWidget* surface_=nullptr;
    bool linked_=false,pending_=false;
    quint64 epoch_=0;
    void start();
    void bounds();
    void fallback();
    void handle(const QString& message);
    void publish(const QString& error=QString(),bool reply=false);
};
} // namespace studio
