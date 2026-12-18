#include "switch_service.hpp"

#include <fstream>

#include "read_tree_service.hpp"
#include "repository.hpp"
#include "status_service.hpp"
#include "tree_snapshot_service.hpp"
#include "work_tree_service.hpp"
#include "work_tree_safety.hpp"
#include "object/commit.hpp"
#include "object/tree.hpp"
#include "utility/temp_file_guard.hpp"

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
