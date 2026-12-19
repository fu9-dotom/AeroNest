#pragma once

#include "CardAppearance.h"
#include "NativeLayoutStore.h"
#include "DesktopPositionProtocol.h"
#include <QByteArrayView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QFile>
#include <QFileInfo>
#include <exception>
#include <optional>
#include <utility>
#include <vector>

namespace native_card_ui {
class AppearanceStore {
public:
    struct LoadResult {
        card_appearance::SettingsMap settings=card_appearance::defaults();
        QString error;
        bool missing=false;
        bool loaded=false;
    };
    static constexpr qint64 MaxBytes=16*1024;

    static QString pathForConfig(const QString& config) {
        QString absolute,error;
        if(!native_layout::detail::checkedPath(config,&absolute,&error))return {};
        const QFileInfo file(absolute);
        const QString path=file.dir().filePath(file.completeBaseName()+QStringLiteral(".appearance.json"));
        QString checked;
        return native_layout::detail::checkedPath(path,&checked,&error)?checked:QString{};
    }

    static LoadResult load(const QString& path) {
        LoadResult result;
        if (const auto bytes=readBytes(path,result))
            decodeLegacy(*bytes,result);
        return result;
    }

    static LoadResult load(const QString& path,const card_appearance::Catalog& catalog) {
        LoadResult result;
        if (!card_appearance::validCatalog(catalog)) {
            result.settings.clear();
            result.error=QStringLiteral("Invalid appearance catalog");
            return result;
        }
        result.settings=card_appearance::defaults(catalog);
        const auto bytes=readBytes(path,result);
        if (!bytes) return result;
        try {
            QByteArrayView rawVersion, rawCards;
            int envelopeFields=0;
            visitObjectValues(*bytes,[&](const QString& key,QByteArrayView value) {
                ++envelopeFields;
                if (key==u"version") rawVersion=value;
                else if (key==u"cards") rawCards=value;
            });
            // Convert only the version token here; the card map has had its
            // syntax checked, not its numbers converted to Qt values.
            const auto tag=QJsonDocument::fromJson(QByteArray("[")+rawVersion.toByteArray()+']').array();
            if (!tag.isEmpty()&&tag.first().toInt()==3) {
                if (envelopeFields!=2||rawCards.isEmpty()||rawCards.front()!='{')
                    result.error=QStringLiteral("Expected appearance schema version 3");
                else
                    decodeDynamic(rawCards,catalog,result);
                return result;
            }
        } catch (const std::exception& failure) {
            result.error=QStringLiteral("Invalid appearance JSON: %1").arg(QString::fromUtf8(failure.what()));
            return result;
        }

        // Keep v1/v2 all-or-nothing. Only legacy IDs of the original kind
        // can inherit these untyped historical records.
        LoadResult legacy;
        decodeLegacy(*bytes,legacy);
        result.loaded=legacy.loaded;
        result.error=std::move(legacy.error);
        if (result.loaded) {
            const auto grid=QStringLiteral("grid-1"), files=QStringLiteral("files-1");
            if (catalog.value(grid)==u"grid") result.settings[grid]=legacy.settings.value(grid);
            if (catalog.value(files)==u"files") result.settings[files]=legacy.settings.value(files);
        }
        return result;
    }

    static bool save(const QString& path,const card_appearance::SettingsMap& settings,QString* error=nullptr) {
        if(!card_appearance::valid(settings))return fail(error,QStringLiteral("Invalid appearance settings"));
        QString absolute,problem;
        if(!native_layout::detail::checkedPath(path,&absolute,&problem))return fail(error,problem);
        QJsonObject cards;
        for(auto it=settings.cbegin();it!=settings.cend();++it)
            cards[it.key()]=encodeCard(it.value(),it.key()==u"files-1");
        return writeFile(absolute,2,cards,error);
    }

    static bool save(const QString& path,const card_appearance::SettingsMap& settings,
                     const card_appearance::Catalog& catalog,QString* error=nullptr) {
        if (!card_appearance::valid(settings,catalog)) return fail(error,QStringLiteral("Invalid appearance settings"));
        QString absolute,problem;
        if (!native_layout::detail::checkedPath(path,&absolute,&problem)) return fail(error,problem);
        QJsonObject cards;
        for (auto it=catalog.cbegin();it!=catalog.cend();++it) {
            auto card=encodeCard(settings.value(it.key()),card_appearance::supportsFileFont(it.value()));
            card[QStringLiteral("kind")]=it.value();
            cards[it.key()]=card;
        }
        return writeFile(absolute,3,cards,error);
    }

private:
    static std::optional<QByteArray> readBytes(const QString& path,LoadResult& result) {
        const auto invalid=[&](const QString& error)->std::optional<QByteArray>{result.error=error;return std::nullopt;};
        QString absolute,error;
        if(!native_layout::detail::checkedPath(path,&absolute,&error))return invalid(error);
        QFile file(absolute);
        if(!file.exists()){result.missing=true;return std::nullopt;}
        if(!file.open(QIODevice::ReadOnly))return invalid(QStringLiteral("Could not open appearance settings: %1").arg(file.errorString()));
        if(file.size()<0||file.size()>MaxBytes)return invalid(QStringLiteral("Appearance settings exceed 16 KiB"));
        auto bytes=file.read(MaxBytes+1);
        if(file.error()!=QFileDevice::NoError||bytes.size()>MaxBytes)
            return invalid(QStringLiteral("Could not read complete appearance settings"));
        return bytes;
    }

    static QString strictJsonProblem(QByteArrayView bytes) {
        try {
            const auto raw=bytes.toByteArray().toStdString();
            desktop_position_protocol::Parser(raw).validate();
        } catch(const std::exception& failure) {
            return QStringLiteral("Invalid appearance JSON: %1").arg(QString::fromUtf8(failure.what()));
        }
        return {};
    }

    static QString decodeValues(const QJsonObject& card,bool knownFields,bool hasFont,card_appearance::Settings& decoded) {
        int transparency=0, fileFontSize=card_appearance::DefaultFileFontSize;
        if(!knownFields||
           !native_layout::detail::integer(card.value(QStringLiteral("transparency")),card_appearance::MinTransparency,
                                           card_appearance::MaxTransparency,&transparency)||
           !card.value(QStringLiteral("color")).isString())return QStringLiteral("Invalid appearance card fields");
        if(hasFont&&!native_layout::detail::integer(card.value(QStringLiteral("fileFontSize")),card_appearance::MinFileFontSize,
                                                   card_appearance::MaxFileFontSize,&fileFontSize))
            return QStringLiteral("File font size must be an integer from 12 to 24");
        static const QRegularExpression hex(QStringLiteral("\\A#[0-9A-Fa-f]{6}\\z"));
        const auto text=card.value(QStringLiteral("color")).toString();
        if(!hex.match(text).hasMatch())return QStringLiteral("Appearance color must be #RRGGBB");
        const card_appearance::Settings parsed{transparency,QColor(text),fileFontSize};
        if(!card_appearance::valid(parsed))return QStringLiteral("Invalid appearance values");
        decoded=parsed;
        return {};
    }

    static void decodeLegacy(const QByteArray& bytes,LoadResult& result) {
        const auto strictError=strictJsonProblem(bytes);
        if (!strictError.isEmpty()) { result.error=strictError;return; }
        QJsonParseError parse;
        const auto document=QJsonDocument::fromJson(bytes,&parse);
        if(parse.error!=QJsonParseError::NoError||!document.isObject()) {
            result.error=QStringLiteral("Invalid appearance settings JSON");return;
        }
        const auto root=document.object();int version=0;
        if(!native_layout::detail::fields(root,{QStringLiteral("version"),QStringLiteral("cards")})||
           !native_layout::detail::integer(root.value(QStringLiteral("version")),1,2,&version)||
           !root.value(QStringLiteral("cards")).isObject()) {
            result.error=QStringLiteral("Expected appearance schema version 1 or 2");return;
        }
        const auto cards=root.value(QStringLiteral("cards")).toObject();
        if(!native_layout::detail::fields(cards,{QStringLiteral("grid-1"),QStringLiteral("files-1")})) {
            result.error=QStringLiteral("Appearance settings require exactly the two known cards");return;
        }
        auto settings=card_appearance::defaults();
        for(auto it=settings.begin();it!=settings.end();++it) {
            const auto value=cards.value(it.key());
            if(!value.isObject()) { result.error=QStringLiteral("Invalid appearance card object");return; }
            const auto card=value.toObject();
            const bool hasFont=version==2&&it.key()==u"files-1";
            const bool knownFields=hasFont?
                native_layout::detail::fields(card,{QStringLiteral("transparency"),QStringLiteral("color"),QStringLiteral("fileFontSize")}):
                native_layout::detail::fields(card,{QStringLiteral("transparency"),QStringLiteral("color")});
            result.error=decodeValues(card,knownFields,hasFont,it.value());
            if(!result.error.isEmpty())return;
        }
        result.settings=std::move(settings);result.loaded=true;
    }

    // Appearance has a 16 KiB input bound, not the native protocol depth
    // limit. Consume containers iteratively with at most one byte of stack
    // state per opening token. Delegate scalar/quoted token grammar to Parser.
    static void skipAppearanceValue(desktop_position_protocol::Parser& parser) {
        std::vector<char> closers;
        const auto beginMember=[&] {
            parser.string();
            parser.expect(':');
        };
        for (;;) {
            if (parser.take('{')) {
                if (!parser.take('}')) {
                    closers.push_back('}');
                    beginMember();
                    continue;
                }
            } else if (parser.take('[')) {
                if (!parser.take(']')) {
                    closers.push_back(']');
                    continue;
                }
            } else {
                parser.skip(); // Only scalar tokens reach the native parser.
            }

            while (!closers.empty()&&parser.take(closers.back())) closers.pop_back();
            if (closers.empty()) return;
            parser.expect(',');
            if (closers.back()=='}') beginMember();
        }
    }

    // The existing JSON grammar checks every byte, without converting number
    // tokens. Duplicates are addressed separately for the envelope, current
    // IDs and their schema; duplicate fields in unknown records are opaque.
    template<class Visitor>
    static void visitObjectValues(QByteArrayView json,Visitor visit) {
        using desktop_position_protocol::Parser;
        const auto raw=json.toByteArray().toStdString();
        Parser parser(raw);
        parser.expect('{');
        if (!parser.take('}')) {
            for (;;) {
                const auto key=parser.string();
                parser.expect(':');
                parser.ws();
                const auto start=static_cast<qsizetype>(parser.offset());
                skipAppearanceValue(parser);
                const auto size=static_cast<qsizetype>(parser.offset())-start;
                visit(QString::fromUtf8(key.data(),static_cast<qsizetype>(key.size())),json.sliced(start,size));
                if (parser.take('}')) break;
                parser.expect(',');
            }
        }
        parser.ws();
        desktop_position_protocol::need(parser.offset()==raw.size(),"JSON_TRAILING_DATA");
    }

    static void decodeDynamic(QByteArrayView rawCards,const card_appearance::Catalog& catalog,LoadResult& result) {
        QMap<QString,QByteArrayView> known;
        visitObjectValues(rawCards,[&](const QString& id,QByteArrayView value) {
            if (!catalog.contains(id)) return;
            // A repeated current ID makes that ID's record ambiguous.
            known.insert(id,known.contains(id)?QByteArrayView{}:value);
        });

        const auto kindKey=QStringLiteral("kind");
        QStringList invalid;
        for (auto it=known.cbegin();it!=known.cend();++it) {
            const auto id=it.key();
            if (it.value().isEmpty()||!strictJsonProblem(it.value()).isEmpty()) {
                invalid.append(id);continue;
            }
            const auto document=QJsonDocument::fromJson(it.value().toByteArray());
            if (!document.isObject()) {
                invalid.append(id);continue;
            }
            const auto card=document.object();
            const auto kind=catalog.value(id);
            const bool hasFont=card_appearance::supportsFileFont(kind);
            const bool knownFields=hasFont?
                native_layout::detail::fields(card,{kindKey,QStringLiteral("transparency"),QStringLiteral("color"),QStringLiteral("fileFontSize")}):
                native_layout::detail::fields(card,{kindKey,QStringLiteral("transparency"),QStringLiteral("color")});
            if (card.value(kindKey).toString()!=kind||
                !decodeValues(card,knownFields,hasFont,result.settings[id]).isEmpty())
                invalid.append(id);
        }
        if (!invalid.isEmpty())
            result.error=QStringLiteral("Invalid appearance records (defaulted): %1").arg(invalid.join(u", "));
        result.loaded=true;
    }

    static QJsonObject encodeCard(const card_appearance::Settings& value,bool hasFont) {
        QJsonObject card{{QStringLiteral("transparency"),value.transparency},
                         {QStringLiteral("color"),value.color.name(QColor::HexRgb).toUpper()}};
        if (hasFont) card[QStringLiteral("fileFontSize")]=value.fileFontSize;
        return card;
    }
    static bool fail(QString* error,const QString& message) {
        if(error)*error=message;
        return false;
    }
    static bool writeFile(const QString& absolute,int version,const QJsonObject& cards,QString* error) {
        const auto bytes=QJsonDocument(QJsonObject{{QStringLiteral("version"),version},{QStringLiteral("cards"),cards}})
                             .toJson(QJsonDocument::Compact);
        if(bytes.size()>MaxBytes)return fail(error,QStringLiteral("Appearance settings exceed 16 KiB"));
        QSaveFile file(absolute);file.setDirectWriteFallback(false);
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit())
            return fail(error,QStringLiteral("Could not atomically save appearance settings: %1").arg(file.errorString()));
        if(error)error->clear();
        return true;
    }
};
}