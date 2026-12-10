#include "status_service.hpp"

#include <algorithm>

#include "repository.hpp"
#include "tree_snapshot_service.hpp"
#include "object/blob.hpp"
#include "object/commit.hpp"

namespace {
    std::vector<hyper::IndexChange> handle_unborn_HEAD(std::vector<hyper::CacheEntry>& index_entries) {
        if (index_entries.empty()) {
            return {};
        }
        std::vector<hyper::IndexChange> changes;
        changes.reserve(index_entries.size());
        for (auto& entry : index_entries) {
            changes.emplace_back(std::move(entry.path), hyper::IndexChangeKind::Added);
        }
        return changes;
    }

    bool is_same_mode(hyper::FileMode index_mode, hyper::TreeEntryMode snapshot_mode) {
        return (index_mode == hyper::FileMode::Executable && snapshot_mode == hyper::TreeEntryMode::ExecutableBlob) ||
            (index_mode == hyper::FileMode::Regular && snapshot_mode == hyper::TreeEntryMode::RegularBlob);
    }

    bool has_difference(const hyper::CacheEntry& index_entry, const hyper::TreeSnapshotEntry& head_entry) {
        return !is_same_mode(index_entry.mode, head_entry.mode) || hyper::ObjectId::from_digest(index_entry.obj_id) != head_entry.object_id;
    }


    std::vector<hyper::IndexChange> difference(std::vector<hyper::CacheEntry>& index_entries, std::vector<hyper::TreeSnapshotEntry>& snapshot_entries) {
        std::vector<hyper::IndexChange> changes;
        std::size_t i = 0, j = 0;
        while (i < index_entries.size() && j < snapshot_entries.size()) {
            auto& index_entry = index_entries[i];
            auto& snapshot_entry = snapshot_entries[j];
            if (index_entry.path < snapshot_entry.path) {
                changes.emplace_back(std::move(index_entry.path), hyper::IndexChangeKind::Added);
                ++i;
                continue;
            }
            if (index_entry.path > snapshot_entry.path) {
                changes.emplace_back(std::move(snapshot_entry.path), hyper::IndexChangeKind::Deleted);
                ++j;
                continue;
            }
            if (has_difference(index_entry, snapshot_entry)) {
                changes.emplace_back(std::move(index_entry.path), hyper::IndexChangeKind::Modified);
            }
            ++i, ++j;
        }
        while (i < index_entries.size()) {
            changes.emplace_back(std::move(index_entries[i].path), hyper::IndexChangeKind::Added);
            ++i;
        }
        while (j < snapshot_entries.size()) {
            changes.emplace_back(std::move(snapshot_entries[j].path), hyper::IndexChangeKind::Deleted);
            ++j;
        }

        return changes;
    }
}

std::optional<std::vector<hyper::WorkTreeChange>> hyper::read_work_tree_changes(const Repository& repository) {
    const auto index_path = repository.metadata_dir / IndexFileName;
    std::error_code ec;
    if (!std::filesystem::exists(index_path, ec)) {
        if (ec) {
            return std::nullopt;
        }
        return std::vector<WorkTreeChange>{};
    }
    auto index = repository.index().read();
    if (!index.has_value()) {
        return std::nullopt;
    }
    std::vector<WorkTreeChange> work_tree_changes;
    for (auto& entry : index.value().entries) {
        auto file_path = repository.work_tree / entry.path;
        const bool exists = std::filesystem::exists(file_path, ec);
        if (ec) {
            return std::nullopt;
        }
        if (!exists) {
            work_tree_changes.emplace_back(entry.path, WorkTreeChangeKind::Deleted);
            continue;
        }
        auto cur_obj_id = calculate_blob_id_from_file(file_path);
        if (!cur_obj_id.has_value()) {
            return std::nullopt;
        }
        if (cur_obj_id.value() != ObjectId::from_digest(entry.obj_id)) {
            work_tree_changes.emplace_back(entry.path, WorkTreeChangeKind::Modified);
        }
    }
    return work_tree_changes;
}


std::optional<std::vector<hyper::IndexChange>> hyper::read_index_change_from_HEAD(const Repository& repository) {
    const auto index_path = repository.metadata_dir / IndexFileName;
    std::error_code ec;
    const bool exists = std::filesystem::exists(index_path, ec);
    if (ec) {
        return std::nullopt;
    }
    std::vector<CacheEntry> index_entries;
    if (exists) {
        auto index = repository.index().read();
        if (!index.has_value()) {
            return std::nullopt;
        }
        index_entries = std::move(index.value().entries);
    }
    const auto head_reference_opt = repository.references().read_head();
    if (!head_reference_opt.has_value()) {
        return std::nullopt;
    }
    const auto head_reference = repository.references().read(head_reference_opt.value());
    if (!head_reference.has_value()) {
        return std::nullopt;
    }
    const auto [object_id] = head_reference.value();
    if (!object_id.has_value()) {
        return handle_unborn_HEAD(index_entries);
    }
    const auto commit = read_commit(repository.objects(), object_id.value());
    if (!commit.has_value()) {
        return std::nullopt;
    }

    auto snapshot_entries_opt = read_tree_snapshot(repository.objects(), commit->tree);
    if (!snapshot_entries_opt.has_value()) {
        return std::nullopt;
    }
    auto& snapshot_entries = snapshot_entries_opt.value();
    return difference(index_entries, snapshot_entries);
}

std::optional<std::vector<std::filesystem::path>> hyper::read_untracked_files(const Repository& repository) {
    const auto index_path = repository.metadata_dir / IndexFileName;
    std::error_code ec;
    const bool exists = std::filesystem::exists(index_path, ec);
    if (ec) {
        return std::nullopt;
    }
    std::vector<CacheEntry> index_entries;
    if (exists) {
        auto index = repository.index().read();
        if (!index.has_value()) {
            return std::nullopt;
        }
        index_entries = std::move(index.value().entries);
    }
    if (!std::filesystem::exists(repository.work_tree, ec) || ec) {
        return std::nullopt;
    }
    if (!std::filesystem::is_directory(repository.work_tree, ec) || ec) {
        return std::nullopt;
    }
    std::filesystem::recursive_directory_iterator iterator(repository.work_tree, ec);
    if (ec) {
        return std::nullopt;
    }
    std::vector<std::filesystem::path> untracked_paths;
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end) {
        const auto entry_path = iterator->path();
        const auto entry_status = iterator->symlink_status(ec);
        if (ec) {
            return std::nullopt;
        }
        if (std::filesystem::is_symlink(entry_status)) {
            iterator.increment(ec);
            if (ec) {
                return std::nullopt;
            }
            continue;
        }
        if (std::filesystem::is_directory(entry_status) &&
            entry_path == repository.metadata_dir) {
            iterator.disable_recursion_pending();
            iterator.increment(ec);
            if (ec) {
                return std::nullopt;
            }
            continue;
        }
        if (std::filesystem::is_regular_file(entry_status)) {
            const auto file_path = repository.to_repo_path(repository.work_tree, entry_path);
            if (!file_path.has_value()) {
                return std::nullopt;
            }
            if (const auto tracked = std::ranges::lower_bound(index_entries, *file_path, {}, &CacheEntry::path);
                tracked == index_entries.end() || tracked->path != file_path.value()) {
                untracked_paths.emplace_back(file_path.value());
            }
        }
        iterator.increment(ec);
        if (ec) {
            return std::nullopt;
        }
    }
    std::ranges::sort(untracked_paths);
    return untracked_paths;
}
