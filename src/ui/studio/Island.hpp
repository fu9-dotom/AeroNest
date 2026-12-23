#pragma once
#include "Preferences.hpp"
#include "Dashboard.hpp"
#include "IslandMotion.hpp"
#include "rail/Interaction.hpp"
#include "rail/Options.hpp"
#include "rail/Placement.hpp"
#include <QDateTime>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <functional>

namespace studio {
struct IslandHooks {
    std::function<bool(WId)> place;
    std::function<void()> settings;
    std::function<std::vector<QRect>()> occupied;
    std::function<void(const rail::Key&)> selected;
    std::optional<WorkspaceHooks> workspace;
    std::function<QString(QString,QJsonValue)> display;

};

// Independent, non-activating native tool. No settings-window owner or browser.
class Island final:public QWidget {
public:
    explicit Island(Preferences prefs,IslandHooks hooks);
    static bool placeFloating(WId);
    void configure(Preferences prefs);
    void setOptions(rail::Options options);
    void setAppearance(const rail::Options&);
    void setDisplay(const rail::Options&);
    void setView(const rail::View& view);
    void setExpanded(bool open);
    void setPaused(bool paused);
    void dismiss();
    void reflow();
    void showFromTray();
    bool enabled() const {return prefs_.island;}
    bool expanded() const {return open_;}
    bool sampling() const {return sample_.isActive()||(workspace()&&deck_->sampling());}
    bool workspace() const {return deck_&&!options_.classic;}
    QString visibleWidgets() const {return workspace()?deck_->visibleWidgets():QString{};}
    int rowCount() const {return int(view_.rows.size());}
    int firstRow() const {return first_;}
    QString hint() const {return hint_;}
    bool needsLayout() const {return workspace()||view_.primary.has_value()||open_||isVisible();}
    static rail::View example();
    static void paintExample(QPainter&,const QRectF&,const QDateTime&,qreal phase,bool meters,QString colour="#101d33",int transparency=32);
protected:
    bool event(QEvent*) override;
    bool nativeEvent(const QByteArray&,void*,qintptr*) override;
    void paintEvent(QPaintEvent*)override;
    void enterEvent(QEnterEvent*)override;
    void leaveEvent(QEvent*)override;
    void mouseMoveEvent(QMouseEvent*)override;
    void mousePressEvent(QMouseEvent*)override;
    void mouseReleaseEvent(QMouseEvent*)override;
    void wheelEvent(QWheelEvent*)override;
    void keyPressEvent(QKeyEvent*)override;
    void contextMenuEvent(QContextMenuEvent*)override;
    void closeEvent(QCloseEvent*)override;
    void hideEvent(QHideEvent*)override;
private:
    struct Face;
    enum class Hit { None, Toggle, Row, Settings };
    struct Target {Hit type=Hit::None;int slot=-1;std::optional<rail::Key> key;};
    void settle();
    bool placeCurrent(WId id);
    void changeDisplay(const QString& key,QJsonValue value);
    void layoutWindow(const QRect& target);
    void tick(qreal progress);
    void finishMotion();
    void updatePointer();
    glass::Shape surface() const;
    void syncOrder();
    void engage(const Target&);
    void execute(const Target&);
    void hoverChanged(bool inside);
    void actions(QPoint where);
    void requestFold();
    void foldIfIdle();
    void resetPill();
    void clearPress();
    void sample();
    void timers();
    void scrollBy(int amount);
    Target hitAt(QPointF p) const;
    void notify(QString message);
    Preferences prefs_;
    IslandHooks hooks_;
    rail::Options options_;
    rail::View view_;
    rail::Interaction input_;
    QVector<rail::Key> order_;
    QElapsedTimer clock_;
    QTimer pulse_,hover_,sample_,notice_,fold_;
    // The animation only owns the transition. Final geometry, hit regions,
    // and what may be sampled are always determined by the live workspace.
    QVariantAnimation morph_;
    QRect fromRect_,toRect_,pillRect_,sheetRect_;
    qreal fromMix_=0.,mix_=0.;
    bool transitioning_=false,wantMotion_=false,immediate_=false;
    int zoomWheel_=0;
    bool inside_=false,blockHover_=false;
    bool open_=false,tray_=false,paused_=false,layoutBusy_=false,animates_=false;
    WId coveringShell_{};
    bool triedShellRepair_=false;
    int first_=0,wheel_=0,hot_=-1,focus_=-1;
    int cpu_=-1,ram_=-1;
    quint64 idle_=0,total_=0;
    Target down_;
    QString hint_;
    std::unique_ptr<Dashboard> deck_;
    glass::Backdrop frost_{*this,[this]{return surface();}};
};
} // namespace studio
