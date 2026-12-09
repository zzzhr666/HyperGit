#include "repository/repository_path.hpp"

std::optional<std::filesystem::path> hyper::detail::to_repository_path(const std::filesystem::path& work_tree, const std::filesystem::path& working_directory, const std::filesystem::path& input_path) {
    std::error_code ec;
    const auto norm_root = std::filesystem::weakly_canonical(work_tree, ec);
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
