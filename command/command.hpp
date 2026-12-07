#pragma once
#include <span>
#include <string_view>

namespace hyper::command {
    int dispatch(std::string_view command, std::span<const std::string_view> args);
}
