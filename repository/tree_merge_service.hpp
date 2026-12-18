#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>

#include "tree_snapshot_service.hpp"

namespace hyper {
    enum class TreeMergeResolution : std::uint8_t {
        Unchanged,
        TakeOurs,
        TakeTheirs,
        Conflict,
    };

    struct TreeMergeDecision {
        std::filesystem::path path;
        TreeMergeResolution resolution;
        std::optional<TreeSnapshotEntry> result;
    };

    std::vector<TreeMergeDecision> merge_tree_snapshots(std::span<const TreeSnapshotEntry> base,std::span<const TreeSnapshotEntry>ours,std::span<const TreeSnapshotEntry>theirs);
}
