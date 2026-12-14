#pragma once
#include <string_view>

namespace hyper {
    struct Repository;

    bool switch_branch(const Repository& repository, std::string_view name);

    bool create_and_switch_branch(const Repository& repository, std::string_view name);
}
