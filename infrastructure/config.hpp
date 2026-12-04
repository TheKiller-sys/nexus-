#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace nexus {

/// Minimal typed configuration store. Values are kept as strings and coerced on
/// read, which keeps the config file format trivial (key = value) while still
/// giving every subsystem a typed accessor.
///
/// Format supported:
///   key = value
///   # comment
///   [section]
///   section.key = value
class Config {
public:
    static Config from_file(const std::string& path);
    static Config from_string(const std::string& text);

    void set(std::string key, std::string value);

    [[nodiscard]] bool has(const std::string& key) const;
    [[nodiscard]] std::string get_string(const std::string& key,
                                         const std::string& fallback = "") const;
    [[nodiscard]] double get_double(const std::string& key, double fallback = 0.0) const;
    [[nodiscard]] int get_int(const std::string& key, int fallback = 0) const;
    [[nodiscard]] bool get_bool(const std::string& key, bool fallback = false) const;

    [[nodiscard]] std::vector<std::string> keys() const;
    [[nodiscard]] const std::map<std::string, std::string>& raw() const noexcept { return values_; }

    /// Dotted access to a nested section, e.g. section("memory").get_int("capacity").
    [[nodiscard]] Config section(const std::string& prefix) const;

private:
    std::map<std::string, std::string> values_;
};

/// Default configuration used when no file is supplied. Mirrors
/// configuration/nexus.conf so behaviour is identical either way.
Config default_config();

}  // namespace nexus
