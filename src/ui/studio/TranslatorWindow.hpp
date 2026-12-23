#pragma once
#include "Frost.hpp"
#include "TranslatorDesign.hpp"
#include "TranslatorKit.hpp"
#include <array>

namespace studio::translation {
class Window final: public QDialog {
public:
    Window(QWidget*,Session*,bool toChinese,bool ai,std::function<void(bool,bool)>);
    ~Window()override;
    void request(Action,QString={});
protected:
    void paintEvent(QPaintEvent*)override;
    void showEvent(QShowEvent*)override;
    bool nativeEvent(const QByteArray&,void*,qintptr*) override;
    void mousePressEvent(QMouseEvent*)override;
    void resizeEvent(QResizeEvent*)override;
    void keyPressEvent(QKeyEvent*)override;
    bool eventFilter(QObject*,QEvent*)override;
private:
    Session* prefs_;
    QPointer<QWidget> anchor_;
    std::function<void(bool,bool)> changed_;
    TranslationJob job_,scan_;
    Voice voice_;
    QTimer speech_;
    QStackedWidget* stack_{};
    QWidget *bar_{},*editPage_{},*historyPage_{},*servicePage_{},*chooser_{},*keyRow_{},*modelRow_{},*addressRow_{},
            *programRow_{},*shortcutRow_{},*sheet_{},*interior_{};
    QPushButton *machine_{},*ai_{},*history_{},*settings_{},*dock_{},*primary_{},*swap_{},*paste_{},*snip_{},
                *clear_{},*play_{},*copy_{},*retry_{},*other_{},*done_{},*keep_{},*browse_{},*forget_{},
                *check_{},*choices_{},*reset_{},*removeAll_{},*back_{};
    QLabel *label_{},*count_{},*detected_{},*status_{},*badge_{},*keyTip_{},*title_{},*tip_{},*notice_{},*keyHint_{};
    art::Knob *autoCopy_{},*fallback_{},*global_{};
    art::Select *from_{},*to_{},*machineService_{},*provider_{};
    art::Editor *input_{},*output_{};
    QLineEdit *base_{},*model_{},*apiKey_{},*program_{};
    std::array<QKeySequenceEdit*,3> fields_{};
    QVBoxLayout* past_{};
    QStringList available_;
    QString lastDetected_,statusText_;
    bool ready_=false,block_=false,working_=false,ocrPending_=false,
         placed_=false,usingBackup_=false,error_=false,streaming_=false;
    int captureId_=0;
    Engine current_=Engine::Machine;
    void toolbar(QVBoxLayout*),footer(QVBoxLayout*),buildEditor(),buildSettings(),buildHistory();
    QWidget* pane(bool);
    void relocate(bool reset=false),adapt(),refreshHistory(),updatePage(int);
    void mode(bool,bool showConfig=true),switchEngine(Engine,bool showConfig=true),finishPreferences();
    void refreshConfig(),findModels(),editService(),saveKey(bool remove),showModels();
    void toggleShortcuts(),changeLanguages(bool left),swap(),markChanged(),invalidate(),refreshForm();
    void setOutput(const QString&),copyOutput(),toggleVoice(),stopVoice(),clearContents();
    void feedback(const QString&,bool error=false),paintStatus(),updateDetected();
    void shortcut(const QKeySequence&,std::function<void()>);
    void perform(bool fallback=false),cancel(),complete(Input,QString,QString);
    void insert(QString,bool),takeShot(),ocr(QImage,bool);
    Input input(Engine)const;
    bool inEditor()const{return stack_->currentIndex()==0;}
    glass::Shape outline() const { return {QRectF(rect()),21.}; }
    glass::Backdrop frost_{*this,[this] { return outline(); }};
};
} // namespace studio::translation
