#include "repository/config.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-config-test-" + std::to_string(unique_suffix));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

hyper::Repository initialized_repository(
    const std::filesystem::path& work_tree
) {
    EXPECT_TRUE(hyper::init_repository(work_tree));
    const auto repository = hyper::find_repository(work_tree);
    EXPECT_TRUE(repository.has_value());
    return *repository;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.is_open());
    return {
        std::istreambuf_iterator<char>{file},
        std::istreambuf_iterator<char>{},
    };
}

void write_file(
    const std::filesystem::path& path,
    const std::string_view content
) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(file.is_open());
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    ASSERT_TRUE(file.good());
}

} // namespace

TEST(ConfigTest, WritesAndReadsUserIdentityUsingCanonicalFormat) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const hyper::UserIdentity expected{
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    };

    ASSERT_TRUE(repository.config().write_user_identity(expected));

    const auto config_path = repository.metadata_dir / "config";
    EXPECT_EQ(
        read_file(config_path),
        "[user]\n"
        "name = Ada Lovelace\n"
        "email = ada@example.com\n"
    );

    const auto actual = repository.config().read_user_identity();
    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(actual->name, expected.name);
    EXPECT_EQ(actual->email, expected.email);
}

TEST(ConfigTest, ReplacesExistingUserIdentity) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());

    ASSERT_TRUE(repository.config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    ASSERT_TRUE(repository.config().write_user_identity({
        .name = "Grace Hopper",
        .email = "grace@example.com",
    }));

    const auto actual = repository.config().read_user_identity();
    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(actual->name, "Grace Hopper");
    EXPECT_EQ(actual->email, "grace@example.com");
}

TEST(ConfigTest, ReadsUserIdentityWithWhitespaceAroundRecords) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());

    write_file(
        repository.metadata_dir / hyper::ConfigFileName,
        "\n"
        " \t[user]  \n"
        "  name\t =  Ada Lovelace  \n"
        "\temail = ada=work@example.com \t\n"
        "\n"
    );

    const auto actual = repository.config().read_user_identity();

    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(actual->name, "Ada Lovelace");
    EXPECT_EQ(actual->email, "ada=work@example.com");
}

TEST(ConfigTest, RejectsMissingMalformedAndInvalidUserIdentity) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto config_path = repository.metadata_dir / "config";

    EXPECT_FALSE(repository.config().read_user_identity().has_value());

    for (const auto malformed : {
             "",
             "[user]\nname = Ada Lovelace\n",
             "[user]\nemail = ada@example.com\n",
             "[user]\nname = Ada\nemail = ada@example.com\nextra\n",
             "[user]\nname Ada\nemail = ada@example.com\n",
             "[user]\nname = \nemail = ada@example.com\n",
             "[user]\nname = Ada\nemail = \n",
             "[user]\nname = Ada <Lovelace>\nemail = ada@example.com\n",
         }) {
        write_file(config_path, malformed);
        EXPECT_FALSE(repository.config().read_user_identity().has_value())
            << "accepted config: " << malformed;
    }

    const hyper::UserIdentity valid{
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    };
    ASSERT_TRUE(repository.config().write_user_identity(valid));
    const auto canonical_content = read_file(config_path);

    for (const auto& invalid : std::array{
             hyper::UserIdentity{
                 .name = "",
                 .email = "ada@example.com",
             },
             hyper::UserIdentity{
                 .name = "Ada\nLovelace",
                 .email = "ada@example.com",
             },
             hyper::UserIdentity{
                 .name = "Ada <Lovelace>",
                 .email = "ada@example.com",
             },
             hyper::UserIdentity{
                 .name = "Ada Lovelace",
                 .email = "",
             },
             hyper::UserIdentity{
                 .name = "Ada Lovelace",
                 .email = "ada@example.com\r",
             },
             hyper::UserIdentity{
                 .name = "Ada Lovelace",
                 .email = "ada<@example.com",
             },
         }) {
        EXPECT_FALSE(repository.config().write_user_identity(invalid));
        EXPECT_EQ(read_file(config_path), canonical_content);
    }
}
