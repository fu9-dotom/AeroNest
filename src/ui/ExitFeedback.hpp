#pragma once
#include "TrayUi.hpp"
#include <QApplication>
#include <QCursor>
#include <QElapsedTimer>
#include <QPainter>
#include <QWidget>
#include <QMessageBox>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <functional>
#include <memory>

namespace productivity {
// Per-exit HUD. Draw the opaque panel and text together: on a translucent
// top-level window a stylesheet background is not guaranteed to be painted.
enum class ExitStep { Saving, Restoring, Waiting, Finishing };

class ExitPanel final : public QWidget {
    ExitStep step_=ExitStep::Saving;
    qint64 elapsed_=0;
    QString description_;

    static QString detail(ExitStep step) {
        switch(step){
        case ExitStep::Saving:    return QStringLiteral("正在保存卡片布局和备忘录");
        case ExitStep::Restoring: return QStringLiteral("正在恢复桌面图标");
        case ExitStep::Waiting:   return QStringLiteral("正在等待 Windows 确认图标位置");
        case ExitStep::Finishing: return QStringLiteral("桌面已恢复，正在收尾");
        }
        return {};
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        const QRectF bounds=QRectF(rect()).adjusted(1,1,-1,-1);
        const QColor aqua(92,225,231);
        p.setBrush(QColor(16,35,58));
        p.setPen(QPen(QColor(100,162,196),1.1));
        p.drawRoundedRect(bounds,15,15);

        const QRectF ring(18,(height()-24)/2.,24,24);
        p.setPen(QPen(QColor(48,81,105),3));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(ring);
        p.setPen(QPen(aqua,3,Qt::SolidLine,Qt::RoundCap));
        p.drawArc(ring,16*int(90-(elapsed_%1200)*360/1200),-16*110);

        QFont text(QStringLiteral("Microsoft YaHei UI"));
        text.setPixelSize(15);text.setWeight(QFont::DemiBold);
        p.setFont(text);p.setPen(QColor(198,244,255));
        const int left=57;
        const bool slow=elapsed_>=2000;
        const QRect title(left,10,width()-left-(slow?70:16),23);
        p.drawText(title,Qt::AlignVCenter|Qt::AlignLeft,
                   p.fontMetrics().elidedText(accessibleName(),Qt::ElideRight,title.width()));
        if(slow){
            const QRect chip(width()-62,11,48,21);
            p.setPen(Qt::NoPen);p.setBrush(QColor(39,69,88));
            p.drawRoundedRect(chip,8,8);
            text.setPixelSize(12);p.setFont(text);p.setPen(aqua);
            const auto seconds=elapsed_/1000;
            const QString time=seconds<60?QString::number(seconds)+QStringLiteral(" 秒"):
                QString::number(seconds/60)+QStringLiteral(" 分");
            p.drawText(chip,Qt::AlignCenter,time);
        }
        text.setWeight(QFont::Normal);text.setPixelSize(13);p.setFont(text);
        p.setPen(QColor(210,224,241));
        const QRect sub(left,35,width()-left-14,21);
        p.drawText(sub,Qt::AlignVCenter|Qt::AlignLeft,
                   p.fontMetrics().elidedText(description_,Qt::ElideRight,sub.width()));
    }
public:
    ExitPanel():QWidget(nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|
                                Qt::WindowDoesNotAcceptFocus|Qt::WindowTransparentForInput|
                                Qt::NoDropShadowWindowHint) {
        setObjectName(QStringLiteral("aeroExitProgress"));
        setAccessibleName(QStringLiteral("AeroNest 正在退出"));
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);
    }
    void refresh(ExitStep step,qint64 ms){
        const auto last=elapsed_;
        elapsed_=ms;
        if(description_.isEmpty()||step!=step_){
            step_=step;
            description_=detail(step);
            setAccessibleDescription(description_);
            update();
        }else if(ms/1000!=last/1000)update();
        else update(12,12,38,42);
    }
};

// No notifications, input grabs or background polling while the app is idle.
class ExitFeedback final : public QObject {
    QPointer<TrayUi> tray_;
    std::unique_ptr<ExitPanel> hint_;
    QPointer<QMessageBox> failure_;
    QPointer<QScreen> screen_;
    QElapsedTimer elapsed_;
    QTimer delay_;
    ExitStep step_=ExitStep::Saving;
    bool active_=false;
    void tick(){
        if(!active_)return;
        if(QApplication::activeModalWidget()){
            if(hint_)hint_->hide();
            return;
        }
        if(!screen_)screen_=QGuiApplication::primaryScreen();
        if(!screen_)return;
        if(!hint_)hint_=std::make_unique<ExitPanel>();
        const auto area=screen_->availableGeometry();
        const int width=qMin(314,area.width()-12);
        if(width<170||area.height()<70){hint_->hide();return;}
        const int height=68;
        const QRect frame(area.left()+(area.width()-width)/2,
                          qMax(area.top(),area.bottom()+1-height-36),width,height);
        if(frame!=hint_->geometry())hint_->setGeometry(frame);
        hint_->refresh(step_,elapsed_.elapsed());
        if(!hint_->isVisible())hint_->show();
    }
    void phase(ExitStep step){
        if(!active_||step_==step)return;
        step_=step;
        if(hint_)tick();
    }
    void dismissFailure(){
        if(!failure_)return;
        auto* old=failure_.data();failure_.clear();
        old->hide();old->deleteLater();
    }
public:
    ExitFeedback(){
        connect(&delay_,&QTimer::timeout,this,[this]{
            if(delay_.interval()!=80)delay_.setInterval(80);
            tick();
        });
    }
    ~ExitFeedback() override {dismissFailure();}
    void begin(TrayUi* tray){
        if(active_)return;
        dismissFailure();active_=true;step_=ExitStep::Saving;tray_=tray;
        if(tray_)tray_->setExiting(true);
        screen_=QGuiApplication::screenAt(QCursor::pos());
        elapsed_.start();
        // Brief exits need no flash. Once visible, stay responsive even
        // after a modal confirmation has temporarily covered the window.
        delay_.start(280);
    }
    void restoring(){phase(ExitStep::Restoring);}
    void waiting(){phase(ExitStep::Waiting);}
    void finishing(){phase(ExitStep::Finishing);}
    void end(){
        delay_.stop();active_=false;screen_.clear();hint_.reset();dismissFailure();
        if(tray_)tray_->setExiting(false);
        tray_.clear();
    }
    void retryPrompt(std::function<void()> retry){
        end();
        auto *box=new QMessageBox(QMessageBox::Warning,QStringLiteral("AeroNest · 退出未完成"),
            QStringLiteral("Windows 尚未确认桌面图标已恢复。卡片仍保留，请稍后重试。"),
            QMessageBox::Retry|QMessageBox::Close);
        failure_=box;
        box->setObjectName(QStringLiteral("aeroExitRetry"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setWindowModality(Qt::NonModal);
        box->button(QMessageBox::Retry)->setText(QStringLiteral("重试退出"));
        box->button(QMessageBox::Close)->setText(QStringLiteral("稍后再试"));
        connect(box,&QMessageBox::finished,this,[this,box,retry=std::move(retry)](int choice) {
            if(failure_!=box)return;
            failure_.clear();
            if(choice==QMessageBox::Retry)retry();
        });
        box->show();
    }
};
}
