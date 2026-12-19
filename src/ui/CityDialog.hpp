#pragma once
#include "ElaDialogHost.hpp"
#include "WidgetWeather.hpp"
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace glass_widgets {
class CityDialog final:public aero_ela::Dialog {
    Weather lookup_;
    QVector<City> cities_;
public:
    using Save=std::function<bool(City,QString*)>;
    CityDialog(City current,Save save){
        setWindowTitle(QStringLiteral("天气城市"));
        auto* root=new QVBoxLayout(this);root->setContentsMargins(26,56,26,22);root->setSpacing(13);
        root->addWidget(aero_ela::label(QStringLiteral("天气城市"),24,this,true));
        auto* tip=aero_ela::label(QStringLiteral("不会自动定位。查询时向 Open-Meteo 发送城市名，应用后仅使用所选城市的中心坐标获取天气。"),13,this);
        tip->setWordWrap(true);aero_ela::role(tip,"caption");root->addWidget(tip);
        auto* query=new QHBoxLayout;
        auto* field=new ElaLineEdit(this);field->setMaxLength(64);field->setPlaceholderText(QStringLiteral("输入城市，如 广州"));
        field->setAccessibleName(QStringLiteral("城市名称"));field->setMinimumHeight(36);
        auto* find=aero_ela::button(QStringLiteral("查询"),this);
        query->addWidget(field,1);query->addWidget(find);root->addLayout(query);
        auto* list=new ElaComboBox(this);list->setAccessibleName(QStringLiteral("城市查询结果"));list->setMinimumHeight(36);
        list->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        list->setPlaceholderText(QStringLiteral("从查询结果中选择"));list->setEnabled(false);root->addWidget(list);
        auto* status=aero_ela::label(current.configured()?QStringLiteral("当前：")+current.name:QStringLiteral("未开启天气"),13,this);
        status->setTextFormat(Qt::PlainText);status->setWordWrap(true);root->addWidget(status);root->addStretch();
        auto* source=aero_ela::label(QStringLiteral("天气：<a href=\"https://open-meteo.com/\">Open-Meteo</a>　地名：<a href=\"https://www.geonames.org/\">GeoNames</a>　<a href=\"https://creativecommons.org/licenses/by/4.0/\">CC BY 4.0</a>"),12,this);
        source->setOpenExternalLinks(true);root->addWidget(source);
        auto* footer=new QHBoxLayout;auto* cancel=aero_ela::button(QStringLiteral("取消"),this);
        auto* apply=aero_ela::button(QStringLiteral("应用"),this,true);apply->setEnabled(false);
        footer->addStretch();footer->addWidget(cancel);footer->addWidget(apply);root->addLayout(footer);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(field,&QLineEdit::textChanged,this,[this,apply,list]{
            apply->setEnabled(false);list->clear();cities_.clear();list->setEnabled(false);
        });
        connect(find,&QPushButton::clicked,this,[this,field,find,list,apply,status]{
            const auto name=field->text().simplified();
            if(name.size()<2){status->setText(QStringLiteral("请至少输入两个字。"));return;}
            find->setEnabled(false);field->setReadOnly(true);list->clear();list->setEnabled(false);
            apply->setEnabled(false);status->setText(QStringLiteral("正在查询…"));
            lookup_.search(name,[this,field,find,list,apply,status](QVector<City> hits,bool ok){
                find->setEnabled(true);field->setReadOnly(false);cities_=std::move(hits);
                if(cities_.isEmpty()){
                    status->setText(ok?QStringLiteral("未找到匹配的城市，可尝试拼音。"):QStringLiteral("查询失败，请稍后重试。"));return;
                }
                for(const auto& hit:cities_)list->addItem(hit.name);
                list->setCurrentIndex(0);list->setEnabled(true);apply->setEnabled(true);
                status->setText(QStringLiteral("确认城市后点击应用。"));
            });
        });
        connect(apply,&QPushButton::clicked,this,[this,save=std::move(save),list,status]{
            const auto idx=list->currentIndex();if(idx<0||idx>=cities_.size())return;
            QString detail;
            if(save(cities_.at(idx),&detail))accept();
            else status->setText(detail.isEmpty()?QStringLiteral("设置尚未保存，请稍后再试。"):detail);
        });
        aero_ela::setup(this,{490,395});
        find->setAutoDefault(true);find->setDefault(true);field->setFocus();
    }
protected:
    void done(int result)override{lookup_.stop();aero_ela::Dialog::done(result);}
};
} // namespace glass_widgets
