#include "TranslatorWindow.hpp"
#include <QClipboard>
#include <QFileInfo>
#include <QScopedValueRollback>
#include <QTextCursor>

namespace studio::translation {
using namespace art;
void Window::mode(bool ai,bool showConfig){
    if(working_||!ready_)return;
    machine_->setChecked(!ai);ai_->setChecked(ai);
    machineService_->setVisible(!ai);provider_->setVisible(ai);
    const auto choice=ai?provider_:machineService_;
    switchEngine(Engine(choice->currentData().toInt()),showConfig);
}
void Window::switchEngine(Engine choice,bool showConfig){
    if(working_)return;
    const bool change=current_!=choice;
    current_=choice;
    prefs_->ai=!traditional(choice);
    if(prefs_->ai)prefs_->agent=choice;else prefs_->machine=choice;
    if(change){
        scan_.cancel();available_.clear();check_->setEnabled(true);
        {QScopedValueRollback<bool> guard(block_,true);apiKey_->clear();}
        invalidate();
    }
    refreshConfig();if(change)markChanged();
    const auto conf=prefs_->options.value(current_);
    const bool needsSetup=(cloud(choice)&&!prefs_->hasKey(choice)&&apiKey_->text().isEmpty())||
        (cli(choice)&&!validProgram(choice,conf.program))||
        (choice==Engine::Compatible&&(conf.base.isEmpty()||conf.model.isEmpty()));
    if(showConfig){
        const bool keepSettings=stack_->currentIndex()==1&&!instant(choice);
        updatePage(needsSetup||keepSettings?1:0);
        if(needsSetup&&apiKey_->isVisible())apiKey_->setFocus();
        if(keepSettings&&local(choice))findModels();
    }else refreshForm();
}
void Window::refreshConfig(){
    QScopedValueRollback<bool> guard(block_,true);
    const auto e=current_;
    const auto conf=prefs_->options.value(e);
    addressRow_->setVisible(!instant(e)&&!cli(e));modelRow_->setVisible(!traditional(e));
    keyRow_->setVisible(credential(e));keyTip_->setVisible(credential(e));programRow_->setVisible(cli(e));
    fallback_->setVisible(e==Engine::Machine);
    base_->setText(conf.base);base_->setPlaceholderText(defaultBase(e).isEmpty()?
        QStringLiteral("https://…/v1  或  http://127.0.0.1:端口/v1"):defaultBase(e));
    program_->setPlaceholderText(QStringLiteral("每次启动后手动选择，不自动运行"));program_->setText(conf.program);
    model_->setText(conf.model);model_->setPlaceholderText(local(e)?QStringLiteral("留空自动选取，也可填写本机模型名"):
        cli(e)?QStringLiteral("留空使用 CLI 默认模型"):e==Engine::Compatible?QStringLiteral("填写模型 ID"):defaultModel(e));
    choices_->setVisible(local(e));check_->setVisible(local(e));choices_->setEnabled(!scan_.busy());
    const bool saved=prefs_->hasKey(e);
    apiKey_->setPlaceholderText(saved?QStringLiteral("已保存 · 输入新密钥可替换"):cloud(e)?QStringLiteral("仅本次使用，除非点击加密保存"):QStringLiteral("可选，留空不发送密钥"));
    const auto summary=cli(e)?QStringLiteral("通过你选择的 %1 翻译，可能使用对应账户的额度。请只选择受信任的本机程序。"):
        local(e)?QStringLiteral("使用本机 %1。刷新可读取模型列表，也可以手动填写模型名称。"):
        instant(e)?QStringLiteral("%1 不需要密钥。粘贴并翻译、划词和截图操作会立即提交文字。"):
        QStringLiteral("%1 使用下方地址。修改服务地址后，原密钥不会转发到新地址。");
    notice_->setText(summary.arg(name(e)));
    keyTip_->setText(prefs_->canSave()?QStringLiteral("密钥只绑定当前服务和地址，保存后由 Windows 为当前用户加密。"):
        QStringLiteral("仅本次窗口使用。"));
    keep_->setEnabled(prefs_->canSave()&&!apiKey_->text().trimmed().isEmpty());
    forget_->setVisible(!conf.sealed.isEmpty());
}
void Window::editService(){
    if(block_||!ready_)return;
    auto& c=prefs_->options[current_];
    const auto e=current_;
    const auto before=c;
    c.program=program_->text();c.model=model_->text().trimmed();
    if(!instant(e)&&!cli(e)){
        const auto base=base_->text().trimmed();
        if(!base.isEmpty()&&safeBase(e,base).isEmpty()){
            feedback(QStringLiteral("请使用 HTTPS 或本机地址，不要包含密钥、参数或片段。"),true);
            refreshForm();return;
        }
        c.base=base;
    }
    apiKey_->setPlaceholderText(prefs_->hasKey(e)?QStringLiteral("已保存 · 输入新密钥可替换"):
                                    cloud(e)?QStringLiteral("请输入服务密钥"):QStringLiteral("可选"));
    if(c.program!=before.program||c.model!=before.model||c.base!=before.base){
        prefs_->deferSave();invalidate();
    }else refreshForm();
}
void Window::saveKey(bool remove){
    const auto value=remove?QByteArray{}:apiKey_->text().trimmed().toUtf8();
    if(!remove&&(value.isEmpty()||safeBase(current_,base_->text()).isEmpty()||
        std::any_of(value.cbegin(),value.cend(),[](char c){return c<33||c>126;}))){
        feedback(QStringLiteral("请检查密钥和服务地址。"),true);return;
    }
    if(!prefs_->storeKey(current_,value)){feedback(QStringLiteral("密钥操作失败，未覆盖原配置。"),true);return;}
    apiKey_->clear();refreshConfig();refreshForm();
    feedback(remove?QStringLiteral("已移除密钥。"):QStringLiteral("已为当前 Windows 用户加密保存。"));
}
void Window::findModels(){
    if(!local(current_)||scan_.busy())return;
    auto in=input(current_);const auto endpoint=safeBase(current_,in.base);
    if(endpoint.isEmpty()){feedback(QStringLiteral("仅支持本机模型服务。"),true);return;}
    choices_->setEnabled(false);check_->setEnabled(false);feedback(QStringLiteral("正在检查本地模型…"));
    scan_.listModels(in,[this,e=current_,endpoint](QStringList ids,QString error){
        check_->setEnabled(true);choices_->setEnabled(true);
        if(e!=current_||endpoint!=safeBase(e,base_->text()))return;
        available_=ids;
        if(stack_->currentIndex()!=1)return;
        if(!error.isEmpty()){feedback(error,true);return;}
        feedback(QStringLiteral("找到 %1 个模型，留空时优先使用 %2。").arg(ids.size()).arg(ids.value(0)));
        showModels();
    });
}
void Window::showModels(){
    auto* menu=new QMenu(this);menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setFont(type(13));menu->setMinimumWidth(172);
    menu->addAction(QStringLiteral("自动选择"),this,[this]{model_->clear();});
    for(const auto& id:available_)menu->addAction(id,this,[this,id]{model_->setText(id);});
    menu->popup(choices_->mapToGlobal(QPoint(0,choices_->height()+4)));
}
void Window::toggleShortcuts(){
    QStringList keys;
    for(auto* edit:fields_)keys<<edit->keySequence().toString(QKeySequence::PortableText);
    if(global_->isChecked()){
        if(!std::all_of(keys.cbegin(),keys.cend(),Hotkeys::valid)||QSet<QString>(keys.cbegin(),keys.cend()).size()!=3){
            feedback(QStringLiteral("请设置三个不同的快捷键，用 Ctrl 或 Alt 搭配字母、数字或 F1–F11。"),true);return;
        }
        prefs_->shortcuts=keys;
    }
    prefs_->hotkeys=global_->isChecked();prefs_->registerKeys();
    prefs_->deferSave();markChanged();
}
void Window::finishPreferences(){
    if(stack_->currentIndex()==1){
        if(!instant(current_)&&!cli(current_)&&safeBase(current_,base_->text()).isEmpty()){
            feedback(QStringLiteral("请修改服务地址或恢复默认。"),true);base_->setFocus();return;
        }
        editService();feedback({});toggleShortcuts();
        if(error_)return;
        if(!prefs_->shortcutError.isEmpty()){feedback(prefs_->shortcutError,true);return;}
        if(prefs_->canSave()&&!prefs_->save()){feedback(prefs_->storageError,true);return;}
    }
    updatePage(0);
}
void Window::markChanged(){
    prefs_->source=from_->currentData().toString();prefs_->target=to_->currentData().toString();
    prefs_->deferSave();
    if(changed_)changed_(prefs_->target.startsWith("zh"),prefs_->ai);
}
void Window::changeLanguages(bool source){
    {
        QScopedValueRollback<bool> guard(block_,true);
        if(from_->currentData()==to_->currentData()){
            if(source)to_->setCurrentIndex(qMax(0,to_->findData(prefs_->source=="auto"?
                (from_->currentData()=="en"?QString("zh-CN"):QString("en")):prefs_->source)));
            else from_->setCurrentIndex(qMax(0,from_->findData(prefs_->target)));
        }
    }
    markChanged();invalidate();
}
void Window::swap(){
    if(working_||!inEditor())return;
    auto from=from_->currentData().toString(),to=to_->currentData().toString();
    if(from=="auto"){
        from=lastDetected_.isEmpty()?detect(input_->toPlainText()):lastDetected_;
        if(from.isEmpty()||from==to)from=to=="en"?"zh-CN":"en";
    }
    stopVoice();
    {
        QScopedValueRollback<bool> guard(block_,true);
        from_->setCurrentIndex(qMax(0,from_->findData(to)));
        to_->setCurrentIndex(qMax(0,to_->findData(from)));
        const auto old=input_->toPlainText();
        if(!output_->toPlainText().isEmpty()){input_->setPlainText(output_->toPlainText());setOutput(old);}
    }
    lastDetected_.clear();markChanged();feedback({});refreshForm();input_->setFocus();
}
void Window::clearContents(){
    if(working_)cancel();
    input_->clear();invalidate();input_->setFocus();
}
void Window::setOutput(const QString& s){
    output_->setPlainText(s);output_->verticalScrollBar()->setValue(0);
}
void Window::invalidate(){
    if(!ready_||block_)return;
    if(working_)cancel();
    lastDetected_.clear();stopVoice();setOutput({});feedback({});refreshForm();
}
Input Window::input(Engine e)const{
    Input req;req.engine=e;req.source=input_->toPlainText();
    req.from=from_->currentData().toString();req.to=to_->currentData().toString();
    req.toChinese=req.to.startsWith("zh");req.stream=!traditional(e);req.base=base_->text().trimmed();
    if(instant(e))req.base.clear();
    req.model=model_->text().trimmed();
    if(req.model.isEmpty())req.model=defaultModel(e);
    req.program=program_->text();return req;
}
void Window::updateDetected(){
    const auto code=lastDetected_.isEmpty()?detect(input_->toPlainText()):lastDetected_;
    const bool show=!code.isEmpty()&&prefs_->source=="auto"&&width()>=690;
    detected_->setText(show?QStringLiteral("·  ")+languageName(code):QString{});
}
void Window::refreshForm(){
    if(!ready_)return;
    const auto e=current_;const auto req=input(e);
    const auto n=req.source.toUtf8().size();
    const bool has=!req.source.trimmed().isEmpty(),result=!output_->toPlainText().isEmpty()&&!streaming_&&!working_;
    const bool ok=n<=aiLimit&&(instant(e)?has&&!req.source.contains(QChar::Null):valid(req));
    const bool keys=!cloud(e)||prefs_->hasKey(e)||!apiKey_->text().trimmed().isEmpty();
    keep_->setEnabled(prefs_->canSave()&&!apiKey_->text().trimmed().isEmpty());
    primary_->setText(working_?QStringLiteral("取消"):QStringLiteral("翻译"));
    primary_->setIcon(icon(working_?"stop":"go",17,Qt::white));
    primary_->setEnabled(working_||(has&&ok&&keys));
    for(QWidget* control:QList<QWidget*>{chooser_,provider_,machineService_,settings_,history_,dock_,from_,to_,swap_,snip_,paste_})
        control->setEnabled(!working_);
    clear_->setEnabled(!working_&&(!req.source.isEmpty()||result));copy_->setEnabled(result);play_->setEnabled(result);
    input_->setReadOnly(working_);
    count_->setText(n?QStringLiteral("%1 / 12k").arg(n):QString{});
    count_->setToolTip(QStringLiteral("%1 / 12000 字节").arg(n));
    count_->setStyleSheet(n>aiLimit?"color:#ff9f9e":"color:#c1cfe8");
    updateDetected();paintStatus();
}
void Window::feedback(const QString& value,bool error){
    error_=error;statusText_=value;paintStatus();
}
void Window::paintStatus(){
    if(!ready_)return;
    const auto e=current_;
    const auto s=input(e);
    const bool fail=error_&&inEditor()&&!working_;
    const bool canRetry=fail&&primary_->isEnabled()&&!input_->toPlainText().trimmed().isEmpty();
    retry_->setVisible(canRetry);other_->setVisible(fail);
    other_->setText(e==Engine::Machine?QStringLiteral("改用 MyMemory"):QStringLiteral("改用免费翻译"));
    keyHint_->setVisible(width()>=730&&inEditor()&&!working_&&!error_);
    const auto url=instant(e)?QString{}:safeBase(e,s.base);
    const bool loop=local(e)||QUrl(url).host()=="127.0.0.1"||QUrl(url).host()=="::1";
    const bool needsKey=cloud(e)&&apiKey_->text().trimmed().isEmpty()&&!prefs_->hasKey(e);
    QString value=statusText_;
    if(value.isEmpty()){
        if(s.source.toUtf8().size()>aiLimit)value=QStringLiteral("原文超过 12,000 字节，请分段翻译。");
        else if(needsKey)value=QStringLiteral("请先在服务设置中填写 %1 密钥。").arg(name(e));
        else if(cli(e))value=validProgram(e,s.program)?QStringLiteral("将调用 %1，可能使用账户额度。").arg(name(e)):
                    QStringLiteral("请在设置中选择本地 CLI。");
        else if(!instant(e)&&url.isEmpty())value=QStringLiteral("请在设置中填写有效的服务地址和模型。");
        else if(loop)value=QStringLiteral("本机服务  ·  %1").arg(name(e));
        else if(e==Engine::Machine&&prefs_->backup)value=QStringLiteral("Google 翻译  ·  失败后使用 MyMemory");
        else value=QStringLiteral("原文将发送到 %1").arg(instant(e)?name(e):QUrl(url).host());
    }
    status_->setToolTip(value);
    const int space=width()-(inEditor()?fail?(canRetry?330:285):width()>=730?370:175:205);
    status_->setText(status_->fontMetrics().elidedText(value,Qt::ElideRight,qMax(140,space)));
    status_->setStyleSheet(error_?"color:#ffb0af":working_?"color:#bfbaff":"color:#c9d5ed");
    label_->setVisible(inEditor());label_->setPixmap(icon(error_?"note":loop?"pc":"route",16,error_?QColor("#ffb0af"):QColor("#8c9cbc")).pixmap(16,16));
}
void Window::cancel(){
    ++captureId_;job_.cancel();scan_.cancel();ocrPending_=working_=streaming_=usingBackup_=false;
    setOutput({});feedback(QStringLiteral("已取消。"));refreshForm();
    if(isVisible())input_->setFocus();
}
void Window::perform(bool fallback){
    if((working_&&!fallback)||!inEditor())return;
    if(!fallback&&!primary_->isEnabled()){
        if(!input_->toPlainText().trimmed().isEmpty()&&!instant(current_))updatePage(1);
        return;
    }
    auto req=input(fallback?Engine::MyMemory:current_);
    const auto effective=targetLanguage(req);
    if(effective!=req.to){
        QScopedValueRollback<bool> guard(block_,true);to_->setCurrentIndex(to_->findData(effective));
        req.to=effective;markChanged();
    }
    QByteArray key;
    if(credential(req.engine)){
        key=apiKey_->text().trimmed().toUtf8();
        if(key.isEmpty()&&prefs_->hasKey(req.engine)){
            key=prefs_->key(req.engine);
            if(key.isEmpty()){feedback(QStringLiteral("已保存的密钥未能解密，请重新输入。"),true);return;}
        }
    }
    working_=true;usingBackup_=fallback;streaming_=false;stopVoice();setOutput({});
    feedback(fallback?QStringLiteral("Google 无响应，正在向 MyMemory 请求译文…"):
                      QStringLiteral("正在使用 %1 翻译…").arg(name(req.engine)));
    refreshForm();
    job_.start(req,key,[this,req](QString text,QString err){complete(req,std::move(text),std::move(err));},
        [this](QString partial){
            if(!working_||partial.isEmpty())return;
            streaming_=true;setOutput(partial);
            output_->verticalScrollBar()->setValue(output_->verticalScrollBar()->maximum());
        });
    key.fill(0);
}
void Window::complete(Input req,QString value,QString error){
    if(!working_)return;
    if(!error.isEmpty()&&req.engine==Engine::Machine&&prefs_->backup&&!usingBackup_){
        usingBackup_=true;QTimer::singleShot(0,this,[this]{if(working_&&usingBackup_)perform(true);});return;
    }
    working_=false;streaming_=false;usingBackup_=false;
    if(!error.isEmpty()){
        setOutput({});feedback(error,true);refreshForm();return;
    }
    lastDetected_=job_.detected();
    setOutput(value);refreshForm();feedback(QStringLiteral("翻译完成  ·  %1").arg(name(req.engine)));
    prefs_->remember({req.source,value,req.from,req.to,lastDetected_,req.engine});
    if(prefs_->autoCopy)copyOutput();
}
void Window::copyOutput(){
    if(!copy_->isEnabled()||working_||output_->toPlainText().isEmpty())return;
    QApplication::clipboard()->setText(output_->toPlainText());
    copy_->setText(QStringLiteral("已复制"));copy_->setIcon(icon("tick",17,QColor("#7ee1c1")));
    QTimer::singleShot(1450,this,[this]{copy_->setText(QStringLiteral("复制译文"));copy_->setIcon(icon("copy"));});
}
void Window::stopVoice(){
    speech_.stop();voice_.stop();
    if(play_){play_->setText(QStringLiteral("朗读"));play_->setIcon(icon("listen"));}
}
void Window::toggleVoice(){
    if(speech_.isActive()){stopVoice();return;}
    if(!play_->isEnabled()||working_)return;
    if(!voice_.speak(output_->toPlainText(),to_->currentData().toString())){
        feedback(QStringLiteral("没有可用的 Windows 语音，请检查语音包。"));return;
    }
    play_->setText(QStringLiteral("停止"));play_->setIcon(icon("stop"));speech_.start();
}
void Window::insert(QString source,bool run){
    if(source.trimmed().isEmpty()){feedback(QStringLiteral("未取得文字，可以直接输入原文。"));return;}
    if(source.contains(QChar::Null)||source.toUtf8().size()>aiLimit){
        feedback(QStringLiteral("原文过长或包含无效字符，请分段粘贴。"),true);return;
    }
    input_->setPlainText(source);input_->setFocus();refreshForm();
    if(run){
        if(cli(current_))feedback(QStringLiteral("核对文字后，点翻译调用本地 CLI。"));
        else perform();
    }
}
void Window::takeShot(){
    if(working_)return;
    stopVoice();scan_.cancel();ocrPending_=true;working_=true;
    const int id=++captureId_;
    hide();
    QTimer::singleShot(100,this,[this,id]{
        if(id!=captureId_)return;
        selectRegion(this,[this,id](QImage image){
            if(captureId_!=id)return;
            ocrPending_=working_=false;showNormal();raise();activateWindow();input_->setFocus();
            if(image.isNull()){feedback(QStringLiteral("已取消截图。"));refreshForm();return;}
            ocr(std::move(image),true);
        });
    });
}
void Window::ocr(QImage image,bool submit){
    if(working_||image.isNull())return;
    working_=ocrPending_=true;stopVoice();setOutput({});feedback(QStringLiteral("正在本机识别文字…"));refreshForm();
    const int id=++captureId_;
    runOcr(this,std::move(image),from_->currentData().toString(),[this,id,submit](QString text,QString error){
        if(id!=captureId_)return;
        working_=ocrPending_=false;refreshForm();
        if(!error.isEmpty()||text.isEmpty()){
            feedback(error.isEmpty()?QStringLiteral("未识别到文字。"):error,true);return;
        }
        insert(text,submit);
    });
}
void Window::request(Action action,QString text){
    if(working_)return;
    if(action==Action::Open){if(inEditor())input_->setFocus();return;}
    updatePage(0);
    if(action==Action::Snip){takeShot();return;}
    if(action==Action::Selection){
        if(text.trimmed().isEmpty()){
            feedback(QStringLiteral("没取到选中文字。请手动复制后粘贴。"));input_->setFocus();
        }else insert(text,true);
        return;
    }
    const auto* clip=QApplication::clipboard()->mimeData();
    if(clip&&clip->hasText())insert(clip->text(),true);
    else if(clip&&clip->hasImage())ocr(qvariant_cast<QImage>(clip->imageData()),true);
    else {feedback(QStringLiteral("剪贴板里没有文字或图片。"));input_->setFocus();}
}
} // namespace studio::translation
