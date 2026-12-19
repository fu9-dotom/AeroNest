#pragma once
#include "WidgetStore.hpp"
#include <QDateTime>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QTimer>
#include <QUrlQuery>
#include <optional>
#include <functional>

namespace glass_widgets {
struct Conditions { int celsius=0,code=0; bool day=true; };
inline QString conditionsText(int code){
    if(code==0)return QStringLiteral("晴");
    if(code==1||code==2)return QStringLiteral("多云");
    if(code==3)return QStringLiteral("阴");
    if(code==45||code==48)return QStringLiteral("雾");
    if(code>=51&&code<=57)return QStringLiteral("小雨");
    if((code>=71&&code<=77)||code==85||code==86)return QStringLiteral("雪");
    if(code==95||code==96||code==99)return QStringLiteral("雷雨");
    if((code>=61&&code<=67)||(code>=80&&code<=82))return QStringLiteral("雨");
    return {};
}
inline std::optional<Conditions> parseConditions(const QByteArray& bytes){
    const auto root=QJsonDocument::fromJson(bytes).object();
    const auto v=root.value("current").toObject();
    const auto temp=v.value("temperature_2m").toDouble(999.);
    const auto code=v.value("weather_code").toInt(-1);
    const auto day=v.value("is_day").toInt(-1);
    if(root.value("error").toBool()||!std::isfinite(temp)||temp<-100||temp>70||
       (day!=0&&day!=1)||conditionsText(code).isEmpty())return {};
    return Conditions{qRound(temp),code,day==1};
}
inline QVector<City> parseCities(const QByteArray& bytes){
    QVector<City> hits;
    for(const auto& j:QJsonDocument::fromJson(bytes).object().value("results").toArray()){
        const auto v=j.toObject();
        const QString name=v.value("name").toString().simplified();
        if(name.isEmpty())continue;
        QStringList parts{name};
        for(const auto& field:{"admin1","country"}){
            const auto part=v.value(field).toString().simplified();
            if(!part.isEmpty()&&!parts.contains(part))parts<<part;
        }
        City place{parts.join(QStringLiteral(" · ")),v.value("latitude").toDouble(181.),v.value("longitude").toDouble(181.)};
        if(place.valid()&&!hits.contains(place))hits.append(place);
        if(hits.size()>=6)break;
    }
    return hits;
}
// Only requests explicitly selected by the user. No IP geolocation, file
// payload, cookies, disk cache, redirects, API key or waiting on the UI thread.
class Weather final:public QObject {
    QNetworkAccessManager* manager_=nullptr;
    QPointer<QNetworkReply> reply_;
    QTimer refresh_;
    City city_;
    std::function<void()> updated_;
    std::optional<Conditions> value_;
    QString status_;
    void cancel(){
        if(!reply_)return;
        auto* r=reply_.data();reply_.clear();r->disconnect(this);r->abort();r->deleteLater();
    }
    void get(const QUrl& url,std::function<void(QByteArray)> done){
        cancel();
        if(!manager_)manager_=new QNetworkAccessManager(this);
        QNetworkRequest request(url);
        request.setTransferTimeout(8500);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
        request.setRawHeader("Accept","application/json");
        auto* r=manager_->get(request);reply_=r;r->setReadBufferSize(65537);
        QTimer::singleShot(12000,r,[r]{if(!r->isFinished())r->abort();});
        connect(r,&QNetworkReply::readyRead,this,[r]{if(r->bytesAvailable()>65536)r->abort();});
        connect(r,&QNetworkReply::finished,this,[this,r,done=std::move(done)]{
            r->deleteLater();if(reply_!=r)return;reply_.clear();
            const bool ok=r->error()==QNetworkReply::NoError&&r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200&&r->bytesAvailable()<=65536;
            done(ok?r->readAll():QByteArray{});
        });
    }
    void update(){
        if(!city_.configured())return;
        QUrl u(QStringLiteral("https://api.open-meteo.com/v1/forecast"));QUrlQuery query;
        query.addQueryItem("latitude",QString::number(city_.lat,'f',3));
        query.addQueryItem("longitude",QString::number(city_.lon,'f',3));
        query.addQueryItem("current","temperature_2m,weather_code,is_day");
        query.addQueryItem("temperature_unit","celsius");u.setQuery(query);
        status_=QStringLiteral("正在获取天气…");
        get(u,[this](QByteArray bytes){
            value_=parseConditions(bytes);
            status_=value_?QStringLiteral("%1 · %2° · 更新于 %3").arg(conditionsText(value_->code)).arg(value_->celsius)
                    .arg(QTime::currentTime().toString("HH:mm")):QStringLiteral("天气暂不可用，稍后自动重试");
            refresh_.start(30*60*1000);
            if(updated_)updated_();
        });
    }
public:
    explicit Weather(QObject* p=nullptr):QObject(p){
        refresh_.setSingleShot(true);connect(&refresh_,&QTimer::timeout,this,[this]{update();});
    }
    ~Weather()override{cancel();}
    void stop(){cancel();refresh_.stop();}
    void onUpdate(std::function<void()> f){updated_=std::move(f);}
    std::optional<Conditions> conditions()const{return value_;}
    QString hint()const{return city_.configured()?city_.name+"\n"+status_+QStringLiteral("\n天气：Open-Meteo · 地名：GeoNames"):QString{};}
    void setCity(City city){
        if(city==city_||!city.valid())return;
        cancel();refresh_.stop();city_=city;value_.reset();status_.clear();
        if(city.configured()){status_=QStringLiteral("正在获取天气…");refresh_.start(350);}
        if(updated_)updated_();
    }
    // A lookup uses a separate, short-lived object owned by the city dialog.
    void search(const QString& name,std::function<void(QVector<City>,bool)> done){
        QUrl u(QStringLiteral("https://geocoding-api.open-meteo.com/v1/search"));
        QUrlQuery q;q.addQueryItem("name",name.trimmed().left(64));q.addQueryItem("language","zh");
        q.addQueryItem("count","6");u.setQuery(q);
        get(u,[done=std::move(done)](const QByteArray& data){done(parseCities(data),!data.isEmpty());});
    }
};
} // namespace glass_widgets
