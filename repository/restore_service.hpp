#pragma once
#include <filesystem>
#include <span>

namespace hyper {
    struct Repository;
    bool restore_paths_from_index(const Repository& repository, std::span<const std::filesystem::path> paths);
}
