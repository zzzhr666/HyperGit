#include "tree_snapshot_service.hpp"

#include <algorithm>

namespace {
    bool parse_tree(const hyper::ObjectStore& object_store, const hyper::ObjectId& current_tree,
                    const std::filesystem::path& current_prefix,
                    std::vector<hyper::TreeSnapshotEntry>& entries) {
        const auto tree_opt = hyper::read_tree(object_store, current_tree);
        if (!tree_opt.has_value()) {
            return false;
        }
        for (const auto& tree = tree_opt.value(); const auto& [mode, name, object_id] : tree.entries()) {
            if (mode != hyper::TreeEntryMode::Directory) {
                entries.emplace_back(current_prefix / name, mode, object_id);
                continue;
            }
            if (!parse_tree(object_store, object_id, current_prefix / name, entries)) {
                return false;
            }
        }
        return true;
    }
}


std::optional<std::vector<hyper::TreeSnapshotEntry>> hyper::read_tree_snapshot(const ObjectStore& object_store, const ObjectId& root_tree) {
    std::vector<TreeSnapshotEntry> entries;
    if (!parse_tree(object_store, root_tree, {}, entries)) {
        return std::nullopt;
    }
    std::ranges::sort(entries, {}, &TreeSnapshotEntry::path);
    return entries;
}
