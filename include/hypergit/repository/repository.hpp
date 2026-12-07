#pragma once
#include <filesystem>
#include <optional>

namespace hyper {
    inline constexpr char RepositoryDirectoryName[] = ".hypergit";
    inline constexpr char ObjectsDirectoryName[] = "objects";
    inline constexpr char IndexFileName[] = "index";

    bool init_repository(const std::filesystem::path& work_tree);

    struct Repository {
        std::filesystem::path work_tree;
        std::filesystem::path metadata_dir;
        std::filesystem::path objects_dir;
    };

    std::optional<Repository> find_repository(const std::filesystem::path& start_path);

    std::optional<std::filesystem::path> to_repo_path(const Repository& repository, const std::filesystem::path& working_directory, const std::filesystem::path& input_path);
}
