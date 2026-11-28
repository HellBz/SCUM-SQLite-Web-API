#pragma once

#include <string>

#include "../third_party/json.hpp"

namespace scumapi::db {

struct QueryResult {
    bool ok = false;
    std::string error;
    int error_status = 500; // HTTP-ish status hint for the API layer
    nlohmann::json rows = nlohmann::json::array();
};

// True if the SQL string is a read-only statement (SELECT/WITH/EXPLAIN).
bool is_read_only_query(const std::string& sql);

// Executes a read-only query against the database at db_path.
// Opens a fresh SQLite connection in read-only mode per call, retries on SQLITE_BUSY.
// At most max_rows rows are returned (0 = unlimited).
QueryResult run_query(const std::string& db_path, const std::string& sql, int max_rows);

// Convenience helpers built on top of direct read-only connections:
nlohmann::json list_tables(const std::string& db_path);            // array of {name, type}
nlohmann::json describe_table(const std::string& db_path,
                              const std::string& table);           // array of column info
bool table_exists(const std::string& db_path, const std::string& table);

} // namespace scumapi::db
