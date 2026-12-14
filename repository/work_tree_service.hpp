#pragma once
#include <cstdint>
#include <filesystem>
#include <span>

#include "tree_snapshot_service.hpp"

namespace hyper {
    struct Repository;
    struct CacheEntry;
    enum class FileMode : std::uint32_t;
    class ObjectStore;
    class ObjectId;

    bool restore_work_tree_file(const ObjectStore& object_store, const std::filesystem::path& work_tree,
                                const std::filesystem::path& path, FileMode mode, const ObjectId& object_id);

    bool replace_work_tree_from_snapshot(const Repository& repository, std::span<const CacheEntry> current_entries,
                                         std::span<const TreeSnapshotEntry> target_entries);
}
