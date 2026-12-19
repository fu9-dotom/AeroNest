#pragma once

#include <QCollator>
#include <QLocale>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>

namespace productivity {

enum class SortKey { Name, Type };

struct SortEntry {
    QString itemId, name, extension;
    bool isDirectory = false;
};

inline QStringList orderedItems(const QVector<SortEntry>& items, SortKey key) {
    auto sorted = items;
    if (key == SortKey::Type) {
        for (auto& item : sorted)
            item.extension = item.extension.toCaseFolded();
    }

    QCollator collator(QLocale(QLocale::Chinese, QLocale::China));
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::stable_sort(sorted.begin(), sorted.end(), [&](const SortEntry& a, const SortEntry& b) {
        if (key == SortKey::Type) {
            if (a.isDirectory != b.isDirectory)
                return a.isDirectory;
            if (!a.isDirectory) {
                const int typeOrder = collator.compare(a.extension, b.extension);
                if (typeOrder != 0)
                    return typeOrder < 0;
            }
        }
        return collator.compare(a.name, b.name) < 0;
    });

    QStringList ordered;
    ordered.reserve(sorted.size());
    for (const auto& item : sorted)
        ordered.append(item.itemId);
    return ordered;
}

} // namespace productivity