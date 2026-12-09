#pragma once

#include <filesystem>
#include <optional>

namespace hyper::detail {
    std::optional<std::filesystem::path> to_repository_path(const std::filesystem::path& work_tree, const std::filesystem::path& working_directory, const std::filesystem::path& input_path);
}
