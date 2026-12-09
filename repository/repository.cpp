#include "repository/repository.hpp"

#include <fstream>

#include "repository/repository_path.hpp"

namespace {
    bool try_create_HEAD(const std::filesystem::path& meta_dir) {
        std::error_code ec;
        auto HEAD_path = meta_dir / hyper::HEADFileName;
        const bool exists = std::filesystem::exists(HEAD_path, ec);
        if (ec) {
            return false;
        }
        if (exists) {
            return std::filesystem::is_regular_file(HEAD_path, ec) && !ec;
        }
        std::ofstream HEAD_file(HEAD_path, std::ios::binary);
        if (!HEAD_file.is_open()) {
            return false;
        }
        HEAD_file.write(hyper::HEADInitialContent.data(), hyper::HEADInitialContent.size());
        HEAD_file.close();
        return HEAD_file.good();
    }
}

bool hyper::init_repository(const std::filesystem::path& work_tree) {
    std::error_code err;
    const auto meta_dir = work_tree / RepositoryDirectoryName;
    const auto objects_dir = meta_dir / ObjectsDirectoryName;
    std::filesystem::create_directories(objects_dir, err);
    if (err) {
        return false;
    }
    return try_create_HEAD(meta_dir);
}

hyper::ObjectStore hyper::Repository::objects() const {
    return ObjectStore{objects_dir};
}

hyper::ReferenceStore hyper::Repository::references() const {
    return ReferenceStore{metadata_dir};
}

hyper::RepositoryConfig hyper::Repository::config() const {
    return RepositoryConfig{metadata_dir};
}

hyper::Index hyper::Repository::index() const {
    return Index{work_tree, metadata_dir, objects()};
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

std::optional<std::filesystem::path> hyper::Repository::to_repo_path(const std::filesystem::path& working_directory, const std::filesystem::path& input_path) const {
    return detail::to_repository_path(work_tree, working_directory, input_path);
}
