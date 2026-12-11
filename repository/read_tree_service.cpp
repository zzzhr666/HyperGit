#include "read_tree_service.hpp"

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
}

bool hyper::replace_index_from_tree(const Repository& repository, const ObjectId& root_tree) {
    auto entries_opt = read_tree_snapshot(repository.objects(), root_tree);
    if (!entries_opt.has_value()) {
        return false;
    }
    auto& entries = entries_opt.value();
    std::vector<CacheEntry> cache_entries;
    cache_entries.reserve(entries.size());
    for (auto& [path, mode, object_id] : entries) {
        auto mode_opt = snapshot_mode_to_file_mode(mode);
        if (!mode_opt.has_value()) {
            return false;
        }
        cache_entries.emplace_back(0, 0, mode_opt.value(), object_id.data(), std::move(path));
    }
    return repository.index().replace(cache_entries);
}
