#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef AERONEST_WEBVIEW2
#include <wrl.h>
#include <WebView2.h>
#endif
#include "StudioWindow.hpp"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <cwchar>

namespace studio {
#ifdef AERONEST_WEBVIEW2
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
namespace {
QByteArray embedded(const char* name){
    QFile f(QString::fromLatin1(name));
    if(!f.open(QIODevice::ReadOnly)||f.size()>512*1024)return {};
    return f.readAll();
}
QString document(){
    auto html=embedded(":/studio/index.html");
    const auto style=embedded(":/studio/studio.css"),js=embedded(":/studio/studio.js");
    if(!html.contains("/*@css*/")||!html.contains("/*@js*/")||style.isEmpty()||js.isEmpty())return {};
    html.replace("/*@css*/",style).replace("/*@js*/",js);
    return QString::fromUtf8(html);
}
// The only allowed navigation is the one NavigateToString performed by us.
// No local file URLs, virtual-host filesystem mapping, remote pages or host objects.
bool blank(LPCWSTR s){return s&&std::wcscmp(s,L"about:blank")==0;}
}
#endif

struct StudioWindow::Bridge {
#ifdef AERONEST_WEBVIEW2
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    ~Bridge(){if(controller)controller->Close();}
#endif
};
StudioWindow::StudioWindow(QString cache,WindowHooks hooks)
    :QDialog(nullptr,Qt::Window|Qt::WindowTitleHint|Qt::WindowCloseButtonHint|Qt::WindowMinMaxButtonsHint),
     hooks_(std::move(hooks)),cache_(std::move(cache)){
    setWindowTitle(QStringLiteral("AeroNest  ·  设置中心"));setObjectName("studioSettings");
    setAttribute(Qt::WA_QuitOnClose,false);
    auto* layout=new QVBoxLayout(this);layout->setAlignment(Qt::AlignCenter);
    auto* title=new QLabel(QStringLiteral("AeroNest"),this);
    title->setStyleSheet("color:#136cc9;font:600 23px 'Segoe UI';");
    title->setAlignment(Qt::AlignCenter);layout->addWidget(title);
    auto* hint=new QLabel(QStringLiteral("正在打开设置中心…"),this);
    hint->setAlignment(Qt::AlignCenter);layout->addWidget(hint);layout->addSpacing(14);
    auto* classic=new QPushButton(QStringLiteral("使用原版设置"),this);
    classic->setAutoDefault(false);classic->setMinimumSize(140,33);layout->addWidget(classic,0,Qt::AlignCenter);
    connect(classic,&QPushButton::clicked,this,[this]{fallback();});
    surface_=new QWidget(this);surface_->setAttribute(Qt::WA_NativeWindow);
    surface_->setObjectName("localSettingsHost");surface_->hide();
    const auto avail=screen()?screen()->availableGeometry().size():QSize(1024,768);
    const QSize safe(qMax(340,avail.width()-32),qMax(300,avail.height()-64));
    setMinimumSize(QSize(610,460).boundedTo(safe));resize(QSize(946,657).boundedTo(safe));
}
StudioWindow::~StudioWindow(){shutdown();}
bool StudioWindow::ready()const{return linked_&&isVisible();}
void StudioWindow::shutdown(){
    ++epoch_;pending_=linked_=false;bridge_.reset();surface_->hide();
}
void StudioWindow::present(){
#ifdef AERONEST_WEBVIEW2
    if(isMinimized())showNormal();else show();
    raise();activateWindow();
    if(!pending_&&!linked_)start();
    else if(linked_)refresh();
#else
    if(hooks_.classic)hooks_.classic();
#endif
}
void StudioWindow::hideEvent(QHideEvent* e){
    if(!isMinimized())shutdown();
#ifdef AERONEST_WEBVIEW2
    else if(bridge_&&bridge_->controller)bridge_->controller->put_IsVisible(FALSE);
#endif
    QDialog::hideEvent(e);
}
void StudioWindow::showEvent(QShowEvent* e){
    QDialog::showEvent(e);
#ifdef AERONEST_WEBVIEW2
    if(bridge_&&bridge_->controller)bridge_->controller->put_IsVisible(TRUE);
#endif
    bounds();
}
void StudioWindow::resizeEvent(QResizeEvent* e){QDialog::resizeEvent(e);bounds();}
void StudioWindow::bounds(){
    if(!surface_)return;
    surface_->setGeometry(rect());
#ifdef AERONEST_WEBVIEW2
    if(bridge_&&bridge_->controller){
        RECT box{};
        if(GetClientRect(reinterpret_cast<HWND>(surface_->winId()),&box))
            bridge_->controller->put_Bounds(box);
    }
#endif
}
void StudioWindow::fallback(){
    const auto next=hooks_.classic;
    hide();
    if(next)next();
}
void StudioWindow::refresh(){if(ready())publish();}
void StudioWindow::publish(const QString& error,bool reply){
#ifdef AERONEST_WEBVIEW2
    if(!ready()||!bridge_||!bridge_->web||!hooks_.snapshot)return;
    auto state=hooks_.snapshot();state.insert("error",error);state.insert("reply",reply);
    const auto bytes=QJsonDocument(state).toJson(QJsonDocument::Compact);
    const auto json=QString::fromUtf8(bytes).toStdWString();
    if(FAILED(bridge_->web->PostWebMessageAsJson(json.c_str())))fallback();
#else
    Q_UNUSED(error);Q_UNUSED(reply);
#endif
}
void StudioWindow::handle(const QString& message){
    if(!isVisible()||message.size()>1024||!bridge_)return;
    const auto obj=QJsonDocument::fromJson(message.toUtf8()).object();
    const auto op=obj.value("op").toString();
    if(op==u"ready"&&obj.size()==1&&pending_){
        pending_=false;linked_=true;surface_->show();surface_->raise();bounds();
#ifdef AERONEST_WEBVIEW2
        if(bridge_->controller)bridge_->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
#endif
        publish();return;
    }
    if(!ready()||op.isEmpty())return;
    if(op==u"classic"&&obj.size()==1){fallback();return;}
    if(hooks_.command)publish(hooks_.command(obj),true);
}

void StudioWindow::start(){
#ifdef AERONEST_WEBVIEW2
    if(!QDir::isAbsolutePath(cache_)||!QDir().mkpath(cache_)){fallback();return;}
    const auto handle=reinterpret_cast<HWND>(surface_->winId());
    if(!IsWindow(handle)){fallback();return;}
    bridge_=std::make_unique<Bridge>();pending_=true;
    const auto id=++epoch_;
    const QPointer<StudioWindow> self(this);
    const auto live=[self,id]{return self&&self->epoch_==id&&self->bridge_!=nullptr;};
    const auto fail=[self,live]{
        if(live())QTimer::singleShot(0,self,[self,live]{if(live())self->fallback();});
    };
    // Abandon late callbacks: a closed or retried dialog must not steal focus.
    QTimer::singleShot(9000,this,[self,live]{if(live()&&self->pending_)self->fallback();});
    const auto create=Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
       [self,live,fail](HRESULT result,ICoreWebView2Controller* controller)->HRESULT{
        if(!live()){if(controller)controller->Close();return S_OK;}
        if(FAILED(result)||!controller){fail();return S_OK;}
        auto* b=self->bridge_.get();b->controller=controller;
        if(FAILED(controller->get_CoreWebView2(&b->web))||!b->web){fail();return S_OK;}
        ComPtr<ICoreWebView2Settings> settings;
        if(FAILED(b->web->get_Settings(&settings))||!settings||
           FAILED(settings->put_AreHostObjectsAllowed(FALSE))||
           FAILED(settings->put_IsWebMessageEnabled(TRUE))||
           FAILED(settings->put_AreDevToolsEnabled(FALSE))||
           FAILED(settings->put_AreDefaultContextMenusEnabled(FALSE))||
           FAILED(settings->put_AreDefaultScriptDialogsEnabled(FALSE))){
            fail();return S_OK;
        }
        settings->put_IsStatusBarEnabled(FALSE);
        ComPtr<ICoreWebView2Controller4> modern;
        if(SUCCEEDED(controller->QueryInterface(IID_PPV_ARGS(&modern))))modern->put_AllowExternalDrop(FALSE);
        EventRegistrationToken token{};
        const auto html=document();
        if(html.isEmpty()){fail();return S_OK;}
        // Different runtimes announce the initial NavigateToString as
        // about:blank or its exact data URI. Authorise only our compiled
        // bytes once, never a prefix match for arbitrary data: documents.
        const auto payload=std::make_shared<QString>(
            QStringLiteral("data:text/html;charset=utf-8;base64,")+QString::fromLatin1(html.toUtf8().toBase64()));
        const auto nav=Callback<ICoreWebView2NavigationStartingEventHandler>(
            [payload](ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs* args)->HRESULT{
                LPWSTR uri=nullptr;args->get_Uri(&uri);
                const bool allowed=!payload->isEmpty()&&uri&&(blank(uri)||*payload==QStringView(uri));
                if(allowed)payload->clear();else args->put_Cancel(TRUE);
                CoTaskMemFree(uri);return S_OK;
            });
        const auto popup=Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* a)->HRESULT{return a->put_Handled(TRUE);});
        const auto permission=Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [](ICoreWebView2*,ICoreWebView2PermissionRequestedEventArgs* a)->HRESULT{
                return a->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
            });
        const auto recv=Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [self,live](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* args)->HRESULT{
                if(!live())return S_OK;
                LPWSTR from=nullptr,raw=nullptr;
                if(SUCCEEDED(args->get_Source(&from))&&blank(from)&&
                   SUCCEEDED(args->TryGetWebMessageAsString(&raw))&&raw&&wcsnlen(raw,1025)<=1024){
                    const auto data=QString::fromWCharArray(raw);
                    QTimer::singleShot(0,self,[self,live,data]{if(live())self->handle(data);});
                }
                CoTaskMemFree(from);CoTaskMemFree(raw);return S_OK;
            });
        const auto crashed=Callback<ICoreWebView2ProcessFailedEventHandler>(
            [fail](ICoreWebView2*,ICoreWebView2ProcessFailedEventArgs* args)->HRESULT{
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                if(SUCCEEDED(args->get_ProcessFailedKind(&kind))&&
                   (kind==COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED||
                    kind==COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED))fail();
                return S_OK;
            });
        if(FAILED(b->web->add_NavigationStarting(nav.Get(),&token))||
           FAILED(b->web->add_NewWindowRequested(popup.Get(),&token))||
           FAILED(b->web->add_PermissionRequested(permission.Get(),&token))||
           FAILED(b->web->add_WebMessageReceived(recv.Get(),&token))||
           FAILED(b->web->add_ProcessFailed(crashed.Get(),&token))){fail();return S_OK;}
        self->bounds();
        if(FAILED(b->web->NavigateToString(html.toStdWString().c_str())))fail();
        return S_OK;
    });
    const auto environment=Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [live,fail,handle,create](HRESULT result,ICoreWebView2Environment* env)->HRESULT{
            if(live()&&(FAILED(result)||!env||!IsWindow(handle)||
                       FAILED(env->CreateCoreWebView2Controller(handle,create.Get()))))fail();
            return S_OK;
        });
    const auto dir=QDir::toNativeSeparators(cache_).toStdWString();
    if(FAILED(CreateCoreWebView2EnvironmentWithOptions(nullptr,dir.c_str(),nullptr,environment.Get())))fail();
#endif
}
} // namespace studio
