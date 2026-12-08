#include "command/command.hpp"

#include <array>
#include <filesystem>
#include <format>
#include <iostream>
#include <vector>

#include "index/cache_codec.hpp"
#include "index/cache_file.hpp"
#include "index/staging.hpp"
#include "object/tree.hpp"
#include "repository/repository.hpp"

namespace {
    using Handler = int (*)(std::span<const std::string_view> args);

    struct CommandEntry {
        std::string_view name;
        Handler handler;
    };

    int run_init(std::span<const std::string_view> args);
    int run_add(std::span<const std::string_view> args);
    int run_write_tree(std::span<const std::string_view> args);

    constexpr std::array Commands = {
        CommandEntry{.name = "init", .handler = run_init},
        CommandEntry{.name = "add", .handler = run_add},
        CommandEntry{.name = "write-tree",.handler = run_write_tree},
    };


    int run_init(const std::span<const std::string_view> args) {
        if (args.size() > 1) {
            std::cerr << std::format("too many arguments\n");
            return 1;
        }
        const std::filesystem::path path = args.empty() ? std::filesystem::current_path() : args.front();
        if (!hyper::init_repository(path)) {
            std::cerr << std::format("failed to initialize repository: {}\n", path.string());
            return 1;
        }
        std::cout << std::format("Initialized repository: {}\n", path.string());
        return 0;
    }

    int run_add(const std::span<const std::string_view> args) {
        if (args.empty()) {
            std::cerr << std::format("missing arguments\n");
            return 1;
        }
        std::error_code ec;
        auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("invalid path:{}\n", current_path.string());
            return 1;
        }
        const auto repository_opt = hyper::find_repository(current_path);
        if (!repository_opt.has_value()) {
            std::cerr << std::format("failed to find hyperGit repository\n");
            return 1;
        }
        const auto& repository = repository_opt.value();

        std::vector<hyper::CacheEntry> entries;
        entries.reserve(args.size());
        for (const std::filesystem::path file : args) {
            auto entry_opt = hyper::stage_file(repository, current_path, file);
            if (!entry_opt.has_value()) {
                std::cerr << std::format("failed to stage file: {}\n", file.string());
                return 1;
            }
            entries.emplace_back(entry_opt.value());
        }
        return hyper::update_index(repository, entries) ? 0 : 1;
    }
    int run_write_tree(const std::span<const std::string_view> args) {
        if (!args.empty()) {
            std::cerr << std::format("unexpected arguments\n");
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("invalid path:{}\n", current_path.string());
            return 1;
        }
        const auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("failed to find hyperGit repository\n");
            return 1;
        }
        const auto index = hyper::cache::read_cache_file(repository->metadata_dir / hyper::IndexFileName);
        if (!index.has_value()) {
            std::cerr << std::format("failed to read cache file\n");
            return 1;
        }
        const auto obj_id = hyper::write_tree_from_index(repository->objects_dir,index.value().entries);
        if (!obj_id.has_value()) {
            std::cerr << std::format("failed to write tree\n");
            return 1;
        }
        std::cout << std::format("{}\n",obj_id.value().to_hex());
        return 0;
    }
}

namespace hyper::command {
    int dispatch(const std::string_view command, const std::span<const std::string_view> args) {
        for (const auto& [name,handler] : Commands) {
            if (name != command) {
                continue;
            }
            return handler(args);
        }
        std::cerr << std::format("unsupported command: {}\n", command);
        return 1;
    }
}
