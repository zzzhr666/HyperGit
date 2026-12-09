#include "config.hpp"

#include <fstream>
#include <limits>
#include <ranges>
#include <vector>

#include "repository.hpp"
#include "utility/temp_file_guard.hpp"

namespace {
    constexpr std::string_view UserLine = "[user]";

    constexpr std::string_view trim(const std::string_view text, std::string_view need_remove) {
        const auto start = text.find_first_not_of(need_remove);
        if (start == std::string_view::npos) {
            return {};
        }
        const auto end = text.find_last_not_of(need_remove);
        return text.substr(start, end - start + 1);
    }

    constexpr std::string_view trim_space(const std::string_view sv) {
        constexpr std::string_view spaces = " \t\n\r\f\v";
        return trim(sv, spaces);
    }


    std::vector<std::string_view> split(const std::string_view text, const char delimiter) {
        std::vector<std::string_view> result;
        for (auto word : text | std::views::split(delimiter)) {
            result.emplace_back(word.begin(), word.end());
        }
        return result;
    }

    bool is_valid_text(const std::string_view text) {
        return !text.empty() && text.find('\n') == std::string_view::npos && text.find('\r') == std::string_view::npos &&
            text.find('<') == std::string_view::npos && text.find('>') == std::string_view::npos;
    }

    std::optional<std::string_view> parse_value_line(const std::string_view line, const std::string_view expected_key) {
        const auto separator = line.find('=');
        if (separator == std::string_view::npos) {
            return std::nullopt;
        }

        if (trim_space(line.substr(0, separator)) != expected_key) {
            return std::nullopt;
        }

        const auto value = trim_space(line.substr(separator + 1));
        if (!is_valid_text(value)) {
            return std::nullopt;
        }
        return value;
    }
}

hyper::RepositoryConfig::RepositoryConfig(std::filesystem::path metadata_dir) : metadata_dir_(std::move(metadata_dir)) {
}

std::optional<hyper::UserIdentity> hyper::RepositoryConfig::read_user_identity() const {
    auto config_path = metadata_dir_ / ConfigFileName;
    std::error_code ec;
    if (!std::filesystem::exists(config_path, ec) || ec) {
        return std::nullopt;
    }
    if (!std::filesystem::is_regular_file(config_path, ec) || ec) {
        return std::nullopt;
    }
    auto file_size = std::filesystem::file_size(config_path, ec);
    if (ec) {
        return std::nullopt;
    }
    if (file_size > std::numeric_limits<std::size_t>::max() || file_size > std::numeric_limits<std::streamsize>::max()) {
        return std::nullopt;
    }
    std::string content;
    content.resize(file_size);
    std::ifstream config_file(config_path, std::ios::binary);
    if (!config_file.is_open()) {
        return std::nullopt;
    }
    config_file.read(content.data(), static_cast<std::streamsize>(file_size));
    if (!config_file ||
        config_file.gcount() != static_cast<std::streamsize>(file_size)) {
        return std::nullopt;
    }
    config_file.close();

    content = trim_space(content);
    const auto lines = split(content, '\n');
    if (lines.size() != 3) {
        return std::nullopt;
    }

    if (trim_space(lines[0]) != UserLine) {
        return std::nullopt;
    }

    const auto name = parse_value_line(lines[1], "name");
    const auto email = parse_value_line(lines[2], "email");
    if (!name.has_value() || !email.has_value()) {
        return std::nullopt;
    }

    return UserIdentity{
        .name = {name->data(), name->size()},
        .email = {email->data(), email->size()},
    };
}

bool hyper::RepositoryConfig::write_user_identity(const UserIdentity& user_identity) const {
    if (!is_valid_text(user_identity.name) || !is_valid_text(user_identity.email)) {
        return false;
    }
    auto config_path = metadata_dir_ / ConfigFileName;
    std::error_code ec;
    const bool exists = std::filesystem::exists(config_path, ec);
    if (ec) {
        return false;
    }
    if (exists && (!std::filesystem::is_regular_file(config_path, ec) || ec)) {
        return false;
    }
    auto tmp_path = generate_temp_path(config_path);
    if (!tmp_path.has_value()) {
        return false;
    }
    TempFileGuard tmp_file_guard{tmp_path.value()};
    std::ofstream tmp_file(tmp_path.value(), std::ios::binary);
    if (!tmp_file.is_open()) {
        return false;
    }
    std::string content;
    content.append(UserLine).append("\n").append("name = ").append(user_identity.name).append("\n").append("email = ").append(user_identity.email).append("\n");
    tmp_file.write(content.data(), content.size());
    tmp_file.flush();
    tmp_file.close();
    if (!tmp_file.good()) {
        return false;
    }
    std::filesystem::rename(tmp_path.value(), config_path, ec);
    if (ec) {
        return false;
    }
    tmp_file_guard.release();
    return true;
}
