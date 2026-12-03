#include <hypergit/repository/repository.hpp>

namespace {
    const std::filesystem::path DefaultDir = ".hypergit";
    const std::filesystem::path ObjectDirName = "objects";
}

bool hyper::init_repository(const std::filesystem::path& work_tree) {
    std::error_code err;
    const auto objects_dir = work_tree / DefaultDir / ObjectDirName;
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
        const auto metadata_dir = current_dir / DefaultDir;
        const auto objects_dir = metadata_dir / ObjectDirName;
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
