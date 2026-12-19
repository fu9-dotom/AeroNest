#pragma once

#include <QAbstractSpinBox>
#include <QComboBox>
#include <QColor>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QSize>
#include <QVariant>
#include <algorithm>

// A local Qt Widgets visual layer; it owns no settings, timers or business state.
// Layout/state ideas follow Fluent; all styling below is authored for AeroNest.
namespace aero_dialog {
inline void role(QWidget* widget,const char* value) {widget->setProperty("aeroRole",QString::fromLatin1(value));}
inline QFont font(const QString& roleName={}) {
    QFont result(QStringLiteral("Microsoft YaHei UI"));
    result.setStyleHint(QFont::SansSerif);result.setPixelSize(14);
    result.setWeight(QFont::Normal);result.setHintingPreference(QFont::PreferFullHinting);
    if(roleName==u"heading"){result.setPixelSize(22);result.setWeight(QFont::DemiBold);}
    else if(roleName==u"section"||roleName==u"value")result.setWeight(QFont::DemiBold);
    else if(roleName==u"caption")result.setPixelSize(12);
    else if(roleName==u"primary")result.setWeight(QFont::Medium);
    return result;
}
inline void refreshFonts(QWidget* root) {
    root->setFont(font(root->property("aeroRole").toString()));
    for(auto* widget:root->findChildren<QWidget*>()) {
        widget->setFont(font(widget->property("aeroRole").toString()));
        if(qobject_cast<QComboBox*>(widget)||qobject_cast<QAbstractSpinBox*>(widget))widget->setMinimumHeight(36);
        if(qobject_cast<QLineEdit*>(widget)&&!qobject_cast<QAbstractSpinBox*>(widget->parentWidget())&&
           !qobject_cast<QComboBox*>(widget->parentWidget()))widget->setMinimumHeight(36);
        if(qobject_cast<QPushButton*>(widget))widget->setMinimumHeight(36);
    }
}
inline void setup(QDialog* dialog,QSize preferred=QSize(520,480)) {
    dialog->setProperty("aeroDialog",true);
    dialog->setWindowFlag(Qt::WindowContextHelpButtonHint,false);
    const QIcon icon(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("app.ico")));
    if(!icon.isNull())dialog->setWindowIcon(icon);
    auto palette=dialog->palette();
    palette.setColor(QPalette::Window,QColor("#F5F8FC"));palette.setColor(QPalette::Base,Qt::white);
    palette.setColor(QPalette::WindowText,QColor("#20354A"));palette.setColor(QPalette::Text,QColor("#20354A"));
    palette.setColor(QPalette::ButtonText,QColor("#20354A"));palette.setColor(QPalette::Highlight,QColor("#DCEBF7"));
    palette.setColor(QPalette::HighlightedText,QColor("#163F66"));dialog->setPalette(palette);
    dialog->setStyleSheet(QString::fromLatin1(R"qss(
QDialog[aeroDialog="true"] {background:#F5F8FC;}
QWidget {font-family:"Microsoft YaHei UI";font-size:14px;color:#20354A;}
QLabel {background:transparent;}
QWidget[aeroRole="heading"] {font-size:22px;font-weight:600;color:#193B5B;}
QWidget[aeroRole="section"],QWidget[aeroRole="value"] {font-size:14px;font-weight:600;}
QWidget[aeroRole="caption"] {font-size:12px;color:#5F7288;}
QLabel[aeroRole="error"] {color:#AB3E43;}
QFrame[aeroRole="surface"] {background:white;border:1px solid #DFE7F0;border-radius:12px;}
QFrame[aeroRole="divider"] {background:#E1E8F0;border:0;max-height:1px;}
QLineEdit,QComboBox,QAbstractSpinBox {background:white;border:1px solid #CFDAE6;border-radius:8px;padding:6px 10px;min-height:22px;selection-background-color:#DCEBF7;selection-color:#163F66;}
QLineEdit:hover,QComboBox:hover,QAbstractSpinBox:hover {border-color:#9BB7D0;}
QLineEdit:focus,QComboBox:focus,QAbstractSpinBox:focus {border-color:#3975A8;background:#FCFEFF;}
QLineEdit:disabled,QComboBox:disabled,QAbstractSpinBox:disabled {background:#EEF2F7;border-color:#E0E6ED;color:#92A0AF;}
QAbstractSpinBox QLineEdit,QComboBox QLineEdit {border:0;border-radius:0;padding:0;min-height:0;background:transparent;}
QComboBox::drop-down {width:26px;border:0;}
QComboBox QAbstractItemView {background:white;border:1px solid #CFDAE6;outline:0;selection-background-color:#E3EEF8;selection-color:#163F66;}
QPlainTextEdit,QTextEdit {background:white;border:1px solid #CFDAE6;border-radius:8px;padding:8px;selection-background-color:#DCEBF7;selection-color:#163F66;}
QPlainTextEdit:focus,QTextEdit:focus {border-color:#3975A8;}
QPushButton {background:white;border:1px solid #CFDAE6;border-radius:8px;padding:6px 14px;min-height:22px;min-width:60px;}
QPushButton:hover {background:#F0F6FC;border-color:#94B2CC;}
QPushButton:pressed {background:#E4EEF8;}
QPushButton:focus {border-color:#3975A8;}
QPushButton[aeroRole="primary"] {background:#3975A8;border-color:#3975A8;color:white;}
QPushButton[aeroRole="primary"]:hover {background:#2F6898;border-color:#2F6898;}
QPushButton[aeroRole="primary"]:pressed {background:#285A85;border-color:#285A85;}
QPushButton:disabled,QPushButton[aeroRole="primary"]:disabled {background:#E9EEF4;border-color:#E0E6ED;color:#96A4B2;}
QPushButton[aeroRole="swatch"] {min-width:0;padding:6px 8px;}
QPushButton[aeroRole="swatch"]:checked {border:2px solid #3975A8;}
QCheckBox {spacing:10px;min-height:28px;background:transparent;}
QCheckBox:disabled {color:#92A0AF;}
QScrollArea,QScrollArea>QWidget>QWidget {background:transparent;border:0;}
QSlider {min-height:28px;}
QSlider::groove:horizontal {height:4px;background:#DEE7F0;border-radius:2px;}
QSlider::sub-page:horizontal {background:#6396C0;border-radius:2px;}
QSlider::handle:horizontal {background:white;border:2px solid #3975A8;width:15px;height:15px;margin:-7px 0;border-radius:9px;}
QSlider::handle:horizontal:hover {background:#EAF4FE;}
QTreeWidget,QTableView {background:white;border:1px solid #DFE7F0;border-radius:10px;outline:0;selection-background-color:#E3EEF8;selection-color:#163F66;}
QTreeWidget::item {height:36px;padding:0 8px;border:0;}
QTreeWidget::item:hover {background:#F3F7FC;}
QTreeWidget::item:selected {background:#E3EEF8;color:#163F66;}
QHeaderView {background:transparent;}
QHeaderView::section {background:#F8FAFD;color:#5F7288;border:0;border-bottom:1px solid #E4EBF3;padding:8px;text-align:left;font-size:12px;}
QScrollBar:vertical {background:transparent;width:8px;margin:2px 0;}
QScrollBar::handle:vertical {background:#BCCBD9;min-height:24px;border-radius:4px;}
QScrollBar::handle:vertical:hover {background:#94ACBF;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;border:0;background:transparent;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
)qss"));
    refreshFonts(dialog);
    if(auto* screen=dialog->screen()){
        const auto available=screen->availableGeometry().size()-QSize(64,64);
        preferred.setWidth(std::min(preferred.width(),std::max(320,available.width())));
        preferred.setHeight(std::min(preferred.height(),std::max(280,available.height())));
    }
    dialog->setMinimumWidth(std::min(460,preferred.width()));
    dialog->setMinimumHeight(std::min(300,preferred.height()));
    dialog->resize(preferred);
}
}
