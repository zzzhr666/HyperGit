#include "work_tree_service.hpp"

#include <algorithm>
#include <fstream>

#include "repository.hpp"
#include "index/cache.hpp"
#include "object/blob.hpp"
#include "utility/temp_file_guard.hpp"

namespace {
    bool contains_path(const std::span<const hyper::TreeSnapshotEntry> entries, const std::filesystem::path& path) {
        const auto entry = std::ranges::lower_bound(entries, path, {}, &hyper::TreeSnapshotEntry::path);
        return entry != entries.end() && entry->path == path;
    }

    bool remove_tracked_file(const hyper::Repository& repository, const std::filesystem::path& path) {
        std::error_code error;
        if (const auto status = std::filesystem::symlink_status(repository.work_tree / path, error); error || !std::filesystem::is_regular_file(status)) {
            return false;
        }
        return std::filesystem::remove(repository.work_tree / path, error) && !error;
    }

    bool remove_empty_target_directories(const hyper::Repository& repository, const std::span<const hyper::TreeSnapshotEntry> target_entries) {
        for (const auto& [path, mode, object_id] : target_entries) {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(repository.work_tree / path, error);
            if (error == std::errc::no_such_file_or_directory) {
                continue;
            }
            if (error) {
                return false;
            }
            if (!std::filesystem::is_directory(status)) {
                continue;
            }
            std::filesystem::remove(repository.work_tree / path, error);
            if (error) {
                return false;
            }
        }
        return true;
    }

    bool remove_empty_parent_directories(const hyper::Repository& repository, const std::filesystem::path& path) {
        for (auto directory = (repository.work_tree / path).parent_path(); directory != repository.work_tree; directory = directory.parent_path()) {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(directory, error);
            if (error == std::errc::no_such_file_or_directory) {
                continue;
            }
            if (error || !std::filesystem::is_directory(status)) {
                return true;
            }
            const auto removed = std::filesystem::remove(directory, error);
            if (error) {
                return false;
            }
            if (!removed) {
                return true;
            }
        }
        return true;
    }
}

bool hyper::restore_work_tree_file(const ObjectStore& object_store, const std::filesystem::path& work_tree, const std::filesystem::path& path,
                                   const FileMode mode, const ObjectId& object_id) {
    if (mode != FileMode::Executable && mode != FileMode::Regular) {
        return false;
    }

    if (path.empty() || path.is_absolute()) {
        return false;
    }
    for (const auto& component : path) {
        if (component == "." || component == "..") {
            return false;
        }
    }
    if (*path.begin() == RepositoryDirectoryName) {
        return false;
    }
    std::filesystem::path file_path = work_tree / path;
    std::error_code ec;
    auto status = std::filesystem::symlink_status(file_path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        ec.clear();
    } else if (ec) {
        return false;
    } else if (std::filesystem::is_symlink(status) || !std::filesystem::is_regular_file(status)) {
        return false;
    }

    auto blob_bytes = read_blob(object_store, object_id);
    if (!blob_bytes.has_value()) {
        return false;
    }

    if (std::filesystem::create_directories(work_tree, ec); ec) {
        return false;
    }

    for (std::filesystem::path current = work_tree; auto& component : path.parent_path()) {
        current = current / component;
        auto file_status = std::filesystem::symlink_status(current, ec);
        if (ec == std::errc::no_such_file_or_directory) {
            ec.clear();
            continue;
        }
        if (ec) {
            return false;
        }
        if (std::filesystem::is_symlink(file_status)) {
            return false;
        }
        if (!std::filesystem::is_directory(current, ec) || ec) {
            return false;
        }
    }
    if (std::filesystem::create_directories(work_tree / path.parent_path(), ec); ec) {
        return false;
    }

    auto tmp_path = generate_temp_path(file_path);
    if (!tmp_path.has_value()) {
        return false;
    }
    TempFileGuard guard{tmp_path.value()};
    std::ofstream tmp_file(tmp_path.value(), std::ios::binary);
    if (!tmp_file.is_open()) {
        return false;
    }
    std::string_view content{reinterpret_cast<const char*>(blob_bytes.value().data()), blob_bytes.value().size()};
    tmp_file.write(content.data(), static_cast<std::streamsize>(content.size()));
    tmp_file.close();
    if (!tmp_file.good()) {
        return false;
    }
    auto executable = std::filesystem::perms::owner_exec | std::filesystem::perms::group_exec | std::filesystem::perms::others_exec;
    std::filesystem::permissions(tmp_path.value(), executable, mode == FileMode::Executable ? std::filesystem::perm_options::add : std::filesystem::perm_options::remove, ec);
    if (ec) {
        return false;
    }
    std::filesystem::rename(tmp_path.value(), file_path, ec);
    if (ec) {
        return false;
    }
    guard.release();
    return true;
}

bool hyper::replace_work_tree_from_snapshot(const Repository& repository, std::span<const CacheEntry> current_entries, std::span<const TreeSnapshotEntry> target_entries) {
    std::vector<std::filesystem::path> removed_paths;
    removed_paths.reserve(current_entries.size());
    for (const auto& entry : current_entries) {
        if (contains_path(target_entries, entry.path)) {
            continue;
        }
        if (!remove_tracked_file(repository, entry.path)) {
            return false;
        }
        removed_paths.emplace_back(entry.path);
    }

    if (!remove_empty_target_directories(repository, target_entries)) {
        return false;
    }

    for (const auto& [path, mode, object_id] : target_entries) {
        if (const auto file_mode = mode == TreeEntryMode::ExecutableBlob ? FileMode::Executable : FileMode::Regular;
            !restore_work_tree_file(repository.objects(), repository.work_tree, path, file_mode, object_id)) {
            return false;
        }
    }

    for (const auto& path : removed_paths) {
        if (!remove_empty_parent_directories(repository, path)) {
            return false;
        }
    }
    return true;
}
