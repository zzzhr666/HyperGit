#include "work_tree_safety.hpp"

#include <unordered_set>

#include "repository.hpp"
#include "status_service.hpp"

bool hyper::is_repository_clean(const Repository& repository) {
    if (const auto work_tree_changes = read_work_tree_changes(repository);
        !work_tree_changes.has_value() || !work_tree_changes->empty()) {
        return false;
    }
    const auto index_changes = read_index_change_from_HEAD(repository);
    return index_changes.has_value() && index_changes->empty();
}

bool hyper::has_untracked_conflict(const std::span<const TreeSnapshotEntry> target_entries, const std::span<const std::filesystem::path> untracked_paths) {
    std::unordered_set<std::filesystem::path> target_files;
    std::unordered_set<std::filesystem::path> target_directories;
    for (const auto& entry : target_entries) {
        target_files.emplace(entry.path);
        for (auto parent = entry.path.parent_path(); !parent.empty();
             parent = parent.parent_path()) {
            target_directories.emplace(parent);
        }
    }

    for (const auto& untracked_path : untracked_paths) {
        if (target_files.contains(untracked_path) ||
            target_directories.contains(untracked_path)) {
            return true;
        }
        for (auto parent = untracked_path.parent_path(); !parent.empty();
             parent = parent.parent_path()) {
            if (target_files.contains(parent)) {
                return true;
            }
        }
    }
    return false;
}
