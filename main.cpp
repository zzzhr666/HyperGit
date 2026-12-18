#include "command/command.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {
    void print_usage() {
        std::cout << R"(Usage:
  hyperGit <command> [<args>]

Commands:
  init [<path>]                    Initialize a HyperGit repository.
  config --user <name> <email>     Set the repository user identity.
  add <path>...                    Add files or recursively add directories to the index.
  commit -m <message>              Create a commit from the current index.
  log                              Show commit history.
  status                           Show staged, unstaged, and untracked changes.
  restore [--staged] <path>...     Restore paths to the work tree or index.
  branch [<name>]                  List local branches or create one at the current HEAD.
  switch <branch>                  Switch to an existing local branch.
  switch -c <new-branch>           Create and switch to a new local branch.
  merge <branch>                   Merge an existing local branch into the current branch.

Options:
  -h, --help                       Show this help message.
  -v, --version                    Show HyperGit version information.

HyperGit is a Git-inspired version control system for learning.
)";
    }
}

int main(const int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "error: no command was provided\n";
        print_usage();
        return 1;
    }

    std::string first_arg(argv[1]);
    std::ranges::transform(first_arg, first_arg.begin(), [](const unsigned char c) { return std::tolower(c); });

    if (argc == 2 && (first_arg == "-h" || first_arg == "--help")) {
        print_usage();
        return 0;
    }

    if (argc == 2 && (first_arg == "-v" || first_arg == "--version")) {
        std::cout << "HyperGit Version 1.0 development build\n";
        return 0;
    }

    const std::vector<std::string_view> command_args(argv + 2, argv + argc);
    return hyper::command::dispatch(first_arg, command_args);
}
