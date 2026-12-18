#pragma once
#include <filesystem>
#include <optional>
#include <vector>

#include "object/object_id.hpp"
#include "object/tree.hpp"


namespace hyper {
    struct TreeSnapshotEntry {
        std::filesystem::path path;
        TreeEntryMode mode;
        ObjectId object_id;
        auto operator<=>(const TreeSnapshotEntry&) const = default;
    };

    std::optional<std::vector<TreeSnapshotEntry>> read_tree_snapshot(const ObjectStore& object_store, const ObjectId& root_tree);
}
