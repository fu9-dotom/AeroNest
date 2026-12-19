#pragma once
#include "MemoTypes.hpp"
#include "ElaDialogHost.hpp"
#include <QSlider>
#include <QPushButton>
#include <QLabel>
#include <vector>
namespace memo {
class MemoAppearanceDialog final:public aero_ela::Dialog {
public:
 MemoAppearanceDialog(Id,Style,std::function<void(Style)>,std::function<void(Style,bool,Done)>,QWidget*parent=nullptr);
 void resolveClose(std::function<void(bool)>);void reject()override;
private:
 Style style_,committed_;std::function<void(Style)>preview_;std::function<void(Style,bool,Done)>apply_;
 QSlider*transparency_=nullptr,*font_=nullptr;QPushButton*save_=nullptr,*saveAll_=nullptr,*color_=nullptr;
 QLabel*error_=nullptr,*percent_=nullptr,*fontValue_=nullptr;bool pending_=false;
 std::vector<QWidget*>controls_;std::vector<std::function<void(bool)>>waiters_;
 void preview();void syncControls();void applyStyle(bool all);
};
}
