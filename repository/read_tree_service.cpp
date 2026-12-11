#include "read_tree_service.hpp"

#include <algorithm>

#include "repository.hpp"
#include "tree_snapshot_service.hpp"

namespace {
    std::optional<hyper::FileMode> snapshot_mode_to_file_mode(const hyper::TreeEntryMode mode) {
        switch (mode) {
        case hyper::TreeEntryMode::ExecutableBlob:
            return hyper::FileMode::Executable;
        case hyper::TreeEntryMode::RegularBlob:
            return hyper::FileMode::Regular;
        default:
            return std::nullopt;
        }
    }

    bool replace_all(const hyper::Repository& repo, std::vector<hyper::TreeSnapshotEntry>& entries) {
        std::vector<hyper::CacheEntry> cache_entries;
        cache_entries.reserve(entries.size());
        for (auto& [path, mode, object_id] : entries) {
            auto mode_opt = snapshot_mode_to_file_mode(mode);
            if (!mode_opt.has_value()) {
                return false;
            }
            cache_entries.emplace_back(0, 0, mode_opt.value(), object_id.data(), std::move(path));
        }
        return repo.index().replace(cache_entries);
    }


    bool replace_selected_files(const hyper::Repository& repo, std::vector<hyper::TreeSnapshotEntry>& snapshot_entries, std::vector<hyper::CacheEntry> index_entries,
                                std::span<const std::filesystem::path> paths) {
        std::vector<hyper::CacheEntry> upserts;
        std::vector<std::filesystem::path> removals;
        for (const auto& path : paths) {
            auto snapshot_it = std::ranges::lower_bound(snapshot_entries, path, {}, &hyper::TreeSnapshotEntry::path);
            if (snapshot_it != snapshot_entries.end() && snapshot_it->path == path) {
                //路径在tree中
                auto mode = snapshot_mode_to_file_mode(snapshot_it->mode);
                if (!mode.has_value()) {
                    return false;
                }
                upserts.emplace_back(0, 0, mode.value(), snapshot_it->object_id.data(), path);
                continue;
            }
            if (auto index_it = std::ranges::lower_bound(index_entries, path, {}, &hyper::CacheEntry::path);
                index_it != index_entries.end() && index_it->path == path) {
                removals.emplace_back(index_it->path);
                continue;
            }
            return false;
        }
        return repo.index().update(upserts, removals);
    }
}

bool hyper::replace_index_from_tree(const Repository& repository, const ObjectId& root_tree, std::span<const std::filesystem::path> paths) {
    auto entries_opt = read_tree_snapshot(repository.objects(), root_tree);
    if (!entries_opt.has_value()) {
        return false;
    }
    auto& entries = entries_opt.value();
    if (paths.empty()) {
        return replace_all(repository, entries);
    }
    auto index_opt = repository.index().read();
    if (!index_opt.has_value()) {
        return false;
    }
    auto& index_entries = index_opt.value().entries;
    return replace_selected_files(repository, entries, index_entries, paths);
}
