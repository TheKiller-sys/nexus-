#include "test_harness.hpp"

#include <chrono>
#include <cstdio>
#include <iostream>

namespace nexustest {

Registry& Registry::instance() {
    // Function-local static: initialized on first use, which is always inside
    // a Registrar constructor or main() — never during static init of another
    // translation unit.
    static Registry registry;
    return registry;
}

void Registry::add(std::string name, std::function<void()> fn) {
    cases_.push_back(TestCase{std::move(name), std::move(fn)});
}

}  // namespace nexustest

int main() {
    using namespace nexustest;

    std::puts("NEXUS test suite — starting");
    std::fflush(stdout);

    auto& cases = Registry::instance().cases();
    std::size_t passed = 0;
    std::size_t failed = 0;

    std::cout << "NEXUS test suite — " << cases.size() << " casos\n";
    std::cout << std::string(60, '-') << "\n";
    std::cout.flush();

    const auto start = std::chrono::steady_clock::now();

    for (const auto& c : cases) {
        std::cout << "  run   " << c.name << "\n";
        std::cout.flush();
        try {
            c.fn();
            ++passed;
            std::cout << "  ok    " << c.name << "\n";
        } catch (const Failure& f) {
            ++failed;
            std::cout << "  FAIL  " << c.name << "\n        " << f.message << "\n";
        } catch (const std::exception& e) {
            ++failed;
            std::cout << "  ERROR " << c.name << "\n        excepción: " << e.what() << "\n";
        }
        std::cout.flush();
        std::fflush(stdout);
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - start)
                             .count();

    std::cout << std::string(60, '-') << "\n";
    std::cout << passed << " pasados, " << failed << " fallidos, " << elapsed << "ms\n";
    std::cout.flush();
    // ctest truncates stdout when a test writes a lot; stderr is captured in
    // full, so the summary goes there too.
    std::cerr << "NEXUS_SUMMARY " << passed << " pasados, " << failed
              << " fallidos, " << elapsed << "ms\n";
    std::cerr.flush();
    return failed == 0 ? 0 : 1;
}
