#pragma once

#include <filesystem>
#include <mutex>
#include <string>

namespace scumapi {

// Simple thread-safe file logger. Writes to <mod_dir>/logs/ScumDbApi.log.
class Logger {
public:
    void init(const std::filesystem::path& mod_dir);
    void info(const std::string& msg);
    void warn(const std::string& msg);
    void error(const std::string& msg);

    // Query log (separate file: logs/queries.log)
    void log_query(const std::string& key_label, const std::string& sql);

private:
    void write(const char* level, const std::string& msg);

    std::filesystem::path log_file_;
    std::filesystem::path query_log_file_;
    std::mutex mutex_;
    bool initialized_ = false;
};

} // namespace scumapi
