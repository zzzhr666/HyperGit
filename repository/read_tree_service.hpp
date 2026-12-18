#pragma once

#include <span>
#include <filesystem>

#include "object/tree.hpp"

namespace hyper {
    class ObjectId;
    struct Repository;
    std::optional<FileMode> snapshot_mode_to_file_mode(TreeEntryMode mode);

    bool replace_index_from_tree(const Repository& repository, const ObjectId& root_tree, std::span<const std::filesystem::path> paths);
}
