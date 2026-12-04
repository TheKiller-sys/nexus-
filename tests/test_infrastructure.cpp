#include "test_harness.hpp"

#include "core/types.hpp"
#include "infrastructure/clock.hpp"
#include "infrastructure/config.hpp"
#include "infrastructure/error.hpp"
#include "infrastructure/ids.hpp"
#include "infrastructure/log.hpp"

using namespace nexus;

NEXUS_TEST(config_parses_sections) {
    const auto cfg = Config::from_string(
        "# comentario\n"
        "[memory]\n"
        "capacity = 500\n"
        "ratio = 0.75\n"
        "enabled = true\n"
        "[log]\n"
        "level = debug\n");

    CHECK_EQ(cfg.get_int("memory.capacity", 0), 500);
    CHECK_NEAR(cfg.get_double("memory.ratio", 0.0), 0.75, 1e-9);
    CHECK(cfg.get_bool("memory.enabled", false));
    CHECK_EQ(cfg.get_string("log.level"), std::string("debug"));

    const auto section = cfg.section("memory");
    CHECK_EQ(section.get_int("capacity", 0), 500);
    CHECK(!section.has("log.level"));
}

NEXUS_TEST(config_defaults_are_sane) {
    const auto cfg = default_config();
    CHECK_GT(cfg.get_int("atoms.max_concepts", 0), 0);
    CHECK_GT(cfg.get_double("atoms.duplicate_threshold", 0.0), 0.5);
    CHECK_LT(cfg.get_double("atoms.duplicate_threshold", 1.0), 1.0);
    CHECK_GT(cfg.get_int("reasoning.max_depth", 0), 0);
}

NEXUS_TEST(config_invalid_line_throws) {
    bool threw = false;
    try {
        Config::from_string("esto no es una asignacion\n");
    } catch (const ParseError&) {
        threw = true;
    }
    CHECK(threw);
}

NEXUS_TEST(ids_are_unique_and_increasing) {
    const auto a = next_id<ConceptTag>();
    const auto b = next_id<ConceptTag>();
    CHECK(b.value() > a.value());
    CHECK(a.valid());
    CHECK(!ConceptId{}.valid());
}

NEXUS_TEST(logger_captures_records) {
    Logger::instance().clear();
    Logger::instance().set_level(LogLevel::Debug);
    log_info("test", "mensaje informativo");
    log_debug("test", "mensaje de depuracion");

    const auto records = Logger::instance().recent(10);
    CHECK_EQ(records.size(), static_cast<std::size_t>(2));
    CHECK_EQ(records.front().subsystem, std::string("test"));

    const auto filtered = Logger::instance().recent_for("test", 10);
    CHECK_EQ(filtered.size(), static_cast<std::size_t>(2));

    const auto none = Logger::instance().recent_for("otro", 10);
    CHECK(none.empty());
}

NEXUS_TEST(logger_respects_level) {
    Logger::instance().clear();
    Logger::instance().set_level(LogLevel::Warn);
    log_debug("test", "no deberia registrarse");
    log_error("test", "si deberia");
    const auto records = Logger::instance().recent(10);
    CHECK_EQ(records.size(), static_cast<std::size_t>(1));
    Logger::instance().set_level(LogLevel::Info);
}

NEXUS_TEST(clock_is_monotonic) {
    const auto a = now_steady_ns();
    const auto b = now_steady_ns();
    CHECK(b >= a);
    CHECK_GT(now_ms(), static_cast<std::int64_t>(0));

    ScopedTimer timer;
    const auto elapsed = timer.elapsed_ns();
    CHECK(elapsed >= 0);
}

NEXUS_TEST(execution_context_cancellation) {
    ExecutionContext ctx;
    CHECK(!ctx.cancelled());
    CHECK(!ctx.budget_exhausted());
    ctx.cancel();
    CHECK(ctx.cancelled());
    CHECK(ctx.budget_exhausted());

    ExecutionContext ctx2;
    ctx2.set_budget_ms(0);
    CHECK(ctx2.budget_exhausted());
}

NEXUS_TEST(error_codes_are_distinct) {
    CHECK(ErrorCode::NotFound != ErrorCode::ParseError);
    const NexusError err(ErrorCode::Contradiction, "test", "mensaje");
    CHECK_EQ(err.code(), ErrorCode::Contradiction);
    CHECK_EQ(err.subsystem(), std::string("test"));
    CHECK_EQ(std::string(to_string(ErrorCode::InvalidArgument)), std::string("InvalidArgument"));
}
