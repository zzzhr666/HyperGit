#include "work_tree_service.hpp"

#include <fstream>

#include "repository.hpp"
#include "index/cache.hpp"
#include "object/blob.hpp"
#include "utility/temp_file_guard.hpp"


bool hyper::restore_work_tree_entry(const ObjectStore& object_store, const std::filesystem::path& work_tree, const CacheEntry& entry) {
    if (entry.mode != FileMode::Executable && entry.mode != FileMode::Regular) {
        return false;
    }

    if (entry.path.empty() || entry.path.is_absolute()) {
        return false;
    }
    for (const auto& component : entry.path) {
        if (component == "." || component == "..") {
            return false;
        }
    }
    if (*entry.path.begin() == RepositoryDirectoryName) {
        return false;
    }
    std::filesystem::path file_path = work_tree / entry.path;
    std::error_code ec;
    auto status = std::filesystem::symlink_status(file_path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        ec.clear();
    } else if (ec) {
        return false;
    } else if (std::filesystem::is_symlink(status) || !std::filesystem::is_regular_file(status)) {
        return false;
    }

    const auto object_id = ObjectId::from_digest(entry.obj_id);
    if (!object_id.has_value()) {
        return false;
    }
    auto blob_bytes = read_blob(object_store, object_id.value());
    if (!blob_bytes.has_value()) {
        return false;
    }

    if (std::filesystem::create_directories(work_tree, ec); ec) {
        return false;
    }

    for (std::filesystem::path current = work_tree; auto& component : entry.path.parent_path()) {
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
    if (std::filesystem::create_directories(work_tree / entry.path.parent_path(), ec); ec) {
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
    std::filesystem::permissions(tmp_path.value(), executable, entry.mode == FileMode::Executable ? std::filesystem::perm_options::add : std::filesystem::perm_options::remove, ec);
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
