#include "repository/reference.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include "object/object_id.hpp"
#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-reference-test-" + std::to_string(unique_suffix));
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

hyper::ObjectId object_id_from_hex(const std::string_view hex) {
    const auto object_id = hyper::ObjectId::from_hex(hex);
    EXPECT_TRUE(object_id.has_value());
    return *object_id;
}

hyper::Repository initialized_repository(
    const std::filesystem::path& work_tree
) {
    EXPECT_TRUE(hyper::init_repository(work_tree));
    const auto repository = hyper::find_repository(work_tree);
    EXPECT_TRUE(repository.has_value());
    return *repository;
}

void write_head(
    const hyper::Repository& repository,
    const std::string_view content
) {
    std::ofstream file(
        repository.metadata_dir / "HEAD",
        std::ios::binary | std::ios::trunc
    );
    ASSERT_TRUE(file.is_open());
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    ASSERT_TRUE(file.good());
}

void write_reference(
    const hyper::Repository& repository,
    const std::filesystem::path& reference_path,
    const std::string_view content
) {
    const auto path = repository.metadata_dir / reference_path;
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(file.is_open());
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    ASSERT_TRUE(file.good());
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.is_open());
    return {
        std::istreambuf_iterator<char>{file},
        std::istreambuf_iterator<char>{},
    };
}

} // namespace

TEST(ReferenceTest, ReadsCanonicalSymbolicHeadReference) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());

    const auto reference = repository.references().read_head();

    ASSERT_TRUE(reference.has_value());
    EXPECT_EQ(*reference, std::filesystem::path("refs") / "heads" / "main");
}

TEST(ReferenceTest, WritesCanonicalLocalBranchHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto reference_path = std::filesystem::path("refs") / "heads" / "feature";

    ASSERT_TRUE(repository.references().write_head(reference_path));

    EXPECT_EQ(read_file(repository.metadata_dir / "HEAD"), "ref: refs/heads/feature\n");
    EXPECT_EQ(repository.references().read_head(), std::optional{reference_path});
}

TEST(ReferenceTest, RejectsInvalidHeadTargetsWithoutReplacingExistingHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto head_path = repository.metadata_dir / "HEAD";
    const auto original_content = read_file(head_path);

    for (const auto& invalid_path : {
             std::filesystem::path("feature"),
             std::filesystem::path("refs") / "tags" / "v1",
             std::filesystem::path("refs") / "heads",
             std::filesystem::path("refs") / "heads" / "feature\\invalid",
             std::filesystem::path("refs") / "heads" / "feature\ninvalid",
             std::filesystem::path("refs") / "heads" / ".." / "objects",
         }) {
        EXPECT_FALSE(repository.references().write_head(invalid_path));
        EXPECT_EQ(read_file(head_path), original_content);
    }
}

TEST(ReferenceTest, RejectsMissingMalformedAndUnsafeHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto head_path = repository.metadata_dir / "HEAD";

    std::filesystem::remove(head_path);
    EXPECT_FALSE(repository.references().read_head().has_value());

    for (const auto content : {
             "ref: refs/heads/main",
             "ref: refs/heads/main\nextra",
             "ref: refs/../objects/object\n",
             "ref: ../outside\n",
             "ref: /absolute/path\n",
             "ref: refs\\heads\\main\n",
             "0123456789abcdef0123456789abcdef"
             "0123456789abcdef0123456789abcdef\n",
         }) {
        write_head(repository, content);
        EXPECT_FALSE(repository.references().read_head().has_value())
            << "accepted HEAD content: " << content;
    }
}

TEST(ReferenceTest, ReadsUnbornAndResolvedReferences) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto reference_path = std::filesystem::path("refs") / "heads" /
        "main";

    const auto unborn = repository.references().read(reference_path);
    ASSERT_TRUE(unborn.has_value());
    EXPECT_FALSE(unborn->object_id.has_value());

    const auto expected_id = object_id_from_hex(
        "00112233445566778899aabbccddeeff"
        "0123456789abcdef0123456789abcdef"
    );
    write_reference(
        repository,
        reference_path,
        expected_id.to_hex() + "\n"
    );

    const auto resolved = repository.references().read(reference_path);
    ASSERT_TRUE(resolved.has_value());
    ASSERT_TRUE(resolved->object_id.has_value());
    EXPECT_EQ(*resolved->object_id, expected_id);
}

TEST(ReferenceTest, ListsLocalBranchesInLexicographicOrderAndMarksCurrentBranch) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto first_id = object_id_from_hex(
        "11111111111111111111111111111111"
        "11111111111111111111111111111111"
    );
    const auto second_id = object_id_from_hex(
        "22222222222222222222222222222222"
        "22222222222222222222222222222222"
    );
    const auto third_id = object_id_from_hex(
        "33333333333333333333333333333333"
        "33333333333333333333333333333333"
    );

    ASSERT_TRUE(repository.references().update("refs/heads/zeta", first_id));
    ASSERT_TRUE(repository.references().update("refs/heads/feature", second_id));
    ASSERT_TRUE(repository.references().update("refs/heads/topic/ui", third_id));

    const auto branches = repository.references().list_local_branches();

    ASSERT_TRUE(branches.has_value());
    const auto& listed_branches = branches.value();
    ASSERT_EQ(listed_branches.size(), 4U);
    EXPECT_EQ(listed_branches.at(0).name, std::filesystem::path("feature"));
    EXPECT_FALSE(listed_branches.at(0).is_current);
    EXPECT_EQ(listed_branches.at(1).name, std::filesystem::path("main"));
    EXPECT_TRUE(listed_branches.at(1).is_current);
    EXPECT_EQ(listed_branches.at(2).name, std::filesystem::path("topic/ui"));
    EXPECT_FALSE(listed_branches.at(2).is_current);
    EXPECT_EQ(listed_branches.at(3).name, std::filesystem::path("zeta"));
    EXPECT_FALSE(listed_branches.at(3).is_current);
}

TEST(ReferenceTest, ListsCurrentBranchOnlyOnceWhenItsReferenceExists) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto main_id = object_id_from_hex(
        "44444444444444444444444444444444"
        "44444444444444444444444444444444"
    );
    ASSERT_TRUE(repository.references().update("refs/heads/main", main_id));

    const auto branches = repository.references().list_local_branches();

    ASSERT_TRUE(branches.has_value());
    const auto& listed_branches = branches.value();
    ASSERT_EQ(listed_branches.size(), 1U);
    EXPECT_EQ(listed_branches.front().name, std::filesystem::path("main"));
    EXPECT_TRUE(listed_branches.front().is_current);
}

TEST(ReferenceTest, RejectsUnsafePathsAndMalformedReferenceContents) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());

    for (const auto& unsafe_path : {
             std::filesystem::path("../outside"),
             std::filesystem::path("/absolute"),
             std::filesystem::path("refs") / ".." / "objects" / "object",
             std::filesystem::path("refs") / "heads" / "feature\\invalid",
         }) {
        EXPECT_FALSE(
            repository.references().read(unsafe_path).has_value()
        );
    }

    const auto reference_path = std::filesystem::path("refs") / "heads" /
        "main";
    for (const auto content : {
             "",
             "00112233445566778899aabbccddeeff"
             "0123456789abcdef0123456789abcdef",
             "00112233445566778899aabbccddeeff"
             "0123456789abcdef0123456789abcdef\nextra",
             "00112233445566778899AABBCCDDEEFF"
             "0123456789abcdef0123456789abcdef\n",
             "not-an-object-id\n",
         }) {
        write_reference(repository, reference_path, content);
        EXPECT_FALSE(
            repository.references().read(reference_path).has_value()
        ) << "accepted reference content: " << content;
    }
}

TEST(ReferenceTest, UpdatesReferenceUsingCanonicalObjectIdText) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto reference_path = std::filesystem::path("refs") / "heads" /
        "main";
    const auto expected_id = object_id_from_hex(
        "1234567890abcdef1234567890abcdef"
        "1234567890abcdef1234567890abcdef"
    );

    ASSERT_TRUE(repository.references().update(
        reference_path,
        expected_id
    ));

    const auto stored_path = repository.metadata_dir / reference_path;
    EXPECT_TRUE(std::filesystem::is_regular_file(stored_path));
    EXPECT_EQ(read_file(stored_path), expected_id.to_hex() + "\n");

    const auto actual = repository.references().read(reference_path);
    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(actual->object_id, std::optional<hyper::ObjectId>{expected_id});
}

TEST(ReferenceTest, ReplacesExistingReferenceAndRejectsUnsafeTargets) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto reference_path = std::filesystem::path("refs") / "heads" /
        "main";
    const auto first_id = object_id_from_hex(
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    );
    const auto second_id = object_id_from_hex(
        "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
        "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    );

    ASSERT_TRUE(repository.references().update(
        reference_path,
        first_id
    ));
    ASSERT_TRUE(repository.references().update(
        reference_path,
        second_id
    ));

    const auto actual = repository.references().read(reference_path);
    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(actual->object_id, std::optional<hyper::ObjectId>{second_id});

    EXPECT_FALSE(repository.references().update(
        std::filesystem::path("../outside"),
        first_id
    ));
    EXPECT_FALSE(repository.references().update(
        std::filesystem::path("/absolute"),
        first_id
    ));
    EXPECT_FALSE(repository.references().update(
        std::filesystem::path("refs") / "heads" / "feature\\invalid",
        first_id
    ));
    EXPECT_EQ(read_file(repository.metadata_dir / reference_path),
              second_id.to_hex() + "\n");
}

TEST(ReferenceTest, FailsWithoutReplacingReferenceDirectory) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto reference_path = std::filesystem::path("refs") / "heads" /
        "main";
    const auto target_path = repository.metadata_dir / reference_path;
    const auto object_id = object_id_from_hex(
        "cccccccccccccccccccccccccccccccc"
        "cccccccccccccccccccccccccccccccc"
    );

    ASSERT_TRUE(std::filesystem::create_directories(target_path));

    EXPECT_FALSE(repository.references().update(
        reference_path,
        object_id
    ));
    EXPECT_TRUE(std::filesystem::is_directory(target_path));
}
