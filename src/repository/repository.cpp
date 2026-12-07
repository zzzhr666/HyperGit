#include <hypergit/repository/repository.hpp>

bool hyper::init_repository(const std::filesystem::path& work_tree) {
    std::error_code err;
    const auto objects_dir =
        work_tree / RepositoryDirectoryName / ObjectsDirectoryName;
    std::filesystem::create_directories(objects_dir, err);
    return !err;
}

std::optional<hyper::Repository> hyper::find_repository(const std::filesystem::path& start_path) {
    std::error_code ec;
    if (!std::filesystem::is_directory(start_path, ec) || ec) {
        return std::nullopt;
    }

    auto current_dir = std::filesystem::weakly_canonical(start_path, ec);
    if (ec) {
        return std::nullopt;
    }

    while (true) {
        const auto metadata_dir = current_dir / RepositoryDirectoryName;
        const auto objects_dir = metadata_dir / ObjectsDirectoryName;
        const bool objects_exist = std::filesystem::exists(objects_dir, ec);
        if (ec) {
            return std::nullopt;
        }

        if (objects_exist && std::filesystem::is_directory(objects_dir, ec)) {
            return Repository{
                .work_tree = current_dir,
                .metadata_dir = metadata_dir,
                .objects_dir = objects_dir,
            };
        }
        if (ec) {
            return std::nullopt;
        }

        auto parent_dir = current_dir.parent_path();
        if (parent_dir.empty() || parent_dir == current_dir) {
            return std::nullopt;
        }
        current_dir = std::move(parent_dir);
    }
}

std::optional<std::filesystem::path> hyper::to_repo_path(const Repository& repository, const std::filesystem::path& working_directory, const std::filesystem::path& input_path) {
    std::error_code ec;
    const auto norm_root = std::filesystem::weakly_canonical(repository.work_tree, ec);
    if (ec) {
        return std::nullopt;
    }
    const auto norm_cwd = std::filesystem::weakly_canonical(working_directory, ec);
    if (ec) {
        return std::nullopt;
    }
    const auto combined = norm_cwd / input_path;
    const auto norm_target = std::filesystem::weakly_canonical(combined, ec);
    if (ec) {
        return std::nullopt;
    }
    auto relative_path = norm_target.lexically_relative(norm_root);
    if (relative_path.empty() || *relative_path.begin() == "..") {
        return std::nullopt;
    }
    return relative_path;
}
