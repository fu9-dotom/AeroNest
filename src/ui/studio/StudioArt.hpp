#pragma once
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSvgRenderer>
#include <QWidget>
#include <map>
#include <memory>

namespace studio::ui {
inline QFont fontFor(int px,QFont::Weight weight=QFont::Normal,bool latin=false){
    QFont f(latin?QStringLiteral("Segoe UI"):QStringLiteral("Microsoft YaHei UI"));
    f.setPointSizeF(px*.75);
    f.setWeight(weight);
    return f;
}

inline void caption(QPainter& p,const QRectF& area,const QString& text,const QColor& color,
                    int pixels,QFont::Weight weight=QFont::Normal,int alignment=Qt::AlignCenter,bool latin=false){
    p.setFont(fontFor(pixels,weight,latin));
    p.setPen(color);
    p.drawText(area,alignment|Qt::TextSingleLine,text);
}

inline void box(QPainter& p,QRectF r,qreal radius,const QBrush& color,const QPen& pen=Qt::NoPen){
    p.setBrush(color);
    p.setPen(pen);
    p.drawRoundedRect(r,radius,radius);
}

// Parse our bundled paths once, only while settings exist. No system icon or
// network lookups are needed to render any of these controls.
class Art {
    QJsonObject paths_;
    std::map<QString,std::unique_ptr<QSvgRenderer>> icons_;
public:
    QSvgRenderer vista{QStringLiteral(":/studio/vista.svg")};
    QSvgRenderer brand{QStringLiteral(":/studio/AeroNest.svg")};

    Art(){
        QFile file(QStringLiteral(":/studio/icons.json"));
        if(file.open(QFile::ReadOnly))paths_=QJsonDocument::fromJson(file.readAll()).object();
    }

    void icon(QPainter& p,const QString& key,QRectF rect,const QColor& color=QColor(67,98,133)){
        const auto hex=color.name();
        auto& renderer=icons_[key+hex];
        if(!renderer){
            const bool sample=key.startsWith(u"app");
            const auto attrs=sample?QStringLiteral("viewBox='0 0 34 34'"):
                QStringLiteral("viewBox='0 0 24 24' fill='none' stroke='%1' stroke-width='1.75' "
                               "stroke-linecap='round' stroke-linejoin='round'").arg(hex);
            const auto path=paths_.value(key).toString().replace("currentColor",hex);
            const auto xml=QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' %1>%2</svg>").arg(attrs,path);
            renderer=std::make_unique<QSvgRenderer>(xml.toUtf8());
        }
        renderer->render(&p,rect);
    }
};

class Glyph final:public QWidget {
    Art& art_;
    QString name_;
public:
    Glyph(Art& art,QString name,int size=20):art_(art),name_(std::move(name)){
        setFixedSize(size,size);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if(name_==u"brand")art_.brand.render(&p,rect());
        else art_.icon(p,name_,rect());
    }
};
} // namespace studio::ui
