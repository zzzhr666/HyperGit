#include "glob.hpp"

#include <optional>

bool hyper::matches_glob(std::string_view pattern, std::string_view text) {
    std::size_t index_p{};
    std::size_t index_t{};
    std::size_t text_after_star{};
    std::optional<std::size_t> star_index{};

    while (index_t < text.size()) {
        if (index_p < pattern.size()) {
            const auto p = pattern[index_p];
            const auto t = text[index_t];
            if (p == t || p == '?' && t != '/') {
                ++index_p, ++index_t;
                continue;
            }
            if (p == '*') {
                star_index = index_p;
                text_after_star = index_t;
                ++index_p;
                continue;
            }
        }
        if (!star_index.has_value()) {
            return false;
        }
        if (text_after_star >= text.size() || text[text_after_star] == '/') {
            return false;
        }
        index_t = ++text_after_star;
        index_p = star_index.value() + 1;
    }
    while (index_p < pattern.size() && pattern[index_p] == '*') {
        ++index_p;
    }
    return index_p == pattern.size();
}
