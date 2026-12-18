#include "command/command.hpp"

#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <iostream>
#include <vector>

#include "index/staging.hpp"
#include "object/commit.hpp"
#include "repository/branch_service.hpp"
#include "repository/commit_service.hpp"
#include "repository/history_service.hpp"
#include "repository/ignore_rules.hpp"
#include "repository/merge_service.hpp"
#include "repository/read_tree_service.hpp"
#include "repository/repository.hpp"
#include "repository/restore_service.hpp"
#include "repository/status_service.hpp"
#include "repository/switch_service.hpp"
#include "repository/work_tree_scan.hpp"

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
    int run_branch(std::span<const std::string_view> args);
    int run_switch(std::span<const std::string_view> args);
    int run_merge(std::span<const std::string_view> args);


    constexpr std::array Commands = {
        CommandEntry{.name = "init", .handler = run_init},
        CommandEntry{.name = "add", .handler = run_add},
        CommandEntry{.name = "commit", .handler = run_commit},
        CommandEntry{.name = "log", .handler = run_log},
        CommandEntry{.name = "status", .handler = run_status},
        CommandEntry{.name = "config", .handler = run_config},
        CommandEntry{.name = "restore", .handler = run_restore},
        CommandEntry{.name = "branch", .handler = run_branch},
        CommandEntry{.name = "switch", .handler = run_switch},
        CommandEntry{.name = "merge", .handler = run_merge},
    };

    void print_commit_record(const hyper::CommitRecord& record) {
        const auto& commit = record.commit;
        std::cout << std::format("commit {}\n", record.id.to_hex());
        std::cout << std::format("Author: {} <{}>\n", commit.author.name, commit.author.email);
        std::cout << std::format("Date: {} {}\n", commit.author.timestamp, hyper::format_offset_hhmm(commit.author.utc_offset_minutes));
        std::cout << std::format("\n{}\n\n", commit.message);
    }

    int run_init(const std::span<const std::string_view> args) {
        if (args.size() > 1) {
            std::cerr << "error: 'init' accepts at most one path\n"
                "usage: hyperGit init [<path>]\n";
            return 1;
        }
        const std::filesystem::path path = args.empty() ? std::filesystem::current_path() : args.front();
        if (!hyper::init_repository(path)) {
            std::cerr << std::format("error: could not initialize a repository at '{}'\nhint: ensure the path is writable and is not an existing regular file\n", path.string());
            return 1;
        }
        std::cout << std::format("Initialized repository: {}\n", path.string());
        return 0;
    }

    int run_add(const std::span<const std::string_view> args) {
        if (args.empty()) {
            std::cerr << "error: 'add' requires at least one path\n"
                "usage: hyperGit add <path>...\n";
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        const auto repository_opt = hyper::find_repository(current_path);
        if (!repository_opt.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\nhint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        const auto& repository = repository_opt.value();

        const auto rules = hyper::IgnoreRules::load(repository.work_tree);
        if (!rules.has_value()) {
            std::cerr << std::format("warning: could not load {}; no user ignore rules will be applied\n", hyper::IgnoreFileName);
        }
        std::vector<std::filesystem::path> input_paths;
        input_paths.reserve(args.size());
        for (const auto arg : args) {
            input_paths.emplace_back(arg);
        }
        const auto files = hyper::collect_staging_paths(repository, current_path, input_paths, rules);
        if (!files.has_value()) {
            std::cerr << std::format("error: could not expand paths for staging\n");
            return 1;
        }

        std::vector<hyper::CacheEntry> upserts;
        std::vector<std::filesystem::path> removals;
        upserts.reserve(files->size());
        for (const auto [file ,kind] : files.value()) {
            if (kind == hyper::StagingPathKind::Removal) {
                removals.emplace_back(file);
                continue;
            }
            auto entry_opt = repository.index().stage_file(repository.work_tree, file);
            if (!entry_opt.has_value()) {
                std::cerr << std::format("error: could not stage '{}'\n", file.generic_string());
                return 1;
            }
            upserts.emplace_back(entry_opt.value());
        }
        if (!repository.index().update(upserts, removals)) {
            std::cerr << "error: could not update the index\n"
                "hint: the index may be unreadable or the repository metadata directory may not be writable\n";
            return 1;
        }
        return 0;
    }

    int run_commit(const std::span<const std::string_view> args) {
        if (args.size() != 2) {
            std::cerr << "error: 'commit' requires exactly one message\n"
                "usage: hyperGit commit -m <message>\n";
            return 1;
        }
        if (args.front() != "-m") {
            std::cerr << std::format("error: unsupported commit option '{}'\nusage: hyperGit commit -m <message>\n", args.front());
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        const auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\nhint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        auto config_opt = repository->config().read_user_identity();
        if (!config_opt.has_value()) {
            std::cerr << "error: no valid repository user identity is configured\n"
                "hint: run 'hyperGit config --user <name> <email>' first\n";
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
            std::cerr << "error: could not create commit from the current index\n"
                "hint: add at least one file and verify that repository metadata is writable\n";
            return 1;
        }
        std::cout << std::format("{}\n", object_id.value().to_hex());
        return 0;
    }


    int run_log(const std::span<const std::string_view> args) {
        if (!args.empty()) {
            std::cerr << "error: 'log' does not accept arguments\n"
                "usage: hyperGit log\n";
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\nhint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        auto commits_opt = hyper::read_history_from_head(repository.value());
        if (!commits_opt.has_value()) {
            std::cerr << "error: could not read commit history\n"
                "hint: HEAD or a referenced commit may be malformed or missing\n";
            return 1;
        }
        for (const auto& commit : commits_opt.value()) {
            print_commit_record(commit);
        }
        return 0;
    }

    int run_status(std::span<const std::string_view> args) {
        if (!args.empty()) {
            std::cerr << "error: 'status' does not accept arguments\n"
                "usage: hyperGit status\n";
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\nhint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        auto index_changes = hyper::read_index_change_from_HEAD(repository.value());
        if (!index_changes.has_value()) {
            std::cerr << "error: could not compare the index with HEAD\n"
                "hint: the index, HEAD, or a referenced object may be malformed or missing\n";
            return 1;
        }
        auto worktree_changes_opt = hyper::read_work_tree_changes(repository.value());
        if (!worktree_changes_opt.has_value()) {
            std::cerr << "error: could not inspect tracked files in the working tree\n";
            return 1;
        }
        auto untracked_files = hyper::read_untracked_files(repository.value());
        if (!untracked_files.has_value()) {
            std::cerr << "error: could not enumerate untracked files in the working tree\n";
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
                    std::cerr << std::format("error: encountered an unsupported staged change kind for '{}'\n", path.string());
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
                    std::cerr << std::format("error: encountered an unsupported working-tree change kind for '{}'\n", path.string());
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
            std::cerr << "error: 'config --user' requires a name and an email address\n"
                "usage: hyperGit config --user <name> <email>\n";
            return 1;
        }
        if (args[0] != "--user") {
            std::cerr << std::format("error: unsupported config option '{}'\nusage: hyperGit config --user <name> <email>\n", args[0]);
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        const auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\nhint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        const auto identity = hyper::UserIdentity{
            .name = std::string{args[1]},
            .email = std::string{args[2]},
        };
        if (!repository->config().write_user_identity(identity)) {
            std::cerr << "error: could not write repository user identity\n"
                "hint: ensure the repository metadata directory is writable\n";
            return 1;
        }
        return 0;
    }

    int run_restore(std::span<const std::string_view> args) {
        if (args.empty()) {
            std::cerr << "error: 'restore' requires at least one path\n"
                "usage: hyperGit restore [--staged] <path>...\n";
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        const auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\nhint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        bool is_selective{false};
        if (args.front() == "--staged") {
            args = args.subspan(1);
            is_selective = true;
            if (args.empty()) {
                std::cerr << "error: 'restore --staged' requires at least one path\n"
                    "usage: hyperGit restore --staged <path>...\n";
                return 1;
            }
        }
        std::vector<std::filesystem::path> paths;
        paths.reserve(args.size());
        for (const auto& path : args) {
            auto relative_path = repository->to_repo_path(current_path, path);
            if (!relative_path.has_value()) {
                std::cerr << std::format("error: cannot restore '{}': the path resolves outside this repository\n", path);
                return 1;
            }
            paths.emplace_back(relative_path.value());
        }
        if (is_selective) {
            const auto head_path = repository->references().read_head();
            if (!head_path.has_value()) {
                std::cerr << "error: could not read the HEAD symbolic reference\n";
                return 1;
            }
            const auto head = repository->references().read(head_path.value());
            if (!head.has_value()) {
                std::cerr << std::format("error: could not read the branch reference '{}'\n", head_path->generic_string());
                return 1;
            }
            const auto& object_id = head->object_id;
            if (!object_id.has_value()) {
                std::cerr << "error: cannot restore the index from an unborn HEAD\n"
                    "hint: create a commit first\n";
                return 1;
            }
            auto commit = hyper::read_commit(repository->objects(), object_id.value());
            if (!commit.has_value()) {
                std::cerr << std::format("error: could not read HEAD commit '{}'\n", object_id->to_hex());
                return 1;
            }
            if (!hyper::replace_index_from_tree(repository.value(), commit.value().tree, paths)) {
                std::cerr << "error: could not restore the requested paths to the index\n"
                    "hint: each path must exist in HEAD or in the current index\n";
                return 1;
            }
            return 0;
        }
        if (!hyper::restore_paths_from_index(repository.value(), paths)) {
            std::cerr << "error: could not restore the requested paths to the working tree\n"
                "hint: each path must exist in the current index and its blob must be readable\n";
            return 1;
        }
        return 0;
    }

    int run_branch(std::span<const std::string_view> args) {
        constexpr std::string_view current_mark = "-> ";
        constexpr std::string_view default_mark = "   ";
        if (args.size() > 1) {
            std::cerr << "error: 'branch' accepts at most one branch name\n"
                "usage: hyperGit branch [<name>]\n";
            return 1;
        }
        std::error_code ec;
        auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\n"
                                     "hint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        if (args.empty()) {
            auto branches_opt = repository->references().list_local_branches();
            if (!branches_opt.has_value()) {
                std::cerr << "error: could not list local branches\n"
                    "hint: ensure HEAD and local branch references are readable\n";
                return 1;
            }
            for (const auto& branches = branches_opt.value();
                 const auto& [branch_name,is_current] : branches) {
                std::cout << std::format("{}{}\n", is_current ? current_mark : default_mark, branch_name.generic_string());
            }
            return 0;
        }
        if (!hyper::create_branch(repository.value(), args[0])) {
            std::cerr << std::format("error: could not create branch '{}'\n"
                                     "hint: ensure the name is valid and unused, and that HEAD points to an existing commit\n", args[0]);
            return 1;
        }
        return 0;
    }

    int run_switch(const std::span<const std::string_view> args) {
        if (args.empty()) {
            std::cerr << "error: 'switch' requires a branch name or '-c <new-branch>'\n"
                "usage: hyperGit switch <branch>\n"
                "       hyperGit switch -c <new-branch>\n";
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        const auto repository = hyper::find_repository(current_path);
        if (!repository.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\n"
                                     "hint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        if (args.size() == 1) {
            if (!hyper::switch_branch(repository.value(), args[0])) {
                std::cerr << std::format("error: could not switch to branch '{}'\n"
                                         "hint: ensure the branch exists, tracked files and the index are clean, and no untracked path conflicts with the target branch\n",
                                         args[0]);
                return 1;
            }
            std::cout << std::format("switched to branch '{}'\n", args[0]);
            return 0;
        }
        if (args.size() != 2 || args.front() != "-c") {
            std::cerr << "error: invalid 'switch' arguments\n"
                "usage: hyperGit switch <branch>\n"
                "       hyperGit switch -c <new-branch>\n";
            return 1;
        }
        if (!hyper::create_and_switch_branch(repository.value(), args[1])) {
            std::cerr << std::format("error: could not create and switch to branch '{}'\n"
                                     "hint: ensure the name is valid and unused, and that HEAD is valid\n", args[1]);
            return 1;
        }
        std::cout << std::format("created and switched to branch '{}'\n", args[1]);
        return 0;
    }

    int run_merge(std::span<const std::string_view> args) {
        if (args.size() != 1) {
            std::cerr << "error: 'merge' requires exactly one branch name\n"
                "usage: hyperGit merge <branch>\n";
            return 1;
        }
        std::error_code ec;
        const auto current_path = std::filesystem::current_path(ec);
        if (ec) {
            std::cerr << std::format("error: could not determine the current working directory: {}\n", ec.message());
            return 1;
        }
        auto repository_opt = hyper::find_repository(current_path);
        if (!repository_opt.has_value()) {
            std::cerr << std::format("error: no HyperGit repository found from '{}'\n"
                                     "hint: run 'hyperGit init' to create one\n", current_path.string());
            return 1;
        }
        const auto& repository = repository_opt.value();
        auto ref_path = std::filesystem::path{"refs"} / "heads" / args.front();
        auto target_ref = repository.references().read(ref_path);
        if (!target_ref.has_value()) {
            std::cerr << std::format("error: could not read branch '{}'\n"
                                     "hint: ensure the branch name is valid and its reference is readable\n", args.front());
            return 1;
        }
        if (!target_ref.value().object_id.has_value()) {
            std::cerr << std::format("error: branch '{}' has no commits to merge\n"
                                     "hint: create a commit on that branch first\n", args.front());
            return 1;
        }
        switch (hyper::merge_into_current_branch(repository, target_ref.value().object_id.value())) {
        case hyper::MergeResult::AlreadyUpToDate:
            std::cout << "Already up to date.\n";
            return 0;
        case hyper::MergeResult::FastForward:
            std::cout << std::format("Fast-forwarded to branch '{}'.\n", args.front());
            return 0;
        case hyper::MergeResult::ThreeWayMergeRequired:
            std::cerr << "error: merge has conflicts; automatic conflict resolution is not supported yet\n"
                "hint: no changes were made\n";
            return 1;
        case hyper::MergeResult::ThreeWayMergePrepared:
            std::cout << "Merge prepared.\n"
                "hint: run 'hyperGit commit -m <message>' to create the merge commit.\n";
            return 0;
        case hyper::MergeResult::UnrelatedHistory:
            std::cerr << "error: cannot merge unrelated histories\n";
            return 1;
        case hyper::MergeResult::MultipleMergeBase:
            std::cerr << "error: cannot merge because multiple best common ancestors are not supported\n";
            return 1;
        case hyper::MergeResult::Failed:
            std::cerr << std::format("error: could not merge branch '{}'\n"
                                     "hint: ensure tracked files and the index are clean, no untracked path conflicts with the merge result, and repository objects are readable\n",
                                     args.front());
            return 1;
        default:
            return 1;
        }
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
        std::cerr << std::format("error: unknown command '{}'\nhint: run 'hyperGit --help' to list supported commands\n", command);
        return 1;
    }
}
