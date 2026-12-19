#pragma once

#include <QString>
#include <utility>

namespace card_name {
inline constexpr qsizetype MaxUnits = 256;

inline bool normalize(const QString& raw, QString* normalized, QString* error) {
    for (const QChar ch : raw) {
        const auto category = ch.category();
        if (category == QChar::Other_Control || category == QChar::Separator_Line ||
            category == QChar::Separator_Paragraph) {
            if (error) *error = QStringLiteral("卡片名称不能包含控制字符或换行。");
            return false;
        }
    }
    if (!raw.isValidUtf16()) {
        if (error) *error = QStringLiteral("卡片名称包含无效字符。");
        return false;
    }
    auto trimmed = raw.trimmed();
    if (trimmed.size() > MaxUnits) {
        if (error) *error = QStringLiteral("卡片名称最多可包含 256 个 UTF-16 代码单元。");
        return false;
    }
    if (error) error->clear();
    if (normalized) *normalized = std::move(trimmed);
    return true;
}
} // namespace card_name
