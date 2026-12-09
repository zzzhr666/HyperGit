#pragma once

#include <filesystem>
#include <utility>
#include <optional>
namespace hyper {
    class TempFileGuard {
    public:
        explicit TempFileGuard(std::filesystem::path path)
            : file_path_(std::move(path)) {}

        TempFileGuard(const TempFileGuard&) = delete;
        TempFileGuard& operator=(const TempFileGuard&) = delete;

        ~TempFileGuard() {
            if (!active_) {
                return;
            }

            std::error_code error;
            std::filesystem::remove(file_path_, error);
        }

        void release() noexcept {
            active_ = false;
        }

    private:
        std::filesystem::path file_path_;
        bool active_{true};
    };
    std::optional<std::filesystem::path> generate_temp_path(const std::filesystem::path& target_path);
}
