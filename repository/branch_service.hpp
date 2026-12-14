#pragma once
#include <string_view>

namespace hyper {
    struct Repository;
    bool create_branch(const Repository& repository, std::string_view name);
}
