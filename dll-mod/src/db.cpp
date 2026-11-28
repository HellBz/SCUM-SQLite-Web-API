#include "db.h"

#include <sqlite3.h>

#include <cctype>
#include <chrono>
#include <memory>
#include <thread>

namespace scumapi::db {

using nlohmann::json;

namespace {

constexpr int kMaxRetries = 3;
constexpr int kBusyTimeoutMs = 5000;

bool is_space_or_linecomment(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }

// Skips leading whitespace and SQL comments (-- line comments and /* block comments */).
size_t skip_leading_noise(const std::string& sql) {
    size_t i = 0;
    while (i < sql.size()) {
        if (is_space_or_linecomment(sql[i])) {
            ++i;
        } else if (i + 1 < sql.size() && sql[i] == '-' && sql[i + 1] == '-') {
            const auto pos = sql.find('\n', i);
            if (pos == std::string::npos) return sql.size();
            i = pos + 1;
        } else if (i + 1 < sql.size() && sql[i] == '/' && sql[i + 1] == '*') {
            const auto pos = sql.find("*/", i + 2);
            if (pos == std::string::npos) return sql.size();
            i = pos + 2;
        } else {
            break;
        }
    }
    return i;
}

bool starts_with_ci(const std::string& sql, size_t pos, const char* keyword) {
    size_t k = 0;
    while (keyword[k] != '\0') {
        if (pos + k >= sql.size()) return false;
        const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(sql[pos + k])));
        const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(keyword[k])));
        if (a != b) return false;
        ++k;
    }
    // Keyword must be followed by a non-identifier character.
    if (pos + k < sql.size()) {
        const char next = sql[pos + k];
        if (std::isalnum(static_cast<unsigned char>(next)) || next == '_') return false;
    }
    return true;
}

std::string base64_encode(const unsigned char* data, size_t len) {
    static const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        const unsigned int b0 = data[i];
        const unsigned int b1 = (i + 1 < len) ? data[i + 1] : 0;
        const unsigned int b2 = (i + 2 < len) ? data[i + 2] : 0;
        out.push_back(alphabet[(b0 >> 2) & 0x3F]);
        out.push_back(alphabet[((b0 << 4) | (b1 >> 4)) & 0x3F]);
        out.push_back(i + 1 < len ? alphabet[((b1 << 2) | (b2 >> 6)) & 0x3F] : '=');
        out.push_back(i + 2 < len ? alphabet[b2 & 0x3F] : '=');
    }
    return out;
}

struct SqliteCloser {
    void operator()(sqlite3* db) const {
        if (db) sqlite3_close_v2(db);
    }
};

// Opens a read-only connection. Returns nullptr on failure.
sqlite3* open_readonly(const std::string& db_path) {
    sqlite3* db = nullptr;
    const int rc = sqlite3_open_v2(db_path.c_str(), &db,
                                   SQLITE_OPEN_READONLY | SQLITE_OPEN_FULLMUTEX, nullptr);
    if (rc != SQLITE_OK) {
        if (db) sqlite3_close_v2(db);
        return nullptr;
    }
    sqlite3_busy_timeout(db, kBusyTimeoutMs);
    return db;
}

json column_value(sqlite3_stmt* stmt, int col) {
    switch (sqlite3_column_type(stmt, col)) {
        case SQLITE_INTEGER:
            return sqlite3_column_int64(stmt, col);
        case SQLITE_FLOAT:
            return sqlite3_column_double(stmt, col);
        case SQLITE_TEXT:
            return reinterpret_cast<const char*>(sqlite3_column_text(stmt, col));
        case SQLITE_BLOB: {
            const auto* data = static_cast<const unsigned char*>(sqlite3_column_blob(stmt, col));
            const int len = sqlite3_column_bytes(stmt, col);
            if (!data || len <= 0) return "";
            return json{{"$blob_base64", base64_encode(data, static_cast<size_t>(len))}};
        }
        case SQLITE_NULL:
        default:
            return nullptr;
    }
}

// Executes sql on an already-open connection, collecting rows into a JSON array.
// step_limit caps the number of rows (0 = unlimited).
QueryResult execute(sqlite3* db, const std::string& sql, int step_limit) {
    QueryResult result;

    sqlite3_stmt* stmt = nullptr;
    const int rc = sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        result.error = std::string("SQLite prepare error: ") + sqlite3_errmsg(db);
        result.error_status = 400;
        return result;
    }
    if (!stmt) {
        result.error = "empty statement";
        result.error_status = 400;
        return result;
    }

    struct StmtGuard {
        sqlite3_stmt* s;
        ~StmtGuard() { if (s) sqlite3_finalize(s); }
    } guard{stmt};

    const int col_count = sqlite3_column_count(stmt);
    int rows_read = 0;
    while (true) {
        const int step = sqlite3_step(stmt);
        if (step == SQLITE_ROW) {
            if (step_limit > 0 && rows_read >= step_limit) {
                break;
            }
            json row = json::object();
            for (int c = 0; c < col_count; ++c) {
                const char* name = sqlite3_column_name(stmt, c);
                row[name ? name : ("col" + std::to_string(c))] = column_value(stmt, c);
            }
            result.rows.push_back(std::move(row));
            ++rows_read;
        } else if (step == SQLITE_DONE) {
            break;
        } else {
            result.error = std::string("SQLite step error: ") + sqlite3_errmsg(db);
            result.error_status = (step == SQLITE_BUSY || step == SQLITE_LOCKED) ? 503 : 400;
            return result;
        }
    }

    result.ok = true;
    return result;
}

} // namespace

bool is_read_only_query(const std::string& sql) {
    const size_t pos = skip_leading_noise(sql);
    if (pos >= sql.size()) return false;
    return starts_with_ci(sql, pos, "SELECT") || starts_with_ci(sql, pos, "WITH") ||
           starts_with_ci(sql, pos, "EXPLAIN");
}

QueryResult run_query(const std::string& db_path, const std::string& sql, int max_rows) {
    QueryResult result;

    for (int attempt = 0; attempt < kMaxRetries; ++attempt) {
        sqlite3* raw = open_readonly(db_path);
        if (!raw) {
            result.error = "cannot open database (read-only): " + db_path;
            result.error_status = 500;
            return result;
        }
        std::unique_ptr<sqlite3, SqliteCloser> db(raw);

        result = execute(raw, sql, max_rows);
        if (result.ok) {
            return result;
        }

        const bool busy = result.error.find("locked") != std::string::npos ||
                          result.error.find("busy") != std::string::npos;
        if (!busy) {
            return result; // permanent error, no retry
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200 * (attempt + 1)));
    }

    if (!result.ok && result.error.empty()) {
        result.error = "database is locked";
        result.error_status = 503;
    }
    return result;
}

nlohmann::json list_tables(const std::string& db_path) {
    auto res = run_query(db_path,
                         "SELECT name, type FROM sqlite_master WHERE type IN ('table','view') "
                         "AND name NOT LIKE 'sqlite_%' ORDER BY name",
                         0);
    if (!res.ok) return json::array();
    return res.rows;
}

bool table_exists(const std::string& db_path, const std::string& table) {
    // Table names can't be parameterized, so validate strictly: alphanumeric + underscore only.
    for (char c : table) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
    }
    auto res = run_query(db_path,
                         "SELECT COUNT(*) AS n FROM sqlite_master WHERE name='" + table +
                             "' AND type IN ('table','view')",
                         1);
    if (!res.ok || res.rows.empty()) return false;
    return res.rows[0].value("n", 0) > 0;
}

nlohmann::json describe_table(const std::string& db_path, const std::string& table) {
    if (!table_exists(db_path, table)) return json::array();
    // PRAGMA table_info can't use bound parameters either; the name is validated in table_exists.
    sqlite3* raw = open_readonly(db_path);
    if (!raw) return json::array();
    std::unique_ptr<sqlite3, SqliteCloser> db(raw);

    json cols = json::array();
    auto res = execute(raw, "PRAGMA table_info(" + table + ")", 0);
    if (res.ok) {
        for (auto& row : res.rows) {
            cols.push_back({
                {"name", row.value("name", "")},
                {"type", row.value("type", "")},
                {"notnull", row.value("notnull", 0) != 0},
                {"primary_key", row.value("pk", 0) != 0},
            });
        }
    }
    return cols;
}

} // namespace scumapi::db
