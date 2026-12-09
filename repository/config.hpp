#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace hyper {
    struct UserIdentity {
        std::string name;
        std::string email;
    };

    constexpr std::string_view ConfigFileName = "config";

    class RepositoryConfig {
    public:
        explicit RepositoryConfig(std::filesystem::path metadata_dir);

        std::optional<UserIdentity> read_user_identity() const;

        bool write_user_identity(const UserIdentity& user_identity) const;

    private:
        std::filesystem::path metadata_dir_;
    };

}
