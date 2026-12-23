#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include "Dashboard.hpp"
#include "TranslatorWindow.hpp"
#include <QButtonGroup>
#include <QClipboard>
#include <QFileDialog>
#include <QSignalBlocker>
#include <QShowEvent>

namespace studio::translation {
using namespace art;
namespace {
void separator(QBoxLayout* row,bool vertical=true){
    auto* rule=new QWidget;rule->setObjectName(vertical?"divider":"hairline");
    if(vertical){rule->setFixedSize(1,17);row->addWidget(rule,0,Qt::AlignVCenter);}
    else {rule->setFixedHeight(1);row->addWidget(rule);}
}
void toggle(QPushButton* b,bool checked){
    QSignalBlocker g(b);b->setChecked(checked);
}
}
Window::Window(QWidget* parent,Session* session,bool chinese,bool ai,std::function<void(bool,bool)> changed):
    QDialog(parent,Qt::Dialog|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint),
    prefs_(session?session:new Session({},this)),anchor_(parent),changed_(std::move(changed)),
    job_(this),scan_(this){
    setObjectName("workspaceTranslate");setWindowTitle(QStringLiteral("AeroNest · 翻译"));
    setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_QuitOnClose,false);setFont(type(13));setMinimumSize(604,338);
    setStyleSheet(art::sheet());
    if(!session){
        prefs_->ai=ai;
        if(!chinese){prefs_->source="zh-CN";prefs_->target="en";}
    }
    auto* outer=art::layout<QVBoxLayout>(this,0);outer->setContentsMargins(14,8,14,9);
    toolbar(outer);
    stack_=new QStackedWidget;
    stack_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    outer->addWidget(stack_,1);
    buildEditor();buildSettings();buildHistory();footer(outer);
    ready_=true;
    mode(prefs_->ai,false);
    updatePage(0);resize(854,432);
    if(anchor_)anchor_->installEventFilter(this);
    shortcut(QKeySequence("Ctrl+Return"),[this]{if(inEditor())perform();else finishPreferences();});
    shortcut(QKeySequence("Ctrl+Enter"),[this]{if(inEditor())perform();else finishPreferences();});
    shortcut(QKeySequence("Ctrl+Shift+S"),[this]{if(inEditor())swap();});
    shortcut(QKeySequence("Ctrl+H"),[this]{if(history_->isEnabled())history_->click();});
    shortcut(QKeySequence("Ctrl+L"),[this]{if(inEditor()&&!working_){input_->setFocus();input_->selectAll();}});
    shortcut(QKeySequence("Ctrl+Shift+C"),[this]{if(inEditor()&&copy_->isEnabled())copyOutput();});
    shortcut(QKeySequence("Ctrl+Shift+V"),[this]{if(inEditor()&&!working_)request(Action::Paste);});
    connect(this,&QDialog::finished,this,[this]{
        ++captureId_;job_.cancel();scan_.cancel();stopVoice();
        if(prefs_->canSave())prefs_->save();
    });
    speech_.setInterval(250);
    connect(&speech_,&QTimer::timeout,this,[this]{if(!voice_.playing())stopVoice();});
    adapt();refreshForm();
}
Window::~Window(){
    if(anchor_)anchor_->removeEventFilter(this);
    job_.cancel();scan_.cancel();voice_.stop();
}
void Window::shortcut(const QKeySequence& key,std::function<void()> run){
    auto* binding=new QShortcut(key,this);binding->setAutoRepeat(false);
    connect(binding,&QShortcut::activated,this,std::move(run));
}
void Window::toolbar(QVBoxLayout* outer){
    bar_=new QWidget;bar_->setObjectName("titlebar");bar_->setFixedHeight(54);
    auto* row=art::layout(bar_,4);row->setContentsMargins(4,0,0,6);outer->addWidget(bar_);
    badge_=caption({});badge_->setPixmap(icon("translate",23,QColor("#b5b2ff")).pixmap(23,23));
    title_=caption(QStringLiteral("翻译"),16,"#edf1ff",QFont::DemiBold);
    row->addWidget(badge_);row->addSpacing(2);row->addWidget(title_);row->addSpacing(12);
    chooser_=new QWidget;chooser_->setObjectName("chooser");chooser_->setFixedHeight(34);
    auto* modes=art::layout(chooser_,1,3,3);
    machine_=button("machine",QStringLiteral("机器翻译"));ai_=button("ai",QStringLiteral("AI 翻译"));
    for(auto* control:{machine_,ai_}){
        control->setCheckable(true);control->setFixedHeight(28);modes->addWidget(control);
        connect(control,&QPushButton::clicked,this,[this,control]{mode(control==ai_);});
    }
    row->addWidget(chooser_);row->addSpacing(3);
    machineService_=new Select("machineService");provider_=new Select("provider");
    auto fill=[this,row](Select* menu,const QList<Engine>& engines,Engine choice){
        for(const auto e:engines)menu->addItem(name(e),int(e));
        menu->setCurrentIndex(qMax(0,menu->findData(int(choice))));
        row->addWidget(menu);
        connect(menu,&QComboBox::currentIndexChanged,this,[this,menu]{
            if(!block_&&ready_)switchEngine(Engine(menu->currentData().toInt()));
        });
    };
    fill(machineService_,{Engine::Machine,Engine::MyMemory,Engine::DeepL,Engine::Libre},prefs_->machine);
    fill(provider_,{Engine::LmStudio,Engine::Ollama,Engine::DeepSeek,Engine::OpenAI,Engine::OpenRouter,
                    Engine::Anthropic,Engine::Gemini,Engine::Compatible,
                    Engine::ClaudeCli,Engine::CodexCli,Engine::GeminiCli},prefs_->agent);
    settings_=button("options",{},"options",QStringLiteral("翻译设置和快捷键"),18);
    history_=button("recent",{},"recent",QStringLiteral("最近翻译  Ctrl+H"),18);
    dock_=button("dock",{},"dock",QStringLiteral("贴近灵动岛"),18);
    auto* minimize=button("min",{},"min",QStringLiteral("最小化"));
    auto* close=button("close",{},"close",QStringLiteral("关闭  Esc"),17);
    settings_->setCheckable(true);history_->setCheckable(true);dock_->setCheckable(true);
    row->addWidget(settings_);row->addStretch(1);row->addWidget(history_);row->addWidget(dock_);
    row->addSpacing(3);separator(row);row->addSpacing(3);row->addWidget(minimize);row->addWidget(close);
    toggle(dock_,prefs_->docked);
    connect(close,&QPushButton::clicked,this,&QDialog::reject);
    connect(minimize,&QPushButton::clicked,this,&QWidget::showMinimized);
    connect(dock_,&QPushButton::clicked,this,[this]{
        prefs_->docked=dock_->isChecked();prefs_->deferSave();relocate(true);
    });
    connect(settings_,&QPushButton::clicked,this,[this]{
        if(stack_->currentIndex()==1)finishPreferences();else updatePage(1);
    });
    connect(history_,&QPushButton::clicked,this,[this]{updatePage(stack_->currentIndex()==2?0:2);});
}
QWidget* Window::pane(bool left){
    auto* surface=new QWidget;surface->setObjectName(left?"sourcePane":"outputPane");
    surface->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    auto* col=art::layout<QVBoxLayout>(surface,0);col->setContentsMargins(14,9,14,10);
    auto* header=new QHBoxLayout;header->setSpacing(3);
    auto* lang=new Select(left?"sourceLanguage":"targetLanguage",true);
    if(left){lang->addItem(QStringLiteral("自动检测"),"auto");from_=lang;}else to_=lang;
    for(const auto& item:languages())lang->addItem(item.title,item.id);
    lang->setCurrentIndex(qMax(0,lang->findData(left?prefs_->source:prefs_->target)));
    connect(lang,&QComboBox::currentIndexChanged,this,[this,left]{if(ready_&&!block_)changeLanguages(left);});
    header->addWidget(lang);
    if(left){
        detected_=caption({},12,"#d0d9f3");detected_->setObjectName("detected");
        detected_->setMinimumWidth(0);detected_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        header->addWidget(detected_,1);
        clear_=button("clear",{},"clear",QStringLiteral("清空原文与译文"),15);
        header->addWidget(clear_);header->addSpacing(2);
        connect(clear_,&QPushButton::clicked,this,[this]{clearContents();});
    }else{
        header->addStretch();
        autoCopy_=new Knob("autoCopy",QStringLiteral("自动复制"));autoCopy_->setChecked(prefs_->autoCopy);
        header->addWidget(autoCopy_);
        connect(autoCopy_,&QPushButton::clicked,this,[this]{prefs_->autoCopy=autoCopy_->isChecked();prefs_->deferSave();});
    }
    col->addLayout(header);col->addSpacing(7);separator(col,false);col->addSpacing(11);
    auto* edit=new Editor(left?"input":"output",!left);col->addWidget(edit,1);col->addSpacing(8);
    auto* tools=new QHBoxLayout;tools->setSpacing(5);
    if(left){
        input_=edit;edit->setAccessibleName(QStringLiteral("原文"));
        edit->setToolTip(QStringLiteral("Enter 翻译 · Shift+Enter 换行 · Ctrl+Enter 翻译"));
        edit->submit=[this]{if(!working_&&inEditor())perform();};
        edit->pasteImage=[this](QImage pic){ocr(std::move(pic),false);};
        paste_=button("paste",QStringLiteral("粘贴并翻译"),"clip",QStringLiteral("读取剪贴板并翻译  Ctrl+Shift+V"));
        snip_=button("shot",QStringLiteral("截图"),"snip",QStringLiteral("框选文字，使用本机 OCR 并翻译"));
        tools->addWidget(paste_);tools->addWidget(snip_);tools->addStretch();
        count_=caption("0",12,"#c1cfe8");count_->setObjectName("count");tools->addWidget(count_);tools->addSpacing(3);
        connect(input_,&QPlainTextEdit::textChanged,this,[this]{if(ready_&&!block_)invalidate();});
        connect(snip_,&QPushButton::clicked,this,[this]{takeShot();});
        connect(paste_,&QPushButton::clicked,this,[this]{request(Action::Paste);});
    }else{
        output_=edit;edit->setAccessibleName(QStringLiteral("译文"));edit->copyAll=[this]{copyOutput();};
        play_=button("speak",QStringLiteral("朗读"),"listen",QStringLiteral("用本机语音朗读译文"));
        copy_=button("copy",QStringLiteral("复制译文"),"copy",QStringLiteral("复制译文  Ctrl+Shift+C"));
        connect(copy_,&QPushButton::clicked,this,[this]{copyOutput();});
        connect(play_,&QPushButton::clicked,this,[this]{toggleVoice();});
        tools->addWidget(play_);tools->addStretch();tools->addWidget(copy_);
    }
    col->addLayout(tools);
    return surface;
}
void Window::buildEditor(){
    editPage_=new QWidget;stack_->addWidget(editPage_);
    auto* row=art::layout(editPage_,12);
    row->addWidget(pane(true),1);row->addWidget(pane(false),1);
    swap_=button("swap",{},"swap",QStringLiteral("交换原文、译文及语种  Ctrl+Shift+S"),19);
    swap_->setFixedSize(42,42);swap_->setParent(editPage_);
    swap_->setIcon(icon("swap",19,QColor("#d2d6ff")));swap_->raise();
    editPage_->installEventFilter(this);
    connect(swap_,&QPushButton::clicked,this,[this]{swap();});
}
void Window::footer(QVBoxLayout* parent){
    auto* foot=new QWidget;foot->setFixedHeight(55);parent->addWidget(foot);
    auto* row=art::layout(foot,7);row->setContentsMargins(5,9,3,0);
    back_=button("back",{},"back",QStringLiteral("返回翻译"));
    auto* chip=caption({});label_=chip;chip->setObjectName("channel");chip->setFixedWidth(20);
    chip->setAlignment(Qt::AlignCenter);
    status_=caption("",12,"#c9d5ed");status_->setObjectName("status");
    status_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);status_->setMinimumWidth(0);
    keyHint_=caption(QStringLiteral("Enter 翻译 · Shift+Enter 换行"),12,"#c3cfe8");
    primary_=button("primary",QStringLiteral("翻译"),"go",QStringLiteral("翻译  Ctrl+Enter"),17);
    primary_->setFixedSize(110,38);primary_->setLayoutDirection(Qt::RightToLeft);
    primary_->setIcon(icon("go",17,Qt::white));
    retry_=button("retry",QStringLiteral("重试"));
    other_=button("tryOther",QStringLiteral("切换服务"));
    done_=button("done",QStringLiteral("完成"));done_->setFixedSize(92,37);
    row->addWidget(back_);row->addWidget(chip);row->addWidget(status_,1);
    row->addWidget(retry_);row->addWidget(other_);row->addWidget(keyHint_);row->addSpacing(4);
    row->addWidget(primary_);row->addWidget(done_);
    connect(primary_,&QPushButton::clicked,this,[this]{if(working_)cancel();else perform();});
    connect(back_,&QPushButton::clicked,this,[this]{updatePage(0);});
    connect(done_,&QPushButton::clicked,this,[this]{finishPreferences();});
    connect(retry_,&QPushButton::clicked,this,[this]{perform();});
    connect(other_,&QPushButton::clicked,this,[this]{
        if(current_==Engine::Machine){
            machineService_->setCurrentIndex(machineService_->findData(int(Engine::MyMemory)));
        }else{
            machineService_->setCurrentIndex(0);mode(false);
        }
    });
}
void Window::buildSettings(){
    servicePage_=new QWidget;servicePage_->setObjectName("servicePage");stack_->addWidget(servicePage_);
    auto* wrapper=art::layout<QVBoxLayout>(servicePage_,0,13,12);
    auto* scroll=new QScrollArea;scroll->setFrameStyle(QFrame::NoFrame);scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);wrapper->addWidget(scroll);
    interior_=new QWidget;scroll->setWidget(interior_);
    auto* form=art::layout<QVBoxLayout>(interior_,8,8,4);
    auto* heading=caption(QStringLiteral("翻译设置"),16,"#eef1ff",QFont::DemiBold);form->addWidget(heading);
    notice_=caption({});notice_->setWordWrap(true);form->addWidget(notice_);
    auto line=[form](QWidget*& item,const QString& title){
        item=new QWidget;auto* row=art::layout(item,6);auto* l=caption(title,13,"#c6cfe3");
        l->setFixedWidth(86);row->addWidget(l);form->addWidget(item);return row;
    };
    auto field=[](const char* id){auto* e=new QLineEdit;e->setObjectName(id);e->setFixedHeight(32);
        e->setMaxLength(512);e->setFont(type(13));e->setMinimumWidth(48);return e;};
    auto* url=line(addressRow_,QStringLiteral("服务地址"));
    base_=field("url");url->addWidget(base_,1);
    reset_=button("defaults",QStringLiteral("恢复默认"),"refresh");url->addWidget(reset_);
    auto* model=line(modelRow_,QStringLiteral("模型"));
    model_=field("model");model_->setMaxLength(160);model->addWidget(model_,1);
    choices_=button("models",QStringLiteral("可用模型"),"down");model->addWidget(choices_);
    check_=button("detectModels",{},"refresh",QStringLiteral("查询本地服务的模型列表"));model->addWidget(check_);
    auto* secret=line(keyRow_,QStringLiteral("API Key"));
    apiKey_=field("apiKey");apiKey_->setMaxLength(1024);apiKey_->setEchoMode(QLineEdit::Password);
    apiKey_->setInputMethodHints(Qt::ImhHiddenText|Qt::ImhNoPredictiveText|Qt::ImhSensitiveData);
    secret->addWidget(apiKey_,1);keep_=button("remember",QStringLiteral("加密保存"));
    forget_=button("forget",QStringLiteral("移除"),"delete");secret->addWidget(keep_);secret->addWidget(forget_);
    keyTip_=caption({});keyTip_->setWordWrap(true);form->addWidget(keyTip_);
    auto* cmd=line(programRow_,QStringLiteral("程序路径"));program_=field("program");
    program_->setReadOnly(true);cmd->addWidget(program_,1);
    browse_=button("chooseCli",QStringLiteral("选择程序…"));cmd->addWidget(browse_);
    fallback_=new Knob("backup",QStringLiteral("Google 失败时，允许将原文发给 MyMemory 重试"));
    fallback_->setChecked(prefs_->backup);form->addWidget(fallback_);
    form->addSpacing(3);separator(form,false);
    global_=new Knob("hotkeys",QStringLiteral("启用全局快捷键"));global_->setChecked(prefs_->hotkeys);
    form->addWidget(global_);
    shortcutRow_=new QWidget;auto* keys=art::layout(shortcutRow_,10);
    QStringList captions{QStringLiteral("打开翻译"),QStringLiteral("划词翻译"),QStringLiteral("截图翻译")};
    for(int i=0;i<3;++i){
        auto* key=new QWidget;auto* column=art::layout<QVBoxLayout>(key,4);
        fields_[i]=new QKeySequenceEdit;fields_[i]->setObjectName("shortcut"+QString::number(i));
        fields_[i]->setMaximumSequenceLength(1);fields_[i]->setMinimumWidth(75);
        fields_[i]->setKeySequence(QKeySequence::fromString(prefs_->shortcuts[i],QKeySequence::PortableText));
        fields_[i]->setFixedHeight(32);fields_[i]->setFont(type(13));
        fields_[i]->setAccessibleName(captions[i]);column->addWidget(caption(captions[i]));column->addWidget(fields_[i]);
        keys->addWidget(key,1);
    }
    shortcutRow_->setEnabled(prefs_->hotkeys);
    form->addWidget(shortcutRow_);
    tip_=caption(QStringLiteral("按下划词或截图快捷键后，将选中的文字发送至当前翻译服务。"),12,"#c8d5ed");
    tip_->setWordWrap(true);form->addWidget(tip_);form->addStretch();
    connect(global_,&QPushButton::toggled,shortcutRow_,&QWidget::setEnabled);
    connect(fallback_,&QPushButton::toggled,this,[this](bool active){prefs_->backup=active;prefs_->deferSave();});
    connect(reset_,&QPushButton::clicked,this,[this]{
        base_->clear();model_->clear();apiKey_->clear();editService();feedback(QStringLiteral("已恢复默认服务地址和模型。"));
    });
    connect(keep_,&QPushButton::clicked,this,[this]{saveKey(false);});
    connect(forget_,&QPushButton::clicked,this,[this]{saveKey(true);});
    connect(check_,&QPushButton::clicked,this,[this]{findModels();});
    connect(choices_,&QPushButton::clicked,this,[this]{if(available_.isEmpty())findModels();else showModels();});
    connect(base_,&QLineEdit::textChanged,this,[this]{if(!block_){
        const auto previous=prefs_->base(current_);
        if(previous!=safeBase(current_,base_->text())){
            available_.clear();scan_.cancel();check_->setEnabled(true);apiKey_->clear();
        }
        editService();
    }});
    connect(model_,&QLineEdit::textChanged,this,[this]{if(!block_)editService();});
    connect(apiKey_,&QLineEdit::textChanged,this,[this]{if(!block_)invalidate();});
    connect(browse_,&QPushButton::clicked,this,[this]{
        const auto path=QFileDialog::getOpenFileName(this,QStringLiteral("选择已安装的 %1").arg(name(current_)),
              QCoreApplication::applicationDirPath(),QStringLiteral("本地客户端 (*.exe *.cmd)"),nullptr,
              QFileDialog::DontUseNativeDialog|QFileDialog::DontResolveSymlinks);
        if(path.isEmpty())return;
        if(!validProgram(current_,path)){feedback(QStringLiteral("请选择匹配客户端的程序或标准 npm 入口。"),true);return;}
        program_->setText(path);editService();
    });
}
void Window::buildHistory(){
    historyPage_=new QWidget;historyPage_->setObjectName("historyPage");stack_->addWidget(historyPage_);
    auto* col=art::layout<QVBoxLayout>(historyPage_,7,17,13);
    auto* top=new QHBoxLayout;col->addLayout(top);
    top->addWidget(caption(QStringLiteral("最近翻译"),16,"#f5f6ff",QFont::DemiBold));top->addStretch();
    removeAll_=button("eraseAll",QStringLiteral("全部清空"),"delete");top->addWidget(removeAll_);
    connect(removeAll_,&QPushButton::clicked,this,[this]{prefs_->history.clear();refreshHistory();});
    auto* scroll=new QScrollArea;scroll->setFrameStyle(QFrame::NoFrame);scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setObjectName("historyScroll");
    sheet_=new QWidget;past_=art::layout<QVBoxLayout>(sheet_,5);
    scroll->setWidget(sheet_);col->addWidget(scroll,1);
}
void Window::refreshHistory(){
    while(auto* item=past_->takeAt(0)){
        if(auto* w=item->widget()){w->hide();w->deleteLater();}delete item;
    }
    // Keep every row usable even on the first frame. A freshly populated
    // resizable scroll area can otherwise divide the viewport by 30.
    constexpr int rowHeight=58;
    const int n=int(prefs_->history.size());
    sheet_->setMinimumHeight(n*rowHeight+qMax(0,n-1)*past_->spacing());
    removeAll_->setEnabled(n>0);
    if(prefs_->history.isEmpty()){
        auto* empty=caption(QStringLiteral("本次还没有翻译记录"),14,"#d2def2");
        empty->setAlignment(Qt::AlignCenter);past_->addWidget(empty,1);return;
    }
    for(int i=0;i<prefs_->history.size();++i){
        const auto entry=prefs_->history.at(i);
        auto* row=new QWidget;auto* h=art::layout(row,5);row->setFixedHeight(rowHeight);
        auto* use=button("useRecord"+QString::number(i),"");use->setMinimumWidth(120);use->setMaximumWidth(QWIDGETSIZE_MAX);
        use->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);use->setFixedHeight(rowHeight);
        use->setAccessibleName(QStringLiteral("恢复此条翻译"));
        auto* lines=art::layout<QVBoxLayout>(use,1,10,6);
        for(const bool original:{true,false}){
            auto* value=caption({},original?14:12,original?"#ebedff":"#d1d9ec");
            const QString msg=(original?entry.original:entry.translated).simplified();
            value->setText(value->fontMetrics().elidedText(msg,Qt::ElideRight,qMax(120,width()-295)));
            value->setAttribute(Qt::WA_TransparentForMouseEvents);value->setMinimumWidth(0);
            value->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);lines->addWidget(value);
        }
        auto* lang=caption(languageName(entry.target),12,"#aeaef6");lang->setFixedWidth(70);
        auto* del=button("remove",{},"close",QStringLiteral("移除记录"));
        h->addWidget(use,1);h->addWidget(lang);h->addWidget(del);
        past_->addWidget(row);row->show();
        connect(del,&QPushButton::clicked,this,[this,i]{if(i<prefs_->history.size())prefs_->history.removeAt(i);refreshHistory();});
        connect(use,&QPushButton::clicked,this,[this,entry]{
            block_=true;
            from_->setCurrentIndex(qMax(0,from_->findData(entry.source)));
            to_->setCurrentIndex(qMax(0,to_->findData(entry.target)));
            input_->setPlainText(entry.original);setOutput(entry.translated);lastDetected_=entry.detected;
            block_=false;markChanged();updatePage(0);
            feedback(QStringLiteral("已恢复记录 · %1").arg(name(entry.engine)));
        });
    }
    past_->addStretch();
    past_->activate();
}
void Window::updatePage(int index){
    if(!ready_||working_)return;
    const bool editor=index==0;
    stack_->setCurrentIndex(index);toggle(settings_,index==1);toggle(history_,index==2);
    primary_->setVisible(editor);back_->setVisible(!editor);done_->setVisible(!editor);
    if(index==1){
        refreshConfig();
        if(!prefs_->shortcutError.isEmpty())feedback(prefs_->shortcutError,true);
        else if(!prefs_->storageError.isEmpty())feedback(prefs_->storageError,true);
        else feedback(prefs_->canSave()?QStringLiteral("偏好随配置保存，原文与译文不写入磁盘。"):QStringLiteral("本次临时生效"));
    }else if(index==2){
        refreshHistory();feedback(QStringLiteral("只保留本次最近 30 条，退出后清空。"));
    }else{
        feedback({});input_->setFocus();
    }
    adapt();refreshForm();
}
void Window::adapt(){
    if(!ready_)return;
    const bool compact=width()<730;
    const bool tiny=width()<655;
    title_->setVisible(!compact);badge_->setVisible(!tiny);
    keyHint_->setVisible(!compact&&inEditor()&&!working_&&!error_);
    paste_->setText(compact?QStringLiteral("粘贴翻译"):QStringLiteral("粘贴并翻译"));
    snip_->setText(tiny?QString{}:QStringLiteral("截图"));
    snip_->setFixedWidth(tiny?32:64);
    machineService_->setFixedWidth(compact?128:148);provider_->setFixedWidth(compact?132:154);
    from_->setFixedWidth(compact?100:120);to_->setFixedWidth(compact?101:120);
    count_->setVisible(!tiny||error_);count_->setMinimumWidth(0);
    swap_->move((editPage_->width()-swap_->width())/2,editPage_->height()/2-swap_->height()/2);
    paintStatus();
}
bool Window::eventFilter(QObject* w,QEvent* ev){
    if(editPage_&&w==editPage_&&ev->type()==QEvent::Resize&&swap_){
        swap_->move((editPage_->width()-swap_->width())/2,(editPage_->height()-swap_->height())/2);
    }
    if(w==anchor_&&prefs_->docked&&(ev->type()==QEvent::Move||ev->type()==QEvent::Resize)&&isVisible()){
        QTimer::singleShot(0,this,[this]{if(isVisible()&&prefs_->docked)relocate();});
    }
    return QDialog::eventFilter(w,ev);
}
void Window::relocate(bool reset){
    auto* screen=anchor_&&anchor_->screen()?anchor_->screen():this->screen();
    if(!screen)return;
    const auto available=screen->availableGeometry().adjusted(8,8,-8,-8);
    const auto center=available.center();
    const auto anchor=anchor_&&anchor_->isVisible()?anchor_->frameGeometry():QRect(center.x(),available.top(),1,25);
    const bool attached=prefs_->docked;
    if(reset||!placed_)resize((attached?QSize(746,356):QSize(854,432)).boundedTo(available.size()));
    int x=(attached?anchor.center().x():center.x())-width()/2;
    int y=attached?anchor.bottom()+9:center.y()-height()/2;
    if(!attached&&anchor.bottom()>=y&&anchor.bottom()+height()+12<=available.bottom())y=anchor.bottom()+10;
    x=qBound(available.left(),x,qMax(available.left(),available.right()-width()+1));
    y=qBound(available.top(),y,qMax(available.top(),available.bottom()-height()+1));
    move(x,y);placed_=true;toggle(dock_,attached);
    dock_->setIcon(icon(attached?"float":"dock",18));
    dock_->setToolTip(attached?QStringLiteral("切换为独立浮窗"):QStringLiteral("贴近灵动岛"));
}
void Window::paintEvent(QPaintEvent*){
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    p.setCompositionMode(QPainter::CompositionMode_Source);p.fillRect(rect(),Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);p.setPen(Qt::NoPen);
    glass::film(p,outline(),glass::Finish::Translator,frost_.solid());
}
bool Window::nativeEvent(const QByteArray& type,void* message,qintptr* result){
    frost_.nativeMessage(message);
    return QDialog::nativeEvent(type,message,result);
}
void Window::showEvent(QShowEvent* e){
    QDialog::showEvent(e);
    if(QApplication::platformName()=="windows"){
        constexpr DWORD none=0xfffffffe; // DWMWA_COLOR_NONE on Windows 11.
        DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()),34,&none,sizeof(none));
    }
    if(!placed_||prefs_->docked)relocate();
    if(inEditor())input_->setFocus();
}
void Window::resizeEvent(QResizeEvent* e){QDialog::resizeEvent(e);adapt();}
void Window::mousePressEvent(QMouseEvent* e){
    if(e->button()==Qt::LeftButton&&windowHandle()){
        Qt::Edges sides;
        if(e->pos().x()<9)sides|=Qt::LeftEdge;
        if(e->pos().x()>width()-10)sides|=Qt::RightEdge;
        if(e->pos().y()<7)sides|=Qt::TopEdge;
        if(e->pos().y()>height()-9)sides|=Qt::BottomEdge;
        if(sides&&windowHandle()->startSystemResize(sides)){e->accept();return;}
        if(e->pos().y()<62){
            if(prefs_->docked){prefs_->docked=false;toggle(dock_,false);prefs_->deferSave();}
            if(windowHandle()->startSystemMove()){e->accept();return;}
        }
    }
    QDialog::mousePressEvent(e);
}
void Window::keyPressEvent(QKeyEvent* e){
    if(e->key()==Qt::Key_Escape){
        if(working_)cancel();else if(!inEditor())updatePage(0);else reject();
        return;
    }
    if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter){e->accept();return;}
    QDialog::keyPressEvent(e);
}
void invoke(QDialog* dialog,Action action,QString text){
    if(auto* w=dynamic_cast<Window*>(dialog))w->request(action,std::move(text));
}
} // namespace studio::translation

namespace studio::board {
QDialog* translator(QWidget* owner,bool chinese,bool ai,std::function<void(bool,bool)> changed,translation::Session* prefs){
    return new translation::Window(owner,prefs,chinese,ai,std::move(changed));
}
} // namespace studio::board
