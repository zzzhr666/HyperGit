#include "merge_service.hpp"

#include "merge_analysis_service.hpp"
#include "merge_state_service.hpp"
#include "read_tree_service.hpp"
#include "repository.hpp"
#include "status_service.hpp"
#include "tree_merge_service.hpp"
#include "work_tree_safety.hpp"
#include "work_tree_service.hpp"
#include "object/commit.hpp"

hyper::MergeResult hyper::merge_into_current_branch(const Repository& repository, const ObjectId& target) {
    const auto current_branch = repository.references().read_head();
    if (!current_branch.has_value()) {
        return MergeResult::Failed;
    }
    auto head_opt = repository.references().read(current_branch.value());
    if (!head_opt.has_value()) {
        return MergeResult::Failed;
    }
    auto& [commit] = head_opt.value();
    const bool is_unborn_branch = !commit.has_value();
    auto merge_kind = MergeAnalysisKind::FastForward;
    std::optional<ObjectId> merge_base = std::nullopt;
    if (!is_unborn_branch) {
        const auto analysis = analyze_merge(repository.objects(), commit.value(), target);
        if (!analysis.has_value()) {
            return MergeResult::Failed;
        }
        merge_kind = analysis.value().kind;
        merge_base = analysis.value().merge_base;
    }

    switch (merge_kind) {
    case MergeAnalysisKind::AlreadyUpToDate:
        return MergeResult::AlreadyUpToDate;
    case MergeAnalysisKind::FastForward: {
        const auto target_commit = read_commit(repository.objects(), target);
        if (!target_commit.has_value() || !is_repository_clean(repository)) {
            return MergeResult::Failed;
        }
        const auto tree_snapshot = read_tree_snapshot(repository.objects(), target_commit.value().tree);
        if (!tree_snapshot.has_value()) {
            return MergeResult::Failed;
        }
        if (const auto untracked_files = read_untracked_files(repository);
            !untracked_files.has_value() || has_untracked_conflict(tree_snapshot.value(), untracked_files.value())) {
            return MergeResult::Failed;
        }

        std::vector<CacheEntry> current_entries;
        if (!is_unborn_branch) {
            auto index = repository.index().read();
            if (!index.has_value()) {
                return MergeResult::Failed;
            }
            current_entries = std::move(index.value().entries);
        }
        if (!replace_work_tree_from_snapshot(repository, current_entries, tree_snapshot.value())) {
            return MergeResult::Failed;
        }
        if (!replace_index_from_tree(repository, target_commit.value().tree, {})) {
            return MergeResult::Failed;
        }
        return repository.references().update(current_branch.value(), target) ? MergeResult::FastForward : MergeResult::Failed;
    }
    case MergeAnalysisKind::ThreeWayMerge: {
        if (!merge_base.has_value()) {
            return MergeResult::Failed;
        }
        const auto& base = merge_base.value();
        const auto base_commit = read_commit(repository.objects(), base);
        if (!base_commit.has_value()) {
            return MergeResult::Failed;
        }
        auto ours_commit = read_commit(repository.objects(), commit.value());
        if (!ours_commit.has_value()) {
            return MergeResult::Failed;
        }
        auto theirs_commit = read_commit(repository.objects(), target);
        if (!theirs_commit.has_value()) {
            return MergeResult::Failed;
        }
        const auto base_entries = read_tree_snapshot(repository.objects(), base_commit->tree);
        if (!base_entries.has_value()) {
            return MergeResult::Failed;
        }
        const auto ours_entries = read_tree_snapshot(repository.objects(), ours_commit->tree);
        if (!ours_entries.has_value()) {
            return MergeResult::Failed;
        }
        const auto theirs_entries = read_tree_snapshot(repository.objects(), theirs_commit->tree);
        if (!theirs_entries.has_value()) {
            return MergeResult::Failed;
        }
        auto decisions = merge_tree_snapshots(base_entries.value(), ours_entries.value(), theirs_entries.value());
        bool has_conflicts = false;
        std::vector<TreeSnapshotEntry> merged_entries;
        merged_entries.reserve(decisions.size());
        for (auto& [path,resolution,result] : decisions) {
            if (resolution == TreeMergeResolution::Conflict) {
                has_conflicts = true;
                continue;
            }
            if (!result.has_value()) {
                continue;
            }
            merged_entries.emplace_back(std::move(path), result->mode, std::move(result->object_id));
        }
        if (has_conflicts) {
            return MergeResult::ThreeWayMergeRequired;
        }
        if (!is_repository_clean(repository)) {
            return MergeResult::Failed;
        }
        if (const auto untracked_files = read_untracked_files(repository);
            !untracked_files.has_value() || has_untracked_conflict(merged_entries, untracked_files.value())) {
            return MergeResult::Failed;
        }
        auto index_opt = repository.index().read();
        if (!index_opt.has_value()) {
            return MergeResult::Failed;
        }
        const auto& index_entries = index_opt.value().entries;
        if (!replace_work_tree_from_snapshot(repository, index_entries, merged_entries)) {
            return MergeResult::Failed;
        }
        std::vector<CacheEntry> cache_entries;
        cache_entries.reserve(merged_entries.size());
        for (const auto& [path,mode,obj_id] : merged_entries) {
            const auto file_mode = snapshot_mode_to_file_mode(mode);
            if (!file_mode.has_value()) {
                return MergeResult::Failed;
            }
            cache_entries.emplace_back(0, 0, file_mode.value(), obj_id.data(), path);
        }
        if (!repository.index().replace(cache_entries)) {
            return MergeResult::Failed;
        }
        if (!write_merge_head(repository, target)) {
            return MergeResult::Failed;
        }
        return MergeResult::ThreeWayMergePrepared;
    }
    case MergeAnalysisKind::UnrelatedHistories:
        //todo
        return MergeResult::UnrelatedHistory;
    case MergeAnalysisKind::MultipleMergeBases:
        //todo
        return MergeResult::MultipleMergeBase;
    default:
        return MergeResult::Failed;
    }
}
