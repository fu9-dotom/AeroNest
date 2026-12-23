#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <atlbase.h>
#include <uiautomation.h>
#include <sapi.h>
#include <sphelper.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>
#include "TranslatorKit.hpp"
#include <QApplication>
#include <QCursor>
#include <QCloseEvent>
#include <QFutureWatcher>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPromise>
#include <QScreen>
#include <QThreadPool>

namespace studio::translation {
namespace {
template<class T,class Func,class Callback>
void worker(QObject* owner,Func work,Callback then){
    auto promise=std::make_shared<QPromise<T>>();
    auto* watcher=new QFutureWatcher<T>(owner);
    QObject::connect(watcher,&QFutureWatcher<T>::finished,owner,[watcher,then]{
        watcher->deleteLater();
        if(!watcher->isCanceled()&&watcher->future().resultCount())then(watcher->result());
    });
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise,work]{
        promise->start();
        try{promise->addResult(work());}catch(...){promise->addResult(T{});}
        promise->finish();
    });
}
QString locale(const QString& id){
    if(id=="en")return "en-US";
    if(id=="ja")return "ja-JP";
    if(id=="ko")return "ko-KR";
    if(id=="de")return "de-DE";
    if(id=="es")return "es-ES";
    if(id=="fr")return "fr-FR";
    if(id=="ru")return "ru-RU";
    return id;
}
struct Apartment {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ~Apartment(){if(SUCCEEDED(hr))CoUninitialize();}
};
class Region final: public QWidget {
    QPointer<QScreen> screen_;
    QPointer<QObject> context_;
    std::function<void(QImage)> done_;
    QPoint from_,to_;
    bool pressed_=false;
    void finish(bool capture){
        if(!done_)return;
        auto callback=std::move(done_);done_={};
        const QRect crop=QRect(from_,to_).normalized().intersected(rect());
        hide();deleteLater();
        if(!context_)return;
        const bool valid=capture&&pressed_&&crop.width()>=6&&crop.height()>=6;
        QTimer::singleShot(valid?100:0,context_,[valid,callback,crop,screen=screen_]{
            if(!valid||!screen){callback({});return;}
            // Do not grab or persist a whole desktop image. The coordinates
            // are local to the screen on which the user drew the rectangle.
            callback(screen->grabWindow(0,crop.x(),crop.y(),crop.width(),crop.height()).toImage());
        });
    }
public:
    Region(QScreen* screen,QObject* context,std::function<void(QImage)> done):
        QWidget(nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::NoDropShadowWindowHint),
        screen_(screen),context_(context),done_(std::move(done)){
        setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_QuitOnClose,false);
        setObjectName("translationCapture");setCursor(Qt::CrossCursor);setGeometry(screen->geometry());
        setFocusPolicy(Qt::StrongFocus);
        connect(context,&QObject::destroyed,this,[this]{done_={};hide();deleteLater();});
        connect(screen,&QScreen::geometryChanged,this,[this]{finish(false);});
        connect(screen,&QObject::destroyed,this,[this]{finish(false);});
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor(6,11,25,91));
        if(!pressed_){
            QRectF chip(width()*.5-125,38,250,40);
            p.setBrush(QColor("#191e31"));p.setPen(Qt::NoPen);p.drawRoundedRect(chip,14,14);
            p.setPen(QColor("#e5e8ff"));p.drawText(chip,Qt::AlignCenter,QStringLiteral("拖动框选文字   ·   Esc 取消"));
        }else{
            auto r=QRect(from_,to_).normalized();
            p.setCompositionMode(QPainter::CompositionMode_Source);p.fillRect(r,QColor(15,20,50,1));
            p.setPen(QPen(QColor("#adb5ff"),2));p.drawRect(r);
        }
    }
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()!=Qt::LeftButton){finish(false);return;}
        pressed_=true;from_=to_=e->position().toPoint();update();
    }
    void mouseMoveEvent(QMouseEvent* e)override{if(pressed_){to_=e->position().toPoint();update();}}
    void mouseReleaseEvent(QMouseEvent* e)override{
        if(pressed_){to_=e->position().toPoint();finish(e->button()==Qt::LeftButton);}
    }
    void keyPressEvent(QKeyEvent* e)override{if(e->key()==Qt::Key_Escape)finish(false);}
    void closeEvent(QCloseEvent* e)override{e->accept();finish(false);}
    bool event(QEvent* e)override{
        if(e->type()==QEvent::WindowDeactivate&&isVisible()){
            // Showing a translucent top-level tool can send a transient
            // deactivate/activate pair before the first frame. Cancel only
            // on a real switch, or immediately if a drag was interrupted.
            if(pressed_)finish(false);
            else QTimer::singleShot(75,this,[this]{
                if(done_&&isVisible()&&!isActiveWindow())finish(false);
            });
        }
        return QWidget::event(e);
    }
};
}
QString selectedText(){
    // Read only a non-empty, user-selected TextPattern range in the focused
    // control. Never synthesize Copy, enumerate documents or overwrite the clipboard.
    auto window=GetForegroundWindow();if(!window)return {};
    Apartment apartment;
    if(FAILED(apartment.hr))return {};
    CComPtr<IUIAutomation> client;
    if(FAILED(client.CoCreateInstance(CLSID_CUIAutomation8)))return {};
    CComQIPtr<IUIAutomation2> client2(client);
    if(client2){client2->put_ConnectionTimeout(600);client2->put_TransactionTimeout(800);}
    CComPtr<IUIAutomationElement> focus;
    if(FAILED(client->GetFocusedElement(&focus))||!focus)return {};
    BOOL secret=TRUE;
    if(FAILED(focus->get_CurrentIsPassword(&secret))||secret)return {};
    CComPtr<IUIAutomationTextPattern> pattern;
    if(FAILED(focus->GetCurrentPatternAs(UIA_TextPatternId,IID_PPV_ARGS(&pattern)))||!pattern)return {};
    CComPtr<IUIAutomationTextRangeArray> ranges;
    if(FAILED(pattern->GetSelection(&ranges))||!ranges)return {};
    int n=0;if(FAILED(ranges->get_Length(&n))||n<1||n>24)return {};
    QStringList lines;
    for(int i=0;i<n;i++){
        CComPtr<IUIAutomationTextRange> range;
        if(FAILED(ranges->GetElement(i,&range))||!range)return {};
        CComBSTR span;
        if(FAILED(range->GetText(aiLimit+1,&span))||span.Length()>aiLimit)return {};
        if(span.Length())lines<<QString::fromWCharArray(span,int(span.Length()));
    }
    if(window!=GetForegroundWindow())return {};
    return lines.join('\n').trimmed();
}
void readSelection(QObject* context,std::function<void(QString)> done){
    auto window=GetForegroundWindow();
    worker<QString>(context,[window]{return window==GetForegroundWindow()?selectedText():QString{};},done);
}
void selectRegion(QObject* context,std::function<void(QImage)> done){
    auto* screen=QGuiApplication::screenAt(QCursor::pos());
    if(!screen)screen=QGuiApplication::primaryScreen();
    if(!context||!screen||QGuiApplication::platformName()!="windows"){done({});return;}
    auto* overlay=new Region(screen,context,std::move(done));
    overlay->show();overlay->raise();overlay->activateWindow();overlay->setFocus();
}
QString recognize(const QImage& image,const QString& language,QString& error){
    namespace imaging=winrt::Windows::Graphics::Imaging;
    using winrt::Windows::Media::Ocr::OcrEngine;
    using winrt::Windows::Globalization::Language;
    using winrt::Windows::Storage::Streams::DataWriter;
    error.clear();
    if(image.width()<6||image.height()<6){error=QStringLiteral("请框选包含文字的区域。");return {};}
    try{
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Cleanup {~Cleanup(){winrt::uninit_apartment();}} cleanup;
        OcrEngine engine=nullptr;
        if(language!="auto"&&!language.isEmpty()){
            const Language lang(locale(language).toStdWString());
            if(OcrEngine::IsLanguageSupported(lang))engine=OcrEngine::TryCreateFromLanguage(lang);
        }
        if(!engine)engine=OcrEngine::TryCreateFromUserProfileLanguages();
        if(!engine){
            const auto installed=OcrEngine::AvailableRecognizerLanguages();
            if(installed.Size()>0)engine=OcrEngine::TryCreateFromLanguage(installed.GetAt(0));
        }
        if(!engine){error=QStringLiteral("请先安装 Windows 文字识别语言包。");return {};}
        const auto maxDim=qMin(int(OcrEngine::MaxImageDimension()),4096);
        auto pixels=image;
        if(qMax(image.width(),image.height())>maxDim)
            pixels=pixels.scaled(maxDim,maxDim,Qt::KeepAspectRatio,Qt::SmoothTransformation);
        pixels=pixels.convertToFormat(QImage::Format_RGB32);
        DataWriter bytes;
        bytes.WriteBytes(winrt::array_view<const std::uint8_t>(pixels.constBits(),pixels.constBits()+pixels.sizeInBytes()));
        const auto bitmap=imaging::SoftwareBitmap::CreateCopyFromBuffer(bytes.DetachBuffer(),
             imaging::BitmapPixelFormat::Bgra8,pixels.width(),pixels.height(),imaging::BitmapAlphaMode::Ignore);
        const auto result=engine.RecognizeAsync(bitmap).get();
        QStringList lines;
        for(const auto& line:result.Lines()){
            QString word;
            for(const auto& part:line.Words()){
                const auto t=part.Text();
                auto s=QString::fromWCharArray(t.c_str(),t.size());
                if(s.isEmpty())continue;
                if(!word.isEmpty()&&word.back().script()!=QChar::Script_Han&&s.front().script()!=QChar::Script_Han)word+=' ';
                word+=s;
            }
            if(!word.trimmed().isEmpty())lines<<word;
        }
        if(lines.isEmpty())error=QStringLiteral("未识别到文字，试着放大后重新框选。");
        return lines.join('\n');
    }catch(...){error=QStringLiteral("Windows OCR 暂不可用，请检查语言包。");return {};}
}
void runOcr(QObject* context,QImage image,QString code,std::function<void(QString,QString)> callback){
    using Result=QPair<QString,QString>;
    worker<Result>(context,[image,code]{QString error;const auto text=recognize(image,code,error);return Result(text,error);},
        [callback](const Result& r){callback(r.first,r.second);});
}
Voice::~Voice(){stop();}
bool Voice::speak(const QString& text,const QString& code){
    stop();if(text.isEmpty())return false;
    CComPtr<ISpVoice> voice;
    if(FAILED(voice.CoCreateInstance(CLSID_SpVoice)))return false;
    const auto id=LANGIDFROMLCID(LocaleNameToLCID(locale(code).toStdWString().c_str(),0));
    const auto query=QString("Language=%1").arg(uint(id),0,16).toStdWString();
    CComPtr<ISpObjectToken> token;
    if(id&&SUCCEEDED(SpFindBestToken(SPCAT_VOICES,query.c_str(),nullptr,&token))&&token)voice->SetVoice(token);
    if(FAILED(voice->Speak(text.toStdWString().c_str(),SPF_ASYNC|SPF_PURGEBEFORESPEAK|SPF_IS_NOT_XML,nullptr)))return false;
    voice_=voice.Detach();return true;
}
bool Voice::playing()const{
    if(!voice_)return false;
    return static_cast<ISpVoice*>(voice_)->WaitUntilDone(0)==S_FALSE;
}
void Voice::stop(){
    if(!voice_)return;
    auto* voice=static_cast<ISpVoice*>(voice_);voice_=nullptr;
    voice->Speak(nullptr,SPF_PURGEBEFORESPEAK|SPF_ASYNC,nullptr);voice->Release();
}
} // namespace studio::translation
