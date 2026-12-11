#pragma once
#include <filesystem>

namespace hyper {

    struct CacheEntry;
    class ObjectStore;

    bool restore_work_tree_entry(const ObjectStore& object_store, const std::filesystem::path& work_tree, const CacheEntry& entry);
}
