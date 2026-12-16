#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace hyper {
    constexpr std::string_view IgnoreFileName = ".gitignore.hyper";

    class IgnoreRules {
    public:
        static std::optional<IgnoreRules> load(const std::filesystem::path& work_tree);

        [[nodiscard]] bool ignores(const std::filesystem::path& repository_path, bool is_directory) const;

    private:
        IgnoreRules() = default;

        struct Pattern {
            std::string text;
            bool is_root_anchored{};
            bool is_directory_only{};
            bool contains_separator{};
        };

        std::vector<Pattern> patterns_;
    };
}
