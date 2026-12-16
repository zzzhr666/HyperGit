#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <vector>

#include "repository/ignore_rules.hpp"

namespace hyper {
    struct Repository;

    enum class StagingPathKind : std::uint8_t {
        File,
        Removal,
    };

    struct StagingPath {
        std::filesystem::path path;
        StagingPathKind kind;

        bool operator==(const StagingPath& other) const = default;
    };

    std::optional<std::vector<StagingPath>> collect_staging_paths(const Repository& repository, const std::filesystem::path& working_directory,
                                                                  std::span<const std::filesystem::path> input_paths, const std::optional<IgnoreRules>& rules);
}
