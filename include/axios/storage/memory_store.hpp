#pragma once

#include "axios/core/error.hpp"
#include "axios/storage/embedding.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;

namespace axios::storage {

struct MemoryRecord {
    std::int64_t id = 0;
    std::string project = "default";
    std::string session_id;
    std::string role = "note";
    std::string content;
    std::string tags;
    std::string created_at;
    double relevance_score = 0.0;
};

class MemoryStore {
public:
    explicit MemoryStore(std::filesystem::path db_path,
                         std::shared_ptr<IEmbeddingProvider> embedder =
                             std::make_shared<HashEmbeddingProvider>());
    ~MemoryStore();

    MemoryStore(const MemoryStore&) = delete;
    MemoryStore& operator=(const MemoryStore&) = delete;

    [[nodiscard]] core::Status initialize();
    void close();

    [[nodiscard]] core::Result<std::int64_t> add_memory(
        const std::string& content,
        const std::string& tags = "",
        const std::string& project = "default",
        const std::string& session_id = "",
        const std::string& role = "note");

    [[nodiscard]] core::Result<std::vector<MemoryRecord>> list_memories(
        const std::string& project = "",
        std::size_t limit = 50) const;

    [[nodiscard]] core::Result<std::vector<MemoryRecord>> search_memories(
        const std::string& query,
        const std::string& project = "",
        std::size_t limit = 10) const;

    [[nodiscard]] core::Status delete_memory(std::int64_t id);
    [[nodiscard]] core::Status export_json(const std::filesystem::path& output_path,
                                           const std::string& project = "") const;
    [[nodiscard]] core::Result<std::size_t> import_json(const std::filesystem::path& input_path);

private:
    mutable std::mutex mutex_;
    std::filesystem::path db_path_;
    std::shared_ptr<IEmbeddingProvider> embedder_;
    sqlite3* db_ = nullptr;
};

}  // namespace axios::storage
