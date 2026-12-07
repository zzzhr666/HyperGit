#pragma once
#include <filesystem>
#include <optional>
#include <span>

#include "cache.hpp"

namespace hyper {
    struct Repository;

    std::optional<CacheEntry> stage_file(const Repository& repository, const std::filesystem::path& working_directory, const std::filesystem::path& input_path);

    bool update_index(const Repository& repository,std::span<const CacheEntry> new_entries);
}
