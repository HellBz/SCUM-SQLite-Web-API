#include "logger.h"

#include <chrono>
#include <fstream>

namespace scumapi {

static std::string timestamp_now() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_s(&tm, &t);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

void Logger::init(const std::filesystem::path& mod_dir) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto log_dir = mod_dir / "logs";
    std::error_code ec;
    std::filesystem::create_directories(log_dir, ec);
    log_file_ = log_dir / "ScumDbApi.log";
    query_log_file_ = log_dir / "queries.log";
    initialized_ = true;
}

void Logger::write(const char* level, const std::string& msg) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) {
        return;
    }
    std::ofstream out(log_file_, std::ios::app);
    if (out) {
        out << "[" << timestamp_now() << "] [" << level << "] " << msg << "\n";
    }
}

void Logger::info(const std::string& msg) { write("INFO", msg); }
void Logger::warn(const std::string& msg) { write("WARN", msg); }
void Logger::error(const std::string& msg) { write("ERROR", msg); }

void Logger::log_query(const std::string& key_label, const std::string& sql) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) {
        return;
    }
    std::ofstream out(query_log_file_, std::ios::app);
    if (out) {
        out << "[" << timestamp_now() << "] " << key_label << " ran: " << sql << "\n";
    }
}

} // namespace scumapi
