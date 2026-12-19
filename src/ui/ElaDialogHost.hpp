#pragma once

#include <ElaApplication.h>
#include <ElaDialog.h>
#include <ElaPushButton.h>
#include <ElaText.h>
#include <ElaTheme.h>
#include <ElaToggleSwitch.h>
#include <QApplication>
#include <QCoreApplication>
#include <QDateTimeEdit>
#include <QDir>
#include <QFont>
#include <QFontMetrics>
#include <QIcon>
#include <QLabel>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QToolButton>
#include <QVariant>
#include <algorithm>

// Genuine Ela windows/controls. This adapter owns presentation only: it does not
// read user configuration, connect the desktop bridge, or alter a desktop item.
namespace aero_ela {
// QLabel's WordWrap does not split an unbroken filename/error token. Keep its
// raw text API but use an explicit anywhere-wrapping presentation for such text.
class WrappingLabel : public QLabel {
public:
    using QLabel::QLabel;
    int heightForWidth(int width) const override {
        if(!wordWrap())return QLabel::heightForWidth(width);
        if(text().isEmpty())return 0;
        const auto margins=contentsMargins();
        const int available=std::max(1,width-margins.left()-margins.right()-2*margin());
        const auto bounds=fontMetrics().boundingRect(QRect(0,0,available,1000000),
            Qt::AlignLeft|Qt::AlignTop|Qt::TextWordWrap|Qt::TextWrapAnywhere,text());
        return bounds.height()+margins.top()+margins.bottom()+2*margin();
    }
    QSize sizeHint() const override {
        if(!wordWrap())return QLabel::sizeHint();
        if(text().isEmpty())return {};
        const int width=std::min(480,std::max(1,QLabel::sizeHint().width()));
        return {width,heightForWidth(width)};
    }
    QSize minimumSizeHint() const override {
        if(!wordWrap())return QLabel::minimumSizeHint();
        return {0,text().isEmpty()?0:fontMetrics().height()+2*margin()};
    }
protected:
    void paintEvent(QPaintEvent* event) override {
        if(!wordWrap()){QLabel::paintEvent(event);return;}
        QFrame::paintEvent(event);
        QPainter painter(this);painter.setFont(font());painter.setPen(palette().color(QPalette::WindowText));
        const auto area=contentsRect().adjusted(margin(),margin(),-margin(),-margin());
        painter.drawText(area,Qt::AlignLeft|Qt::AlignTop|Qt::TextWordWrap|Qt::TextWrapAnywhere,text());
    }
};

inline void initialize() {
    static const bool initialized=[] {
        eApp->init();
        eApp->setWindowDisplayMode(ElaApplicationType::Normal);
        eTheme->setThemeMode(ElaThemeType::Light);
        eApp->setFontPixelSize(14);
        QFont body(QStringLiteral("Microsoft YaHei UI"));
        body.setPixelSize(14);body.setStyleHint(QFont::SansSerif);
        body.setHintingPreference(QFont::PreferFullHinting);
        QApplication::setFont(body);
        return true;
    }();
    Q_UNUSED(initialized);
}
inline QWidget* preparedParent(QWidget* parent) {initialize();return parent;}

class Dialog : public ElaDialog {
public:
    explicit Dialog(QWidget* parent=nullptr):ElaDialog(preparedParent(parent)) {
        setProperty("elaDialog",true);
        setProperty("aeroDialog",true);
        setAppBarHeight(40);
        setWindowButtonFlags(ElaAppBarType::CloseButtonHint);
        setIsStayTop(false);
        setIsDefaultClosed(false);
        // ElaAppBar initially reserves its own top margin. Callers in this
        // adapter already include the titlebar in their layout margins.
        setContentsMargins(0,0,0,0);
        // Native caption buttons are not dialog form actions. The upstream
        // close icon is a QPushButton and would otherwise steal the default
        // Enter action on first show or while tabbing through the form.
        for(auto* bar:findChildren<ElaAppBar*>()) {
            for(auto* button:bar->findChildren<QPushButton*>()) {button->setAutoDefault(false);button->setDefault(false);button->setFocusPolicy(Qt::NoFocus);}
            for(auto* button:bar->findChildren<QToolButton*>())button->setFocusPolicy(Qt::NoFocus);
        }
        // Ela's default close path closes the native handle directly. Route the
        // titlebar button through the virtual QDialog rejection contract instead.
        connect(this,&ElaDialog::closeButtonClicked,this,[this]{reject();});
    }
};

// Ela supplies the real visual switch. Preserve the keyboard operation that
// users had with the former QCheckBox as well as a visible focus indicator.
class ToggleSwitch : public ElaToggleSwitch {
public:
    explicit ToggleSwitch(QWidget* parent=nullptr):ElaToggleSwitch(parent) {setFocusPolicy(Qt::StrongFocus);}
protected:
    void keyPressEvent(QKeyEvent* event) override {
        if(event->key()==Qt::Key_Space){event->accept();return;}
        ElaToggleSwitch::keyPressEvent(event);
    }
    void keyReleaseEvent(QKeyEvent* event) override {
        if(event->key()==Qt::Key_Space){if(!event->isAutoRepeat()&&isEnabled())setIsToggled(!getIsToggled());event->accept();return;}
        ElaToggleSwitch::keyReleaseEvent(event);
    }
    void paintEvent(QPaintEvent* event) override {
        ElaToggleSwitch::paintEvent(event);
        if(hasFocus()) {QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);painter.setPen(QPen(QColor("#0078D4"),1));painter.setBrush(Qt::NoBrush);painter.drawRoundedRect(rect().adjusted(1,1,-2,-2),5,5);}
    }
};

inline QLabel* label(const QString& text,int pixels,QWidget* parent,bool bold=false) {
    // ElaText deliberately reapplies its theme palette on paint. Semantic
    // captions/errors use QLabel so their role color survives the first frame;
    // headings and main labels keep the upstream ElaText implementation.
    QLabel* result=nullptr;
    if(pixels<14)result=new WrappingLabel(text,parent);else result=new ElaText(text,pixels,parent);
    auto font=result->font();font.setPixelSize(pixels);font.setBold(bold);result->setFont(font);
    result->setTextFormat(Qt::PlainText);
    return result;
}
inline void role(QWidget* widget,const char* roleName) {
    widget->setProperty("aeroRole",QString::fromLatin1(roleName));
    auto* label=qobject_cast<QLabel*>(widget);if(!label)return;
    auto palette=label->palette();
    const bool error=qstrcmp(roleName,"error")==0;
    const bool caption=qstrcmp(roleName,"caption")==0;
    const QColor color(error?"#B3261E":caption?"#63717F":"#202124");
    palette.setColor(QPalette::WindowText,color);palette.setColor(QPalette::Text,color);
    label->setPalette(palette);
}
inline ElaPushButton* button(const QString& text,QWidget* parent,bool accent=false) {
    auto* result=new ElaPushButton(text,parent);
    result->setIsAccent(accent);result->setAutoDefault(false);
    result->setMinimumHeight(36);result->setMinimumWidth(84);
    if(accent)result->setProperty("aeroRole",QStringLiteral("primary"));
    return result;
}
inline void setup(ElaDialog* dialog,QSize preferred) {
    dialog->setProperty("elaDialog",true);dialog->setProperty("aeroDialog",true);
    const QIcon icon(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("app.ico")));
    if(!icon.isNull())dialog->setWindowIcon(icon);
    // Keep the original civil-time editor and its tested UTC/DST conversion;
    // only these two Qt controls need a local surface to match Ela inputs.
    for(auto* date:dialog->findChildren<QDateTimeEdit*>()) {
        date->setMinimumHeight(36);
        date->setStyleSheet(QStringLiteral(
            "QDateTimeEdit {background:white;color:#202124;border:1px solid #DADDE2;"
            "border-radius:5px;padding:4px 8px;font-family:'Microsoft YaHei UI';font-size:14px;}"
            "QDateTimeEdit:focus {border-color:#0078D4;}"
            "QDateTimeEdit:disabled {background:#F3F4F5;color:#89929D;}"
            "QDateTimeEdit::drop-down {width:24px;border:0;}"));
    }
    QSize available=preferred;
    if(auto* screen=dialog->screen())available=screen->availableGeometry().size()-QSize(48,48);
    dialog->setMinimumSize(std::min(480,available.width()),std::min(360,available.height()));
    dialog->resize(preferred.boundedTo(available));
}
} // namespace aero_ela
