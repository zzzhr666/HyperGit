#include "tree_merge_service.hpp"

#include <unordered_map>

namespace {
    void update_min_path(std::optional<std::filesystem::path>& min_path, const std::filesystem::path& new_path) {
        if (min_path.has_value()) {
            min_path = std::min(min_path.value(), new_path);
        } else {
            min_path = new_path;
        }
    }

    bool is_same_entry(const hyper::TreeSnapshotEntry* lhs, const hyper::TreeSnapshotEntry* rhs) {
        if (lhs && rhs) {
            return *lhs == *rhs;
        }
        return lhs == rhs;
    }
}

std::vector<hyper::TreeMergeDecision> hyper::merge_tree_snapshots(const std::span<const TreeSnapshotEntry> base, const std::span<const TreeSnapshotEntry> ours,
                                                                  const std::span<const TreeSnapshotEntry> theirs) {
    std::array<std::size_t, 3> index{};
    const std::size_t& base_index = index[0];
    const std::size_t& theirs_index = index[1];
    const std::size_t& ours_index = index[2];
    std::array<const TreeSnapshotEntry*, 3> entries{};
    auto& base_entry = entries[0];
    auto& theirs_entry = entries[1];
    auto& ours_entry = entries[2];
    std::vector<TreeMergeDecision> decisions;
    while (base_index < base.size() || theirs_index < theirs.size() || ours_index < ours.size()) {
        std::optional<std::filesystem::path> min_path;
        entries.fill(nullptr);
        if (base_index < base.size()) {
            base_entry = &base[base_index];
            update_min_path(min_path, base_entry->path);
        }
        if (ours_index < ours.size()) {
            ours_entry = &ours[ours_index];
            update_min_path(min_path, ours_entry->path);
        }
        if (theirs_index < theirs.size()) {
            theirs_entry = &theirs[theirs_index];
            update_min_path(min_path, theirs_entry->path);
        }
        const auto& current_path = min_path.value();
        for (std::size_t i = 0; i < 3; ++i) {
            if (entries[i] == nullptr) {
                continue;
            }
            //只要在循环内min_path不可能没有值
            if (current_path != entries[i]->path) {
                entries[i] = nullptr;
            } else {
                ++index[i];
            }
        }
        if (is_same_entry(ours_entry, theirs_entry)) {
            decisions.emplace_back(current_path, TreeMergeResolution::Unchanged, ours_entry ? std::make_optional(*ours_entry) : std::nullopt);
            continue;
        }
        if (is_same_entry(ours_entry, base_entry)) {
            decisions.emplace_back(current_path, TreeMergeResolution::TakeTheirs, theirs_entry ? std::make_optional(*theirs_entry) : std::nullopt);
            continue;
        }
        if (is_same_entry(theirs_entry, base_entry)) {
            decisions.emplace_back(current_path, TreeMergeResolution::TakeOurs, ours_entry ? std::make_optional(*ours_entry) : std::nullopt);
            continue;
        }
        decisions.emplace_back(current_path, TreeMergeResolution::Conflict);
    }

    std::unordered_map<std::filesystem::path, std::size_t> result_indices;
    for (std::size_t i = 0; i < decisions.size(); ++i) {
        const auto& [path, resolution, result] = decisions[i];
        if (resolution == TreeMergeResolution::Conflict || !result.has_value()) {
            continue;
        }
        result_indices.emplace(path.generic_string(), i);
    }

    for (const auto& [path,i] : result_indices) {
        for (auto parent = path.parent_path(); !parent.empty(); parent = parent.parent_path()) {
            const auto parent_it = result_indices.find(parent);
            if (parent_it == result_indices.end()) {
                continue;
            }
            decisions[i].resolution = TreeMergeResolution::Conflict;
            decisions[i].result.reset();
            decisions[parent_it->second].resolution = TreeMergeResolution::Conflict;
            decisions[parent_it->second].result.reset();
        }
    }
    return decisions;
}
