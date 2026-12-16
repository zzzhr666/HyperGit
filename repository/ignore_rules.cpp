#include "ignore_rules.hpp"

#include <filesystem>
#include <fstream>

#include "utility/glob.hpp"


namespace {
    std::vector<std::filesystem::path> directory_prefixes(const std::filesystem::path& path, bool is_directory) {
        std::vector<std::filesystem::path> components;
        for (const auto& p : path) {
            components.emplace_back(p);
        }
        if (components.empty()) {
            return {};
        }
        std::vector<std::filesystem::path> prefixes;
        std::filesystem::path current{};
        prefixes.reserve(is_directory ? components.size() : components.size() - 1);
        for (std::size_t i = 0; i < components.size(); i++) {
            if (i == components.size() - 1 && !is_directory) {
                break;
            }
            current /= components[i];
            prefixes.emplace_back(current);
        }
        return prefixes;
    }
}

std::optional<hyper::IgnoreRules> hyper::IgnoreRules::load(const std::filesystem::path& work_tree) {
    const auto file_path = work_tree / IgnoreFileName;
    std::error_code ec;
    const bool exists = std::filesystem::exists(file_path, ec);
    if (ec) {
        return std::nullopt;
    }
    if (!exists) {
        return IgnoreRules{};
    }
    if (!std::filesystem::is_regular_file(file_path, ec) || ec) {
        return std::nullopt;
    }
    std::ifstream ignore_file(file_path, std::ios::binary);
    if (!ignore_file.is_open()) {
        return std::nullopt;
    }
    std::string line;
    IgnoreRules rules;
    while (std::getline(ignore_file, line)) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        Pattern pattern{};
        if (line.front() == '/') {
            pattern.is_root_anchored = true;
            line = line.substr(1);
        }
        if (line.back() == '/') {
            pattern.is_directory_only = true;
            line.pop_back();
        }
        if (line.find('/') != std::string::npos) {
            pattern.contains_separator = true;
        }
        pattern.text = std::move(line);
        rules.patterns_.emplace_back(pattern);
    }
    return rules;
}

bool hyper::IgnoreRules::ignores(const std::filesystem::path& repository_path, const bool is_directory) const {
    for (const auto& [text,is_root_anchored,is_directory_only,contains_separator] : patterns_) {
        auto matches_path = [&text,is_root_anchored,contains_separator](const std::filesystem::path& candidate) {
            if (is_root_anchored || contains_separator) {
                return matches_glob(text, candidate.generic_string());
            }
            return matches_glob(text, candidate.filename().generic_string());
        };
        for (const auto& directory : directory_prefixes(repository_path, is_directory)) {
            if (matches_path(directory)) {
                return true;
            }
        }
        if (is_directory_only || is_directory) {
            continue;
        }
        if (matches_path(repository_path)) {
            return true;
        }
    }
    return false;
}
