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
    test_cognitive_capabilities.cpp
    test_domain_schemas.cpp
    test_diag.cpp
    test_corpus.cpp
    test_integration.cpp
    test_synthesis_integration.cpp
    test_evaluation.cpp
    test_http_server.cpp
    test_code_buffer.cpp
    test_synthesis_pipeline.cpp
    test_composition_pipeline.cpp
    test_epistemic_store.cpp
    test_concept_model.cpp
    test_acquisition.cpp
    test_neural_sqlite.cpp
    test_web_extract.cpp
    test_lm.cpp
    ${CMAKE_SOURCE_DIR}/server/http_server.cpp
)
target_link_libraries(nexus_tests PRIVATE nexus_core nexus_domain_knowledge nexus_evaluation nexus_storage nexus_web ws2_32)
target_link_libraries(nexus_tests PRIVATE nexus_core)
target_include_directories(nexus_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(nexus_tests PRIVATE NEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_test(NAME nexus_tests COMMAND nexus_tests)

# Focused target for the acquisition stack (inflate / PDF / JS) and the neural
# language model. Same harness, faster loop: these do not need the whole core.
add_executable(nexus_engine_tests
    test_main.cpp
    test_web_extract.cpp
    test_lm.cpp
)
target_link_libraries(nexus_engine_tests PRIVATE nexus_web nexus_lm nexus_storage nexus_infrastructure)
target_include_directories(nexus_engine_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(nexus_engine_tests PRIVATE NEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
if(WIN32)
    target_link_libraries(nexus_engine_tests PRIVATE winhttp ws2_32)
endif()

add_test(NAME nexus_engine_tests COMMAND nexus_engine_tests)
