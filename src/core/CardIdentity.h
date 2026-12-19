#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace card_identity {
using Id = std::string;
using Owner = std::optional<Id>; // nullopt is the desktop
inline constexpr std::size_t MaxCards = 32;

inline constexpr bool validNewId(std::string_view id) noexcept {
    if (id.size() != 41 || id.substr(0,5) != "card-") return false;
    id.remove_prefix(5);
    for (std::size_t i = 0; i < id.size(); ++i) {
        const char c = id[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

inline constexpr bool validId(std::string_view id) noexcept {
    return id == "grid-1" || id == "files-1" || validNewId(id);
}
} // namespace card_identity
