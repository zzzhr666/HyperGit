#pragma once

#include <span>
#include <filesystem>

namespace hyper {
    class ObjectId;
    struct Repository;

    bool replace_index_from_tree(const Repository& repository, const ObjectId& root_tree, std::span<const std::filesystem::path> paths);
}
