#include "axios/storage/memory_store.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <nlohmann/json.hpp>

namespace axios::storage {

namespace {

struct StmtGuard {
    sqlite3_stmt* stmt = nullptr;
    ~StmtGuard() {
        if (stmt) sqlite3_finalize(stmt);
    }
};

std::string col_text(sqlite3_stmt* stmt, int col) {
    const unsigned char* txt = sqlite3_column_text(stmt, col);
    return txt ? reinterpret_cast<const char*>(txt) : "";
}

std::string to_lower_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

}  // namespace

MemoryStore::MemoryStore(std::filesystem::path db_path,
                         std::shared_ptr<IEmbeddingProvider> embedder)
    : db_path_(std::move(db_path)),
      embedder_(std::move(embedder)) {}

MemoryStore::~MemoryStore() {
    close();
}

core::Status MemoryStore::initialize() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_) {
        return core::Status::Ok();
    }

    std::error_code ec;
    if (db_path_.has_parent_path()) {
        std::filesystem::create_directories(db_path_.parent_path(), ec);
        if (ec) {
            return core::Error::make(core::ErrorCode::IoError,
                                     "Failed to create database directory",
                                     ec.message());
        }
    }

    if (sqlite3_open(db_path_.string().c_str(), &db_) != SQLITE_OK) {
        std::string err = db_ ? sqlite3_errmsg(db_) : "unknown error";
        close();
        return core::Error::make(core::ErrorCode::IoError,
                                 "Failed to open SQLite database: " + db_path_.string(),
                                 err);
    }

    const char* schema_sql = R"sql(
        PRAGMA journal_mode=WAL;
        PRAGMA foreign_keys=ON;
        CREATE TABLE IF NOT EXISTS memories (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            project TEXT NOT NULL DEFAULT 'default',
            session_id TEXT NOT NULL DEFAULT '',
            role TEXT NOT NULL DEFAULT 'note',
            content TEXT NOT NULL,
            tags TEXT NOT NULL DEFAULT '',
            created_at TEXT NOT NULL DEFAULT (datetime('now'))
        );
        CREATE INDEX IF NOT EXISTS idx_memories_project ON memories(project);
        CREATE TABLE IF NOT EXISTS memory_vectors (
            memory_id INTEGER PRIMARY KEY,
            dim INTEGER NOT NULL,
            embedding BLOB NOT NULL,
            FOREIGN KEY(memory_id) REFERENCES memories(id) ON DELETE CASCADE
        );
    )sql";

    char* errmsg = nullptr;
    if (sqlite3_exec(db_, schema_sql, nullptr, nullptr, &errmsg) != SQLITE_OK) {
        std::string msg = errmsg ? errmsg : "schema execution failed";
        sqlite3_free(errmsg);
        return core::Error::make(core::ErrorCode::InternalError,
                                 "Failed to initialize SQLite schema", msg);
    }

    return core::Status::Ok();
}

void MemoryStore::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

core::Result<std::int64_t> MemoryStore::add_memory(const std::string& content,
                                                   const std::string& tags,
                                                   const std::string& project,
                                                   const std::string& session_id,
                                                   const std::string& role) {
    if (content.empty()) {
        return core::Error::make(core::ErrorCode::InvalidArgument,
                                 "Memory content must not be empty");
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) {
        return core::Error::make(core::ErrorCode::InternalError, "MemoryStore not initialized");
    }

    StmtGuard ins;
    const char* sql =
        "INSERT INTO memories (project, session_id, role, content, tags) VALUES (?, ?, ?, ?, ?);";
    if (sqlite3_prepare_v2(db_, sql, -1, &ins.stmt, nullptr) != SQLITE_OK) {
        return core::Error::make(core::ErrorCode::InternalError, sqlite3_errmsg(db_));
    }

    sqlite3_bind_text(ins.stmt, 1, project.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins.stmt, 2, session_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins.stmt, 3, role.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins.stmt, 4, content.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins.stmt, 5, tags.c_str(), -1, SQLITE_TRANSIENT);

    if (sqlite3_step(ins.stmt) != SQLITE_DONE) {
        return core::Error::make(core::ErrorCode::InternalError, sqlite3_errmsg(db_));
    }

    const std::int64_t new_id = sqlite3_last_insert_rowid(db_);

    if (embedder_) {
        auto emb = embedder_->embed(content + " " + tags);
        if (emb.ok() && !emb.value().empty()) {
            StmtGuard vec_ins;
            const char* vec_sql =
                "INSERT OR REPLACE INTO memory_vectors (memory_id, dim, embedding) VALUES (?, ?, ?);";
            if (sqlite3_prepare_v2(db_, vec_sql, -1, &vec_ins.stmt, nullptr) == SQLITE_OK) {
                const auto& v = emb.value();
                sqlite3_bind_int64(vec_ins.stmt, 1, new_id);
                sqlite3_bind_int(vec_ins.stmt, 2, static_cast<int>(v.size()));
                sqlite3_bind_blob(vec_ins.stmt, 3, v.data(),
                                  static_cast<int>(v.size() * sizeof(float)), SQLITE_TRANSIENT);
                sqlite3_step(vec_ins.stmt);
            }
        }
    }

    return new_id;
}

core::Result<std::vector<MemoryRecord>> MemoryStore::list_memories(const std::string& project,
                                                                   std::size_t limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) {
        return core::Error::make(core::ErrorCode::InternalError, "MemoryStore not initialized");
    }

    StmtGuard q;
    const char* sql = project.empty()
                          ? "SELECT id, project, session_id, role, content, tags, created_at "
                            "FROM memories ORDER BY id DESC LIMIT ?;"
                          : "SELECT id, project, session_id, role, content, tags, created_at "
                            "FROM memories WHERE project = ? ORDER BY id DESC LIMIT ?;";
    if (sqlite3_prepare_v2(db_, sql, -1, &q.stmt, nullptr) != SQLITE_OK) {
        return core::Error::make(core::ErrorCode::InternalError, sqlite3_errmsg(db_));
    }

    if (project.empty()) {
        sqlite3_bind_int64(q.stmt, 1, static_cast<sqlite3_int64>(limit));
    } else {
        sqlite3_bind_text(q.stmt, 1, project.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q.stmt, 2, static_cast<sqlite3_int64>(limit));
    }

    std::vector<MemoryRecord> results;
    while (sqlite3_step(q.stmt) == SQLITE_ROW) {
        MemoryRecord rec;
        rec.id = sqlite3_column_int64(q.stmt, 0);
        rec.project = col_text(q.stmt, 1);
        rec.session_id = col_text(q.stmt, 2);
        rec.role = col_text(q.stmt, 3);
        rec.content = col_text(q.stmt, 4);
        rec.tags = col_text(q.stmt, 5);
        rec.created_at = col_text(q.stmt, 6);
        results.push_back(std::move(rec));
    }
    return results;
}

core::Result<std::vector<MemoryRecord>> MemoryStore::search_memories(const std::string& query,
                                                                     const std::string& project,
                                                                     std::size_t limit) const {
    if (query.empty()) {
        return core::Error::make(core::ErrorCode::InvalidArgument, "Search query must not be empty");
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) {
        return core::Error::make(core::ErrorCode::InternalError, "MemoryStore not initialized");
    }

    std::vector<float> q_vec;
    if (embedder_) {
        auto q_emb = embedder_->embed(query);
        if (q_emb.ok()) {
            q_vec = std::move(q_emb.value());
        }
    }

    StmtGuard q;
    const char* sql =
        project.empty()
            ? "SELECT m.id, m.project, m.session_id, m.role, m.content, m.tags, m.created_at, "
              "v.dim, v.embedding FROM memories m LEFT JOIN memory_vectors v ON m.id = v.memory_id;"
            : "SELECT m.id, m.project, m.session_id, m.role, m.content, m.tags, m.created_at, "
              "v.dim, v.embedding FROM memories m LEFT JOIN memory_vectors v ON m.id = v.memory_id "
              "WHERE m.project = ?;";

    if (sqlite3_prepare_v2(db_, sql, -1, &q.stmt, nullptr) != SQLITE_OK) {
        return core::Error::make(core::ErrorCode::InternalError, sqlite3_errmsg(db_));
    }
    if (!project.empty()) {
        sqlite3_bind_text(q.stmt, 1, project.c_str(), -1, SQLITE_TRANSIENT);
    }

    const std::string q_lower = to_lower_copy(query);
    std::vector<MemoryRecord> scored;

    while (sqlite3_step(q.stmt) == SQLITE_ROW) {
        MemoryRecord rec;
        rec.id = sqlite3_column_int64(q.stmt, 0);
        rec.project = col_text(q.stmt, 1);
        rec.session_id = col_text(q.stmt, 2);
        rec.role = col_text(q.stmt, 3);
        rec.content = col_text(q.stmt, 4);
        rec.tags = col_text(q.stmt, 5);
        rec.created_at = col_text(q.stmt, 6);

        double score = 0.0;
        if (!q_vec.empty() && sqlite3_column_type(q.stmt, 8) == SQLITE_BLOB) {
            const int dim = sqlite3_column_int(q.stmt, 7);
            const void* blob = sqlite3_column_blob(q.stmt, 8);
            const int bytes = sqlite3_column_bytes(q.stmt, 8);
            if (dim > 0 && blob && bytes == dim * static_cast<int>(sizeof(float))) {
                std::vector<float> doc_vec(static_cast<std::size_t>(dim));
                std::memcpy(doc_vec.data(), blob, static_cast<std::size_t>(bytes));
                score = cosine_similarity(q_vec, doc_vec);
            }
        }

        // Exact substring bonus
        const std::string hay = to_lower_copy(rec.content + " " + rec.tags);
        if (hay.find(q_lower) != std::string::npos) {
            score += 0.5;
        }

        if (score > 0.05) {
            rec.relevance_score = score;
            scored.push_back(std::move(rec));
        }
    }

    std::sort(scored.begin(), scored.end(), [](const MemoryRecord& a, const MemoryRecord& b) {
        return a.relevance_score > b.relevance_score;
    });
    if (scored.size() > limit) {
        scored.resize(limit);
    }
    return scored;
}

core::Status MemoryStore::delete_memory(std::int64_t id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) {
        return core::Error::make(core::ErrorCode::InternalError, "MemoryStore not initialized");
    }

    StmtGuard del;
    const char* sql = "DELETE FROM memories WHERE id = ?;";
    if (sqlite3_prepare_v2(db_, sql, -1, &del.stmt, nullptr) != SQLITE_OK) {
        return core::Error::make(core::ErrorCode::InternalError, sqlite3_errmsg(db_));
    }
    sqlite3_bind_int64(del.stmt, 1, id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) {
        return core::Error::make(core::ErrorCode::InternalError, sqlite3_errmsg(db_));
    }
    if (sqlite3_changes(db_) == 0) {
        return core::Error::make(core::ErrorCode::NotFound,
                                 "Memory ID not found: " + std::to_string(id));
    }
    return core::Status::Ok();
}

core::Status MemoryStore::export_json(const std::filesystem::path& output_path,
                                      const std::string& project) const {
    auto list = list_memories(project, 100000);
    if (!list) {
        return list.error();
    }

    nlohmann::json arr = nlohmann::json::array();
    for (const auto& m : list.value()) {
        arr.push_back({
            {"id", m.id},
            {"project", m.project},
            {"session_id", m.session_id},
            {"role", m.role},
            {"content", m.content},
            {"tags", m.tags},
            {"created_at", m.created_at}
        });
    }

    std::error_code ec;
    if (output_path.has_parent_path()) {
        std::filesystem::create_directories(output_path.parent_path(), ec);
    }
    std::ofstream f(output_path, std::ios::trunc);
    if (!f.is_open()) {
        return core::Error::make(core::ErrorCode::IoError,
                                 "Unable to write memory export: " + output_path.string());
    }
    f << nlohmann::json({{"memories", arr}}).dump(2) << '\n';
    return core::Status::Ok();
}

core::Result<std::size_t> MemoryStore::import_json(const std::filesystem::path& input_path) {
    std::ifstream f(input_path);
    if (!f.is_open()) {
        return core::Error::make(core::ErrorCode::NotFound,
                                 "Memory import file not found: " + input_path.string());
    }
    nlohmann::json root;
    try {
        f >> root;
    } catch (const nlohmann::json::parse_error& ex) {
        return core::Error::make(core::ErrorCode::ConfigError,
                                 "Malformed memory JSON", ex.what());
    }
    if (!root.is_object() || !root.contains("memories") || !root.at("memories").is_array()) {
        return core::Error::make(core::ErrorCode::ConfigError,
                                 "Expected 'memories' array in import JSON");
    }

    std::size_t imported = 0;
    for (const auto& item : root.at("memories")) {
        if (!item.is_object()) continue;
        const std::string content = item.value("content", "");
        if (content.empty()) continue;
        auto res = add_memory(
            content,
            item.value("tags", ""),
            item.value("project", "default"),
            item.value("session_id", ""),
            item.value("role", "note"));
        if (res.ok()) ++imported;
    }
    return imported;
}

}  // namespace axios::storage
