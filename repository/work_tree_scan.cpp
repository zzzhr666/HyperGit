#include "work_tree_scan.hpp"

#include <algorithm>

#include "repository.hpp"

std::optional<std::vector<hyper::StagingPath>> hyper::collect_staging_paths(const Repository& repository, const std::filesystem::path& working_directory,
                                                                            std::span<const std::filesystem::path> input_paths, const std::optional<IgnoreRules>& rules) {
    const auto is_ignored = [&rules](const std::filesystem::path& path, const bool is_directory) {
        return rules.has_value() && rules.value().ignores(path, is_directory);
    };
    std::vector<StagingPath> valid_paths;
    std::error_code ec;
    for (const auto& path : input_paths) {
        const auto relative_path = repository.to_repo_path(working_directory, path);
        if (!relative_path.has_value()) {
            return std::nullopt;
        }
        const auto& rel_path = relative_path.value();
        if (!rel_path.empty() && *rel_path.begin() == RepositoryDirectoryName) {
            continue;
        }
        const auto target_path = (repository.work_tree / rel_path).lexically_normal();
        const auto status = std::filesystem::symlink_status(target_path, ec);
        if (status.type() == std::filesystem::file_type::not_found) {
            valid_paths.emplace_back(rel_path,StagingPathKind::Removal);
            continue;
        }
        if (ec) {
            return std::nullopt;
        }
        if (std::filesystem::is_symlink(status)) {
            continue;
        }
        if (std::filesystem::is_regular_file(status) && !is_ignored(rel_path, false)) {
            valid_paths.emplace_back(rel_path,StagingPathKind::File);
            continue;
        }
        if (std::filesystem::is_directory(status)) {
            if (is_ignored(rel_path, true)) {
                continue;
            }
            std::filesystem::recursive_directory_iterator it(target_path, ec);
            if (ec) {
                return std::nullopt;
            }
            std::filesystem::recursive_directory_iterator end;
            while (it != end) {
                const auto entry_path = it->path();
                const auto entry_relative_path = entry_path.lexically_relative(repository.work_tree).lexically_normal();
                const auto entry_status = it->symlink_status(ec);
                if (ec) {
                    return std::nullopt;
                }
                if (std::filesystem::is_symlink(entry_status)) {
                    it.increment(ec);
                    if (ec) {
                        return std::nullopt;
                    }
                    continue;
                }
                if (std::filesystem::is_directory(entry_status) &&
                    ((!entry_relative_path.empty() && *entry_relative_path.begin() == RepositoryDirectoryName) ||
                        is_ignored(entry_relative_path, true))) {
                    it.disable_recursion_pending();
                    it.increment(ec);
                    if (ec) {
                        return std::nullopt;
                    }
                    continue;
                }
                if (std::filesystem::is_regular_file(entry_status) &&
                    !is_ignored(entry_relative_path, false)) {
                    valid_paths.emplace_back(entry_relative_path,StagingPathKind::File);
                }
                it.increment(ec);
                if (ec) {
                    return std::nullopt;
                }
            }
        }
    }
    std::ranges::sort(valid_paths,{},&StagingPath::path);
    const auto end = std::ranges::unique(valid_paths,{},&StagingPath::path).begin();
    valid_paths.erase(end, valid_paths.end());
    return valid_paths;
}
