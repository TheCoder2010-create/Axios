#include "axios/storage/memory_store.hpp"

#include <filesystem>
#include <gtest/gtest.h>

namespace axios::storage::testing {

class MemoryStoreTest : public ::testing::Test {
protected:
    void SetUp() override {
        temp_dir_ = std::filesystem::temp_directory_path() / "axios_test_storage";
        std::filesystem::remove_all(temp_dir_);
        std::filesystem::create_directories(temp_dir_);
    }

    void TearDown() override {
        std::filesystem::remove_all(temp_dir_);
    }

    std::filesystem::path temp_dir_;
};

TEST_F(MemoryStoreTest, CrossSessionPersistenceAndVectorSearch) {
    const auto db_path = temp_dir_ / "axios.db";

    // Session 1 (e.g. Model A) saves memories
    {
        MemoryStore store1(db_path);
        ASSERT_TRUE(store1.initialize().ok());

        auto id1 = store1.add_memory(
            "User prefers C++20 with RAII and deterministic error handling",
            "cpp,preferences", "axios-project", "session-1", "assistant");
        ASSERT_TRUE(id1.ok());

        auto id2 = store1.add_memory(
            "RTX 4050 Laptop GPU has 6GB VRAM and Ada Lovelace sm_89 architecture",
            "hardware,gpu", "axios-project", "session-1", "system");
        ASSERT_TRUE(id2.ok());
    }

    // Session 2 (e.g. Model B) opens the same DB and retrieves relevant context
    {
        MemoryStore store2(db_path);
        ASSERT_TRUE(store2.initialize().ok());

        auto listed = store2.list_memories("axios-project", 10);
        ASSERT_TRUE(listed.ok());
        EXPECT_EQ(listed.value().size(), 2U);

        auto results = store2.search_memories("RTX 4050 VRAM GPU", "axios-project", 5);
        ASSERT_TRUE(results.ok());
        ASSERT_FALSE(results.value().empty());
        EXPECT_NE(results.value()[0].content.find("RTX 4050"), std::string::npos);

        // Export and delete
        const auto export_path = temp_dir_ / "export.json";
        ASSERT_TRUE(store2.export_json(export_path, "axios-project").ok());
        EXPECT_TRUE(std::filesystem::exists(export_path));

        ASSERT_TRUE(store2.delete_memory(results.value()[0].id).ok());
        auto after_del = store2.list_memories("axios-project", 10);
        ASSERT_TRUE(after_del.ok());
        EXPECT_EQ(after_del.value().size(), 1U);
    }
}

TEST_F(MemoryStoreTest, RejectsEmptyContentAndMissingDelete) {
    MemoryStore store(temp_dir_ / "err.db");
    ASSERT_TRUE(store.initialize().ok());

    EXPECT_FALSE(store.add_memory("").ok());
    EXPECT_FALSE(store.search_memories("").ok());
    auto del = store.delete_memory(9999);
    EXPECT_FALSE(del.ok());
    EXPECT_EQ(del.error().code, core::ErrorCode::NotFound);
}

}  // namespace axios::storage::testing
