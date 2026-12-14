#include "reference.hpp"

#include <algorithm>
#include <fstream>

#include "repository.hpp"
#include "utility/temp_file_guard.hpp"

namespace {
    bool is_valid_reference_path(const std::filesystem::path& reference_path) {
        if (reference_path.is_absolute()) {
            return false;
        }
        for (const auto& component : reference_path) {
            if (component.empty() || component == "." || component == "..") {
                return false;
            }
        }
        constexpr std::string_view prefix = "refs/";
        const auto reference_text = reference_path.generic_string();
        return reference_text.starts_with(prefix) && reference_text.size() > prefix.size() &&
            !reference_path.filename().empty() && reference_text.find('\\') == std::string::npos &&
            reference_text.find('\r') == std::string::npos && reference_text.find('\n') == std::string::npos;
    }

    bool is_local_branch_reference_path(const std::filesystem::path& reference_path) {
        constexpr std::string_view prefix = "refs/heads/";
        const auto reference_text = reference_path.generic_string();
        return is_valid_reference_path(reference_path) &&
            reference_text.starts_with(prefix) && reference_text.size() > prefix.size();
    }
}

hyper::ReferenceStore::ReferenceStore(std::filesystem::path metadata_dir) : metadata_dir_(std::move(metadata_dir)) {}

std::optional<std::filesystem::path> hyper::ReferenceStore::read_head() const {
    auto HEAD_path = metadata_dir_ / HEADFileName;
    std::error_code ec;
    if (!std::filesystem::exists(HEAD_path, ec) || ec) {
        return std::nullopt;
    }
    if (!std::filesystem::is_regular_file(HEAD_path, ec) || ec) {
        return std::nullopt;
    }
    std::ifstream HEAD_file(HEAD_path, std::ios::binary);
    if (!HEAD_file.is_open()) {
        return std::nullopt;
    }
    auto file_size = std::filesystem::file_size(HEAD_path, ec);
    if (ec) {
        return std::nullopt;
    }
    if (file_size > std::numeric_limits<std::size_t>::max() || file_size > std::numeric_limits<std::streamsize>::max()) {
        return std::nullopt;
    }
    std::string content;
    content.resize(file_size);
    HEAD_file.read(content.data(), file_size);
    HEAD_file.close();
    if (!HEAD_file.good()) {
        return std::nullopt;
    }
    constexpr std::string_view prefix = "ref: ";
    if (!content.starts_with(prefix)) {
        return std::nullopt;
    }
    if (!content.ends_with('\n')) {
        return std::nullopt;
    }
    if (content.find('\n') != content.size() - 1) {
        return std::nullopt;
    }
    const auto ref_text = std::string_view{content}.substr(prefix.size(), content.size() - prefix.size() - 1);
    std::filesystem::path ref_path(ref_text);
    if (!is_local_branch_reference_path(ref_path)) {
        return std::nullopt;
    }
    return ref_path;
}

std::optional<std::vector<hyper::LocalBranch>> hyper::ReferenceStore::list_local_branches() const {
    const auto ref_heads_path = metadata_dir_ / "refs" / "heads";
    const auto head_path = read_head();
    if (!head_path.has_value()) {
        return std::nullopt;
    }
    const auto head_branch = head_path->lexically_relative(std::filesystem::path{"refs"} / "heads");
    std::error_code ec;

    const bool exists = std::filesystem::exists(ref_heads_path, ec);
    if (ec) {
        return std::nullopt;
    }
    if (!exists) {
        return std::vector{
            LocalBranch{
                .name = head_branch,
                .is_current = true
            }
        };
    }
    if (!std::filesystem::is_directory(ref_heads_path, ec) || ec) {
        return std::nullopt;
    }
    std::vector<std::filesystem::path> branch_paths;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(ref_heads_path, ec)) {
        if (ec) {
            return std::nullopt;
        }
        if (entry.is_regular_file(ec)) {
            if (ec) {
                return std::nullopt;
            }
            if (ec) {
                return std::nullopt;
            }
            branch_paths.emplace_back(entry.path().lexically_relative(ref_heads_path));
        }
    }
    std::ranges::sort(branch_paths);
    std::vector<LocalBranch> local_branches;
    local_branches.reserve(branch_paths.size());
    for (auto& branch : branch_paths) {
        local_branches.emplace_back(branch);
    }
    if (const auto it = std::ranges::lower_bound(local_branches, head_branch, {}, &LocalBranch::name);
        it != local_branches.end() && it->name == head_branch) {
        it->is_current = true;
    } else {
        local_branches.insert(it, LocalBranch{
                                  .name = std::move(head_branch),
                                  .is_current = true,
                              });
    }

    return local_branches;
}

std::optional<hyper::ReferenceValue> hyper::ReferenceStore::read(const std::filesystem::path& reference_path) const {
    if (!is_valid_reference_path(reference_path)) {
        return std::nullopt;
    }
    auto ref_path = metadata_dir_ / reference_path;
    std::error_code ec;
    const bool exists = std::filesystem::exists(ref_path, ec);
    if (ec) {
        return std::nullopt;
    }
    if (!exists) {
        return ReferenceValue{};
    }
    if (!std::filesystem::is_regular_file(ref_path, ec) || ec) {
        return std::nullopt;
    }
    std::ifstream ref_file(ref_path, std::ios::binary);
    if (!ref_file.is_open()) {
        return std::nullopt;
    }
    auto file_size = std::filesystem::file_size(ref_path, ec);
    if (ec) {
        return std::nullopt;
    }
    if (file_size > std::numeric_limits<std::size_t>::max() || file_size > std::numeric_limits<std::streamsize>::max()) {
        return std::nullopt;
    }
    std::string content;
    content.resize(file_size);
    ref_file.read(content.data(), file_size);
    ref_file.close();
    if (!ref_file.good()) {
        return std::nullopt;
    }
    if (!content.ends_with('\n')) {
        return std::nullopt;
    }
    std::string_view hex{content.data(), content.size() - 1};
    auto obj_id = ObjectId::from_hex(hex);
    if (!obj_id.has_value()) {
        return std::nullopt;
    }
    if (obj_id->to_hex() != hex) {
        return std::nullopt;
    }
    return ReferenceValue{
        .object_id = obj_id.value(),
    };
}

bool hyper::ReferenceStore::update(const std::filesystem::path& reference_path, const ObjectId& object_id) const {
    if (!is_valid_reference_path(reference_path)) {
        return false;
    }
    const auto ref_path = metadata_dir_ / reference_path;
    auto content = object_id.to_hex();
    content.push_back('\n');
    std::error_code ec;
    if (std::filesystem::create_directories(ref_path.parent_path(), ec); ec) {
        return false;
    }
    auto tmp_file_path = generate_temp_path(ref_path);
    if (!tmp_file_path.has_value()) {
        return false;
    }
    std::ofstream tmp_file(tmp_file_path.value(), std::ios::binary);
    TempFileGuard tmp_file_guard{tmp_file_path.value()};
    if (!tmp_file.is_open()) {
        return false;
    }
    tmp_file.write(content.data(), content.size());
    tmp_file.flush();
    tmp_file.close();
    if (!tmp_file.good()) {
        return false;
    }
    std::filesystem::rename(tmp_file_path.value(), ref_path, ec);
    if (ec) {
        return false;
    }
    tmp_file_guard.release();
    return true;
}

bool hyper::ReferenceStore::write_head(const std::filesystem::path& reference_path) const {
    if (!is_local_branch_reference_path(reference_path)) {
        return false;
    }
    auto head_path = metadata_dir_ / HEADFileName;
    auto tmp_path = generate_temp_path(head_path);
    if (!tmp_path.has_value()) {
        return false;
    }
    TempFileGuard guard(tmp_path.value());
    std::ofstream tmp_file(tmp_path.value(), std::ios::binary);
    if (!tmp_file.is_open()) {
        return false;
    }
    auto content = "ref: " + reference_path.generic_string() + "\n";
    tmp_file.write(content.data(), content.size());
    tmp_file.flush();
    tmp_file.close();
    if (!tmp_file.good()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp_path.value(), head_path, ec);
    if (ec) {
        return false;
    }
    guard.release();
    return true;
}
