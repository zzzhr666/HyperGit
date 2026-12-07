#include <hypergit/index/cache_file.hpp>

#include <fstream>
#include <limits>
#include <random>
#include <system_error>
#include <vector>


#include <hypergit/index/cache_codec.hpp>

namespace {
    class TempFileGuard {
    public:
        explicit TempFileGuard(std::filesystem::path path) : file_path_(std::move(path)), active_(true) {}

        ~TempFileGuard() {
            if (!active_) {
                return;
            }
            std::error_code ec;
            std::filesystem::remove(file_path_, ec);
        }

        void release() noexcept {
            active_ = false;
        }

    private:
        std::filesystem::path file_path_;
        bool active_;
    };

    std::optional<std::filesystem::path> generate_temp_path(const hyper::cache::fs::path& target_path) {
        static std::mt19937_64 generator(std::random_device{}());

        const auto parent = target_path.parent_path();
        const auto prefix = target_path.filename().string() + ".tmp.";

        for (int attempt = 0; attempt < 16; ++attempt) {
            auto candidate = parent / (prefix + std::to_string(generator()));
            std::error_code error;
            if (!hyper::cache::fs::exists(candidate, error) && !error) {
                return std::move(candidate);
            }
            if (error) {
                return std::nullopt;
            }
        }
        return std::nullopt;
    }
}

bool hyper::cache::write_cache_file(const fs::path& file_path, const CacheIndex& index) {
    const auto bytes = encode_cache(index);
    if (bytes.empty()) {
        return false;
    }

    auto tmp_file_opt = generate_temp_path(file_path);
    if (!tmp_file_opt.has_value()) {
        return false;
    }
    const auto& tmp_file = tmp_file_opt.value();
    TempFileGuard guard(tmp_file);
    std::ofstream out_file(tmp_file, std::ios::binary | std::ios::trunc);
    if (!out_file.is_open()) {
        return false;
    }
    out_file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out_file) {
        return false;
    }
    out_file.flush();
    if (!out_file) {
        return false;
    }
    out_file.close();
    if (out_file.bad()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp_file, file_path, ec);
    if (ec) {
        return false;
    }
    guard.release();
    return true;
}

std::optional<hyper::CacheIndex> hyper::cache::read_cache_file(const fs::path& file_path) {
    std::error_code error;

    if (!fs::exists(file_path, error) || error) {
        return std::nullopt;
    }

    if (!fs::is_regular_file(file_path, error) || error) {
        return std::nullopt;
    }

    const auto file_size = fs::file_size(file_path, error);
    if (error || file_size > std::numeric_limits<std::size_t>::max()) {
        return std::nullopt;
    }

    if (file_size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        return std::nullopt;
    }

    auto in_file = std::ifstream(file_path, std::ios::binary);
    if (!in_file.is_open()) {
        return std::nullopt;
    }

    std::vector<std::byte> bytes(file_size);
    in_file.read(
        reinterpret_cast<char*>(bytes.data()),
        static_cast<std::streamsize>(file_size)
    );
    if (!in_file || in_file.gcount() != static_cast<std::streamsize>(file_size)) {
        return std::nullopt;
    }

    return decode_cache(bytes);
}
