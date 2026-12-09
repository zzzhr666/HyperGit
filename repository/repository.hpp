#pragma once
#include <filesystem>
#include <optional>
#include <string_view>

#include "index/staging.hpp"
#include "repository/config.hpp"
#include "repository/reference.hpp"
#include "storage/object_store.hpp"

namespace hyper {
    inline constexpr std::string_view RepositoryDirectoryName = ".hypergit";
    inline constexpr std::string_view ObjectsDirectoryName = "objects";
    inline constexpr std::string_view IndexFileName = "index";
    inline constexpr std::string_view HEADFileName = "HEAD";
    inline constexpr std::string_view HEADInitialContent = "ref: refs/heads/main\n";

    bool init_repository(const std::filesystem::path& work_tree);

    struct Repository {
        std::filesystem::path work_tree;
        std::filesystem::path metadata_dir;
        std::filesystem::path objects_dir;

        [[nodiscard]] ObjectStore objects() const;
        [[nodiscard]] ReferenceStore references() const;
        [[nodiscard]] RepositoryConfig config() const;
        [[nodiscard]] Index index() const;

        [[nodiscard]] std::optional<std::filesystem::path> to_repo_path(const std::filesystem::path& working_directory, const std::filesystem::path& input_path) const;
    };

    std::optional<Repository> find_repository(const std::filesystem::path& start_path);
}
