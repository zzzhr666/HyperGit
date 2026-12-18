#pragma once

#include <filesystem>
#include <span>

#include "tree_snapshot_service.hpp"

namespace hyper {
    struct Repository;

    bool is_repository_clean(const Repository& repository);

    bool has_untracked_conflict(std::span<const TreeSnapshotEntry> target_entries, std::span<const std::filesystem::path> untracked_paths);
}
