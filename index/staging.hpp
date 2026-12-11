#pragma once
#include <filesystem>
#include <optional>
#include <span>

#include "cache.hpp"
#include "storage/object_store.hpp"

namespace hyper {
    class Index {
    public:
        Index(std::filesystem::path work_tree, std::filesystem::path metadata_dir, ObjectStore object_store);

        std::optional<CacheEntry> stage_file(const std::filesystem::path& working_directory, const std::filesystem::path& input_path) const;

        bool update(std::span<const CacheEntry> upserts, std::span<const std::filesystem::path> removals) const;

        std::optional<CacheIndex> read() const;

        //  entries 传入的时候默认有序
        bool replace(std::span<const CacheEntry> entries) const;

    private:
        std::filesystem::path work_tree_;
        std::filesystem::path metadata_dir_;
        ObjectStore object_store_;
    };
}
