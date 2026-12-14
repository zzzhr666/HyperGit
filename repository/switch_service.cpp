#include "switch_service.hpp"

#include <fstream>
#include <unordered_set>

#include "read_tree_service.hpp"
#include "repository.hpp"
#include "status_service.hpp"
#include "tree_snapshot_service.hpp"
#include "work_tree_service.hpp"
#include "object/commit.hpp"
#include "object/tree.hpp"
#include "utility/temp_file_guard.hpp"

namespace {
    bool is_repository_clean(const hyper::Repository& repository) {
        if (const auto work_tree_changes = hyper::read_work_tree_changes(repository); !work_tree_changes.has_value() || !work_tree_changes.value().empty()) {
            return false;
        }
        if (const auto index_change = hyper::read_index_change_from_HEAD(repository); !index_change.has_value() || !index_change.value().empty()) {
            return false;
        }
        return true;
    }

    bool has_untracked_conflict(const std::span<const hyper::TreeSnapshotEntry> target_entries, std::span<const std::filesystem::path> untracked_paths) {
        std::unordered_set<std::filesystem::path> target_files;
        std::unordered_set<std::filesystem::path> target_directory;
        for (const auto& entry : target_entries) {
            target_files.emplace(entry.path);
            auto parent = entry.path.parent_path();
            while (!parent.empty()) {
                target_directory.emplace(parent);
                parent = parent.parent_path();
            }
        }

        for (const auto& untracked_path : untracked_paths) {
            if (target_files.contains(untracked_path)) {
                return true;
            }
            if (target_directory.contains(untracked_path)) {
                return true;
            }
            auto parent = untracked_path.parent_path();
            while (!parent.empty()) {
                if (target_files.contains(parent)) {
                    return true;
                }
                parent = parent.parent_path();
            }
        }
        return false;
    }
}

bool hyper::switch_branch(const Repository& repository, std::string_view name) {
    const auto ref_path = std::filesystem::path("refs") / "heads" / name;
    const auto ref_val = repository.references().read(ref_path);
    if (!ref_val.has_value() || !ref_val.value().object_id.has_value()) {
        return false;
    }
    auto obj_id = ref_val.value().object_id.value();
    auto commit_opt = read_commit(repository.objects(), obj_id);
    if (!commit_opt.has_value()) {
        return false;
    }
    const auto& target_commit = commit_opt.value();
    auto head_opt = repository.references().read_head();
    if (!head_opt.has_value()) {
        return false;
    }
    auto head_commit = repository.references().read(head_opt.value());
    if (!head_commit.has_value() || !head_commit.value().object_id.has_value()) {
        return false;
    }
    if (head_commit.value().object_id.value() == obj_id) {
        return repository.references().write_head(ref_path);
    }
    if (!is_repository_clean(repository)) {
        return false;
    }
    const auto tree_opt = read_tree_snapshot(repository.objects(), target_commit.tree);
    if (!tree_opt.has_value()) {
        return false;
    }
    const auto& snapshots = tree_opt.value();
    const auto untracked_files = read_untracked_files(repository);
    if (!untracked_files.has_value() || has_untracked_conflict(snapshots, untracked_files.value())) {
        return false;
    }
    auto index = repository.index().read();
    if (!index.has_value()) {
        return false;
    }
    const auto& index_entries = index.value().entries;

    if (!replace_work_tree_from_snapshot(repository, index_entries, snapshots)) {
        return false;
    }

    if (!replace_index_from_tree(repository, target_commit.tree, {})) {
        return false;
    }
    return repository.references().write_head(ref_path);
}

bool hyper::create_and_switch_branch(const Repository& repository, std::string_view name) {
    const auto ref_path = std::filesystem::path("refs") / "heads" / name;
    const auto ref_val = repository.references().read(ref_path);
    if (!ref_val.has_value() || ref_val.value().object_id.has_value()) {
        return false;
    }
    auto head_opt = repository.references().read_head();
    if (!head_opt.has_value()) {
        return false;
    }
    auto head_ref = repository.references().read(head_opt.value());
    if (!head_ref.has_value()) {
        return false;
    }
    if (const auto& [commit_id] = head_ref.value(); commit_id.has_value()) {
        if (!repository.references().update(ref_path, commit_id.value())) {
            return false;
        }
    }
    return repository.references().write_head(ref_path);
}
