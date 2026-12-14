#include "restore_service.hpp"

#include <algorithm>

#include "repository.hpp"
#include "work_tree_service.hpp"

namespace {
    bool add_valid_entry(const hyper::CacheIndex& index, const std::filesystem::path& path, std::vector<const hyper::CacheEntry*>& entries) {
        if (const auto it = std::ranges::lower_bound(index.entries, path, {}, &hyper::CacheEntry::path);
            it != index.entries.end() && it->path == path) {
            entries.emplace_back(&*it);
            return true;
        }
        return false;
    }
}

bool hyper::restore_paths_from_index(const Repository& repository, const std::span<const std::filesystem::path> paths) {
    const auto index_opt = repository.index().read();
    if (!index_opt.has_value()) {
        return false;
    }
    auto& index = index_opt.value();
    std::vector<const CacheEntry*> entries;
    entries.reserve(paths.size());
    for (const auto& path : paths) {
        if (!add_valid_entry(index, path, entries)) {
            return false;
        }
    }
    for (const auto& entry : entries) {
        const auto object_id = ObjectId::from_digest(entry->obj_id);
        if (!object_id.has_value()) {
            return false;
        }
        if (!restore_work_tree_file(repository.objects(), repository.work_tree, entry->path, entry->mode, object_id.value())) {
            return false;
        }
    }
    return true;
}
