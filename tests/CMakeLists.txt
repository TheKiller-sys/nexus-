# Test suite for NEXUS Alpha.
# Uses a tiny built-in assertion harness so the project has no external test
# dependency. If GoogleTest is available it can be swapped in later.

enable_testing()

add_executable(nexus_tests
    test_main.cpp
    test_infrastructure.cpp
    test_cognitive_atoms.cpp
    test_semantic_engine.cpp
    test_memory_engine.cpp
    test_reasoning_engine.cpp
    test_prediction_discovery.cpp
    test_decision_synthesis.cpp
    test_evolution_organizing.cpp
    test_language_engine.cpp
    test_integration.cpp
)

target_link_libraries(nexus_tests PRIVATE nexus_core)
target_include_directories(nexus_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_test(NAME nexus_tests COMMAND nexus_tests)
