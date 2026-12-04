cmake_minimum_required(VERSION 3.20)
project(nexus LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(NEXUS_BUILD_TESTS "Build NEXUS test suite" ON)
option(NEXUS_BUILD_PYTHON "Build pybind11 python bindings" OFF)

add_compile_options(
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall> $<$<CXX_COMPILER_ID:GNU,Clang>:-Wextra> $<$<CXX_COMPILER_ID:GNU,Clang>:-Wpedantic>
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
)

# ---------------------------------------------------------------------------
# Core library: every subsystem is a static library linked into nexus_core.
# ---------------------------------------------------------------------------
add_library(nexus_infrastructure STATIC
    core/types.cpp
    infrastructure/log.cpp
    infrastructure/config.cpp
    infrastructure/ids.cpp
    infrastructure/clock.cpp
)
target_include_directories(nexus_infrastructure PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_cognitive_atoms STATIC
    cognitive_atoms/concept.cpp
    cognitive_atoms/relation.cpp
    cognitive_atoms/hypothesis.cpp
    cognitive_atoms/evidence.cpp
    cognitive_atoms/atom_store.cpp
    cognitive_atoms/contradiction.cpp
)
target_link_libraries(nexus_cognitive_atoms PUBLIC nexus_infrastructure)
target_include_directories(nexus_cognitive_atoms PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_semantic_engine STATIC
    semantic_engine/tokenizer.cpp
    semantic_engine/lexicon.cpp
    semantic_engine/parser.cpp
    semantic_engine/entity_extractor.cpp
    semantic_engine/intent_classifier.cpp
    semantic_engine/semantic_engine.cpp
)
target_link_libraries(nexus_semantic_engine PUBLIC nexus_cognitive_atoms)
target_include_directories(nexus_semantic_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_memory_engine STATIC
    memory_engine/episodic_memory.cpp
    memory_engine/semantic_memory.cpp
    memory_engine/procedural_memory.cpp
    memory_engine/associative_memory.cpp
    memory_engine/predictive_memory.cpp
    memory_engine/memory_engine.cpp
)
target_link_libraries(nexus_memory_engine PUBLIC nexus_cognitive_atoms)
target_include_directories(nexus_memory_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_reasoning_engine STATIC
    reasoning_engine/deductive.cpp
    reasoning_engine/inductive.cpp
    reasoning_engine/abductive.cpp
    reasoning_engine/analogical.cpp
    reasoning_engine/causal.cpp
    reasoning_engine/probabilistic.cpp
    reasoning_engine/reasoning_engine.cpp
)
target_link_libraries(nexus_reasoning_engine PUBLIC nexus_cognitive_atoms nexus_memory_engine)
target_include_directories(nexus_reasoning_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_prediction_engine STATIC
    prediction_engine/prediction_engine.cpp
)
target_link_libraries(nexus_prediction_engine PUBLIC nexus_reasoning_engine)
target_include_directories(nexus_prediction_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_discovery_engine STATIC
    discovery_engine/discovery_engine.cpp
)
target_link_libraries(nexus_discovery_engine PUBLIC nexus_reasoning_engine)
target_include_directories(nexus_discovery_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_decision_engine STATIC
    decision_engine/decision_engine.cpp
)
target_link_libraries(nexus_decision_engine PUBLIC nexus_cognitive_atoms)
target_include_directories(nexus_decision_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_intuitive_core STATIC
    intuitive_core/intuitive_core.cpp
)
target_link_libraries(nexus_intuitive_core PUBLIC nexus_memory_engine nexus_cognitive_atoms)
target_include_directories(nexus_intuitive_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_analytical_core STATIC
    analytical_core/analytical_core.cpp
)
target_link_libraries(nexus_analytical_core PUBLIC nexus_reasoning_engine)
target_include_directories(nexus_analytical_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_cognitive_synthesis STATIC
    cognitive_synthesis/synthesis.cpp
)
target_link_libraries(nexus_cognitive_synthesis PUBLIC
    nexus_intuitive_core nexus_analytical_core nexus_decision_engine)
target_include_directories(nexus_cognitive_synthesis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_cognitive_evolution STATIC
    cognitive_evolution/evolution.cpp
)
target_link_libraries(nexus_cognitive_evolution PUBLIC nexus_memory_engine nexus_cognitive_atoms)
target_include_directories(nexus_cognitive_evolution PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_self_organizing STATIC
    self_organizing_cognition/self_organizing.cpp
)
target_link_libraries(nexus_self_organizing PUBLIC nexus_cognitive_synthesis)
target_include_directories(nexus_self_organizing PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_language_engine STATIC
    language_engine/generator.cpp
    language_engine/language_engine.cpp
)
target_link_libraries(nexus_language_engine PUBLIC nexus_semantic_engine nexus_cognitive_atoms)
target_include_directories(nexus_language_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_core STATIC
    core/nexus.cpp
)
target_link_libraries(nexus_core PUBLIC
    nexus_infrastructure
    nexus_cognitive_atoms
    nexus_semantic_engine
    nexus_memory_engine
    nexus_reasoning_engine
    nexus_prediction_engine
    nexus_discovery_engine
    nexus_decision_engine
    nexus_intuitive_core
    nexus_analytical_core
    nexus_cognitive_synthesis
    nexus_cognitive_evolution
    nexus_self_organizing
    nexus_language_engine
)
target_include_directories(nexus_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------
add_executable(nexus_cli interfaces/cli_main.cpp)
target_link_libraries(nexus_cli PRIVATE nexus_core)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(NEXUS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Python bindings
# ---------------------------------------------------------------------------
if(NEXUS_BUILD_PYTHON)
    add_subdirectory(python)
endif()
