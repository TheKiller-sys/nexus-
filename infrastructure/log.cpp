#include "infrastructure/log.hpp"

#include "infrastructure/clock.hpp"

namespace nexus {

Logger& Logger::instance() {
    static Logger logger;
    return logger;
}

void Logger::set_level(LogLevel level) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    level_ = level;
}

LogLevel Logger::level() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return level_;
}

void Logger::log(LogLevel level, std::string_view subsystem, std::string_view message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (level < level_ || level_ == LogLevel::Off) {
        return;
    }
    LogRecord record;
    record.level = level;
    record.subsystem = std::string(subsystem);
    record.message = std::string(message);
    record.timestampMs = now_ms();
    buffer_.push_back(std::move(record));
    if (buffer_.size() > kCapacity) {
        buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(kCapacity / 4));
    }
}

std::vector<LogRecord> Logger::recent(std::size_t count) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::size_t n = count < buffer_.size() ? count : buffer_.size();
    return std::vector<LogRecord>(buffer_.end() - static_cast<std::ptrdiff_t>(n), buffer_.end());
}

std::vector<LogRecord> Logger::recent_for(std::string_view subsystem, std::size_t count) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<LogRecord> out;
    for (auto it = buffer_.rbegin(); it != buffer_.rend() && out.size() < count; ++it) {
        if (it->subsystem == subsystem) {
            out.push_back(*it);
        }
    }
    std::reverse(out.begin(), out.end());
    return out;
}

void Logger::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    buffer_.clear();
}

void log_trace(std::string_view subsystem, std::string_view message) {
    Logger::instance().log(LogLevel::Trace, subsystem, message);
}
void log_debug(std::string_view subsystem, std::string_view message) {
    Logger::instance().log(LogLevel::Debug, subsystem, message);
}
void log_info(std::string_view subsystem, std::string_view message) {
    Logger::instance().log(LogLevel::Info, subsystem, message);
}
void log_warn(std::string_view subsystem, std::string_view message) {
    Logger::instance().log(LogLevel::Warn, subsystem, message);
}
void log_error(std::string_view subsystem, std::string_view message) {
    Logger::instance().log(LogLevel::Error, subsystem, message);
}

}  // namespace nexus
