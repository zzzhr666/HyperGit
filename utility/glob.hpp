#pragma once
#include <string_view>

namespace hyper {
    bool matches_glob(std::string_view pattern, std::string_view text);
}
