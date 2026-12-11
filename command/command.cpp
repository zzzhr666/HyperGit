#include "command/command.hpp"

#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <iostream>
#include <vector>

#include "index/staging.hpp"
#include "object/commit.hpp"
#include "repository/commit_service.hpp"
#include "repository/history_service.hpp"
#include "repository/repository.hpp"
#include "repository/restore_service.hpp"
#include "repository/status_service.hpp"

namespace {
    using Handler = int (*)(std::span<const std::string_view> args);

    struct CommandEntry {
        std::string_view name;
        Handler handler;
    };

    int run_init(std::span<const std::string_view> args);
    int run_add(std::span<const std::string_view> args);
    int run_commit(std::span<const std::string_view> args);
    int run_log(std::span<const std::string_view> args);
    int run_status(std::span<const std::string_view> args);
    int run_config(std::span<const std::string_view> args);
    int run_restore(std::span<const std::string_view> args);


    constexpr std::array Commands = {
        CommandEntry{.name = "init", .handler = run_init},
        CommandEntry{.name = "add", .handler = run_add},
        CommandEntry{.name = "commit", .handler = run_commit},
        CommandEntry{.name = "log", .handler = run_log},
        CommandEntry{.name = "status", .handler = run_status},
        CommandEntry{.name = "config", .handler = run_config},
        CommandEntry{.name = "restore", .handler = run_restore},
    };

    void print_commit_record(const hyper::CommitRecord& record) {
        const auto& commit = record.commit;
        std::cout << std::format("commit {}\n", record.id.to_hex());
        std::cout << std::format(
            "Author: {} <{}>\n",
            commit.author.name,
            commit.author.email
        );
        std::cout << std::format(
            "Date: {} {}\n",
            commit.author.timestamp,
            hyper::format_offset_hhmm(commit.author.utc_offset_minutes)
        );
        std::cout << std::format("\n{}\n\n", commit.message);
    }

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

        std::vector<hyper::CacheEntry> upserts;
        std::vector<std::filesystem::path> removals;
        upserts.reserve(args.size());
        for (const std::filesystem::path file : args) {
            if (auto entry_opt = repository.index().stage_file(current_path, file); entry_opt.has_value()) {
                upserts.emplace_back(entry_opt.value());
                continue;
            }

            const auto status = std::filesystem::symlink_status(current_path / file, ec);
            if (ec && ec != std::errc::no_such_file_or_directory) {
                std::cerr << std::format("failed to inspect path: {}\n", file.string());
                return 1;
            }
            if (!ec && status.type() != std::filesystem::file_type::not_found) {
                std::cerr << std::format("failed to stage file: {}\n", file.string());
                return 1;
            }

            const auto rel_path = repository.to_repo_path(current_path, file);
            if (!rel_path.has_value()) {
                std::cerr << std::format("failed to transform repository path: {}\n", file.string());
                return 1;
            }
            if (!rel_path->empty() && *rel_path->begin() == hyper::RepositoryDirectoryName) {
                std::cerr << std::format("failed to stage file: {}\n", file.string());
                return 1;
            }
            removals.emplace_back(rel_path.value());
        }
        return repository.index().update(upserts, removals) ? 0 : 1;
    }

    int run_commit(const std::span<const std::string_view> args) {
        if (args.size() != 2) {
            std::cerr << std::format("unexpected args number\n");
            return 1;
        }
        if (args.front() != "-m") {
            std::cerr << std::format("unsupported method\n");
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
        auto config_opt = repository->config().read_user_identity();
        if (!config_opt.has_value()) {
            std::cerr << std::format("failed to read user identity\n");
            return 1;
        }
        auto& [name, email] = config_opt.value();

        const hyper::CommitSignature signature{
            .name = std::move(name),
            .email = std::move(email),
            .timestamp = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()
            ).count(),
            .utc_offset_minutes = 0, //FIXME 后续迭代增加时区支持
        };
        const auto object_id = hyper::create_commit_from_index(repository.value(), args[1], signature, signature);
        if (!object_id.has_value()) {
            std::cerr << std::format("failed to create commit\n");
            return 1;
        }
        std::cout << std::format("{}\n", object_id.value().to_hex());
        return 0;
    }


    int run_log(const std::span<const std::string_view> args) {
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
        auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("failed to find hyperGit repository\n");
            return 1;
        }
        auto commits_opt = hyper::read_history_from_head(repository.value());
        if (!commits_opt.has_value()) {
            std::cerr << std::format("failed to read history\n");
            return 1;
        }
        for (const auto& commit : commits_opt.value()) {
            print_commit_record(commit);
        }
        return 0;
    }

    int run_status(std::span<const std::string_view> args) {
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
        auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("failed to find hyperGit repository\n");
            return 1;
        }
        auto index_changes = hyper::read_index_change_from_HEAD(repository.value());
        if (!index_changes.has_value()) {
            std::cerr << std::format("failed to read index_changes\n");
            return 1;
        }
        auto worktree_changes_opt = hyper::read_work_tree_changes(repository.value());
        if (!worktree_changes_opt.has_value()) {
            std::cerr << std::format("failed to read work tree changes\n");
            return 1;
        }
        auto untracked_files = hyper::read_untracked_files(repository.value());
        if (!untracked_files.has_value()) {
            std::cerr << std::format("failed to read untracked files\n");
            return 1;
        }

        const bool worktree_empty = worktree_changes_opt.value().empty();
        const bool index_changes_empty = index_changes.value().empty();
        const bool untracked_files_empty = untracked_files.value().empty();
        bool has_printed_section = false;
        if (worktree_empty && index_changes_empty && untracked_files_empty) {
            std::cout << std::format("working tree clean\n");
            return 0;
        }
        if (!index_changes_empty) {
            has_printed_section = true;
            std::cout << std::format("Changes staged for commit:\n");
            for (const auto& [path,kind] : index_changes.value()) {
                switch (kind) {
                case hyper::IndexChangeKind::Added:
                    std::cout << std::format("added: {}\n", path.string());
                    break;
                case hyper::IndexChangeKind::Deleted:
                    std::cout << std::format("deleted: {}\n", path.string());
                    break;
                case hyper::IndexChangeKind::Modified:
                    std::cout << std::format("modified: {}\n", path.string());
                    break;
                default:
                    std::cerr << std::format("unknown change kind: {}\n", path.string());
                    return 1;
                }
            }
        }


        if (has_printed_section) {
            std::cout << '\n';
        }
        if (!worktree_empty) {
            has_printed_section = true;
            std::cout << std::format("Changes not staged for commit:\n");
            for (const auto& [path,kind] : worktree_changes_opt.value()) {
                switch (kind) {
                case hyper::WorkTreeChangeKind::Deleted:
                    std::cout << std::format("deleted: {}\n", path.string());
                    break;
                case hyper::WorkTreeChangeKind::Modified:
                    std::cout << std::format("modified: {}\n", path.string());
                    break;
                default:
                    std::cerr << std::format("unknown change kind: {}\n", path.string());
                    return 1;
                }
            }
        }
        if (has_printed_section) {
            std::cout << '\n';
        }
        if (!untracked_files_empty) {
            has_printed_section = true;
            std::cout << std::format("Untracked files:\n");
            for (const auto& path : untracked_files.value()) {
                std::cout << std::format("{}\n", path.string());
            }
        }
        return 0;
    }

    int run_config(std::span<const std::string_view> args) {
        if (args.size() != 3) {
            std::cerr << std::format("invalid number of arguments\n");
            return 1;
        }
        if (args[0] != "--user") {
            std::cerr << std::format("unsupported arguments:{}\n", args[0]);
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("failed to get current path: {}\n", ec.message());
            return 1;
        }
        const auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("failed to find hyperGit repository\n");
            return 1;
        }
        const auto identity = hyper::UserIdentity{
            .name = std::string{args[1]},
            .email = std::string{args[2]},
        };
        if (!repository->config().write_user_identity(identity)) {
            std::cerr << std::format("failed to write user identity\n");
            return 1;
        }
        return 0;
    }
    int run_restore(std::span<const std::string_view> args) {
        if (args.empty()) {
            std::cerr << std::format("missing arguments\n");
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("failed to get current path: {}\n", ec.message());
            return 1;
        }
        const auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("failed to find hyperGit repository\n");
            return 1;
        }
        std::vector<std::filesystem::path>paths;
        paths.reserve(args.size());
        for (const auto& path : args) {
            auto relative_path = repository->to_repo_path(current_path,path);
            if (!relative_path.has_value()) {
                std::cerr << std::format("failed to get relative path:{}\n", path);
                return 1;
            }
            paths.emplace_back(relative_path.value());
        }
        if (!hyper::restore_paths_from_index(repository.value(),paths)) {
            std::cerr << std::format("failed to restore paths\n");
            return 1;
        }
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
