#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "MemoPresentation.hpp"
#include <QWidget>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVariantAnimation>
#include <QTimer>
#include <QMap>
namespace memo {
struct DesktopHooks {std::function<bool(HWND)> place;};
class MemoCardWindow final:public QWidget {
public:
 MemoCardWindow(Card,DesktopHooks,QWidget* parent=nullptr);
 bool prepare(QString*);bool present(QString*);HWND hwnd()const;
 bool readyForGeometry()const;Pose pose()const{return pose_;}bool restorePose(Pose);bool setCollapsed(bool);
 void setTitle(QString);void setRows(QVector<RowView>);void setStyle(Style);bool locate(Id);
 void setPinned(bool);bool isPinned()const{return card_.pinned;}
 void setPinHandler(std::function<void(bool,Done)> f){pinHandler_=std::move(f);syncHeader();}
 void setGeometryHandler(std::function<void(Pose)> f){geometry_=std::move(f);}
 void setTaskHandler(std::function<void(Id)> f){task_=std::move(f);}
 void setDoneHandler(std::function<void(Id,bool)> f){done_=std::move(f);}
 void setNewTaskHandler(std::function<void()> f){newTask_=std::move(f);}
 void setMenuHandler(std::function<void(QPoint)>f){menu_=std::move(f);}void setCloseHandler(std::function<void()>f){close_=std::move(f);}
protected:
 void paintEvent(QPaintEvent*)override;void mousePressEvent(QMouseEvent*)override;
 void resizeEvent(QResizeEvent*)override;
 void mouseMoveEvent(QMouseEvent*)override;void mouseReleaseEvent(QMouseEvent*)override;
 bool event(QEvent*)override;bool nativeEvent(const QByteArray&,void*,qintptr*)override;
 void contextMenuEvent(QContextMenuEvent*)override;void closeEvent(QCloseEvent*)override;
private:
 Card card_;DesktopHooks hooks_;Pose pose_,confirmed_;QRect confirmedRect_,pressRect_;QPoint pressGlobal_;
 QLabel*title_=nullptr;QLabel*badge_=nullptr;QPushButton*fold_=nullptr;QPushButton*pin_=nullptr;QWidget*body_=nullptr;QScrollArea*scroll_=nullptr;QRect animationWork_;
 Summary summary_;QPushButton* completed_=nullptr;QWidget* footer_=nullptr;
 QMap<Id,QWidget*> rows_;QVariantAnimation animation_;QTimer scrollCommit_;
 bool invalidParent_=false,prepared_=false,pressed_=false,animating_=false,guard_=false,pinPending_=false;Qt::Edges edges_;
 quint64 pinRequest_=0,pinStateRevision_=0;
 bool targetCollapsed_=false,completedChoice_=false,completedExpanded_=false,drawnCompleted_=false,rowsBuilt_=false;Id pendingLocate_,highlightId_;quint64 highlightToken_=0;QVector<RowView> rowData_;
 std::function<void(Pose)>geometry_;std::function<void(Id)>task_;std::function<void(Id,bool)>done_;std::function<void()>newTask_;
 std::function<void(bool,Done)>pinHandler_;
 std::function<void(QPoint)>menu_;std::function<void()>close_;
 bool compactView() const;
 void syncSummary();
 enum class GeometryChange { Gesture, Fold };
 Qt::Edges edgeAt(QPoint)const;void commitGeometry(GeometryChange);void cancelGesture();void performLocate();void updatePalette();void updateRowAppearance();void syncHeader();void requestPinned(bool);
};
}
