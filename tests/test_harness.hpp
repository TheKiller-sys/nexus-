#pragma once

#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace nexustest {

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

class Registry {
public:
    static Registry& instance();
    void add(std::string name, std::function<void()> fn);
    [[nodiscard]] std::vector<TestCase>& cases() noexcept { return cases_; }

private:
    std::vector<TestCase> cases_;
};

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) {
        Registry::instance().add(name, std::move(fn));
    }
};

/// Thrown on assertion failure so the runner can report the file and line.
struct Failure {
    std::string message;
};

inline void fail(const std::string& message, const char* file, int line) {
    throw Failure{std::string(file) + ":" + std::to_string(line) + " — " + message};
}

}  // namespace nexustest

#define NEXUS_TEST(name)                                                        \
    static void name();                                                         \
    static ::nexustest::Registrar registrar_##name(#name, name);                \
    static void name()

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) ::nexustest::fail("CHECK falló: " #cond, __FILE__, __LINE__); \
    } while (false)

/// Like CHECK, but appends a runtime message (e.g. an error string) so the
/// failure report explains *why* the condition failed instead of only which
/// condition it was.
#define CHECK_MSG(cond, msg)                                                    \
    do {                                                                        \
        if (!(cond)) {                                                          \
            ::nexustest::fail("CHECK_MSG falló: " #cond " — " +               \
                                  std::string(msg),                             \
                              __FILE__, __LINE__);                              \
        }                                                                       \
    } while (false)

#define CHECK_EQ(a, b)                                                          \
    do {                                                                        \
        if (!((a) == (b))) {                                                    \
            ::nexustest::fail("CHECK_EQ falló: " #a " == " #b, __FILE__, __LINE__); \
        }                                                                       \
    } while (false)

#define CHECK_NEAR(a, b, eps)                                                   \
    do {                                                                        \
        const double _va = static_cast<double>(a);                              \
        const double _vb = static_cast<double>(b);                              \
        const double _d = _va > _vb ? _va - _vb : _vb - _va;                    \
        if (_d > (eps)) {                                                       \
            ::nexustest::fail("CHECK_NEAR falló: " #a " ~ " #b " (dif " +      \
                                  std::to_string(_d) + ")",                     \
                              __FILE__, __LINE__);                              \
        }                                                                       \
    } while (false)

#define CHECK_GT(a, b)                                                          \
    do {                                                                        \
        if (!((a) > (b)))                                                       \
            ::nexustest::fail("CHECK_GT falló: " #a " > " #b, __FILE__, __LINE__); \
    } while (false)

#define CHECK_GE(a, b)                                                          \
    do {                                                                        \
        if (!((a) >= (b)))                                                      \
            ::nexustest::fail("CHECK_GE falló: " #a " >= " #b, __FILE__, __LINE__); \
    } while (false)

#define CHECK_LT(a, b)                                                          \
    do {                                                                        \
        if (!((a) < (b)))                                                       \
            ::nexustest::fail("CHECK_LT falló: " #a " < " #b, __FILE__, __LINE__); \
    } while (false)
