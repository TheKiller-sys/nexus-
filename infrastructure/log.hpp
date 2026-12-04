#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace nexus {

enum class LogLevel : int {
    Trace = 0,
    Debug = 1,
    Info = 2,
    Warn = 3,
    Error = 4,
    Off = 5,
};

struct LogRecord {
    LogLevel level{LogLevel::Info};
    std::string subsystem;
    std::string message;
    std::int64_t timestampMs{0};
};

/// Process-wide logger. Thread safe, ring-buffered so long-running cognitive
/// sessions cannot exhaust memory. Every engine writes through this so the
/// coordinator can reconstruct a full cognitive trace.
class Logger {
public:
    static Logger& instance();

    void set_level(LogLevel level) noexcept;
    [[nodiscard]] LogLevel level() const noexcept;

    void log(LogLevel level, std::string_view subsystem, std::string_view message);

    /// Returns the most recent records, oldest first.
    [[nodiscard]] std::vector<LogRecord> recent(std::size_t count = 200) const;

    /// Returns only the records emitted by one subsystem.
    [[nodiscard]] std::vector<LogRecord> recent_for(std::string_view subsystem,
                                                    std::size_t count = 200) const;

    void clear();

private:
    Logger() = default;

    mutable std::mutex mutex_;
    LogLevel level_{LogLevel::Info};
    std::vector<LogRecord> buffer_;
    static constexpr std::size_t kCapacity = 4096;
};

void log_trace(std::string_view subsystem, std::string_view message);
void log_debug(std::string_view subsystem, std::string_view message);
void log_info(std::string_view subsystem, std::string_view message);
void log_warn(std::string_view subsystem, std::string_view message);
void log_error(std::string_view subsystem, std::string_view message);

}  // namespace nexus
