#include "hypergit/command/command.hpp"

#include <array>
#include <filesystem>
#include <format>
#include <iostream>

#include "hypergit/repository/repository.hpp"

namespace {
    using Handler = int (*)(std::span<const std::string_view> args);

    struct CommandEntry {
        std::string_view name;
        Handler handler;
    };

    int run_init(std::span<const std::string_view> args);

    constexpr std::array Commands = {
        CommandEntry{.name = "init", .handler = run_init}
    };


    int run_init(const std::span<const std::string_view> args) {
        if (args.size() > 1) {
            std::cerr << std::format("too many arguments");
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
