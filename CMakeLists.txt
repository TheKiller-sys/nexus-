cmake_minimum_required(VERSION 3.20)
project(nexus LANGUAGES CXX C)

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

# Vanilla SQLite amalgamation, vendored so the build stays self-contained.
add_library(nexus_sqlite3 STATIC
    vendor/sqlite3/sqlite3.c
)
target_include_directories(nexus_sqlite3 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/vendor/sqlite3)
target_compile_definitions(nexus_sqlite3 PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION=1
    SQLITE_DQS=0
)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    # The amalgamation is third-party code; its warnings are not ours to fix.
    target_compile_options(nexus_sqlite3 PRIVATE -w)
endif()

# ---------------------------------------------------------------------------
# QuickJS (quickjs-ng) vendored: the JS engine used to execute page scripts
# during web acquisition. C11, no external dependencies, runs on every
# platform the C toolchain supports. Disable with -DNEXUS_WITH_QUICKJS=OFF to
# fall back to the external `node` bridge (or static extraction).
# ---------------------------------------------------------------------------
option(NEXUS_WITH_QUICKJS "Embed QuickJS for executing page JavaScript" ON)
if(NEXUS_WITH_QUICKJS)
    set(NEXUS_QUICKJS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/vendor/quickjs)
    if(EXISTS ${NEXUS_QUICKJS_DIR}/quickjs.c)
        add_library(nexus_quickjs STATIC
            ${NEXUS_QUICKJS_DIR}/quickjs.c
            ${NEXUS_QUICKJS_DIR}/libregexp.c
            ${NEXUS_QUICKJS_DIR}/libunicode.c
            ${NEXUS_QUICKJS_DIR}/dtoa.c
        )
        target_include_directories(nexus_quickjs PUBLIC ${NEXUS_QUICKJS_DIR})
        target_compile_definitions(nexus_quickjs PRIVATE
            _GNU_SOURCE
            QUICKJS_NG_BUILD
            $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601>
        )
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(nexus_quickjs PRIVATE -w)
        endif()
        if(UNIX)
            target_link_libraries(nexus_quickjs PUBLIC m ${CMAKE_DL_LIBS})
        endif()
        message(STATUS "QuickJS: embedded (${NEXUS_QUICKJS_DIR})")
    else()
        message(STATUS "QuickJS: sources not found in ${NEXUS_QUICKJS_DIR}, JS via node bridge only")
    endif()
endif()

# Sub-symbolic substrate: hyperdimensional vectors + Hebbian memory.
add_library(nexus_neural STATIC
    neural/hypervector.cpp
    neural/substrate.cpp
)
target_link_libraries(nexus_neural PUBLIC nexus_cognitive_atoms nexus_infrastructure)
target_include_directories(nexus_neural PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# SQLite persistence layer (thin wrapper + schema/store).
add_library(nexus_storage STATIC
    storage/sqlite_db.cpp
    storage/sqlite_store.cpp
)
target_link_libraries(nexus_storage PUBLIC nexus_sqlite3 nexus_infrastructure)
target_include_directories(nexus_storage PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Neural language model: tokenizer, GRU trained by BPTT + Adam, SQLite store.
add_library(nexus_lm STATIC
    lm/tokenizer.cpp
    lm/gru_lm.cpp
    lm/language_model.cpp
    lm/lm_store.cpp
)
target_link_libraries(nexus_lm PUBLIC nexus_storage nexus_infrastructure)
target_include_directories(nexus_lm PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_cognitive_atoms STATIC
    cognitive_atoms/concept.cpp
    cognitive_atoms/relation.cpp
    cognitive_atoms/hypothesis.cpp
    cognitive_atoms/evidence.cpp
    cognitive_atoms/rule.cpp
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
    reasoning_engine/generalization.cpp
    reasoning_engine/abductive.cpp
    reasoning_engine/analogical.cpp
    reasoning_engine/causal.cpp
    reasoning_engine/probabilistic.cpp
    reasoning_engine/reasoning_engine.cpp
    reasoning_engine/conceptual_retrieval.cpp
    reasoning_engine/intent_decomposition.cpp
    reasoning_engine/composition_solver.cpp
)
target_link_libraries(nexus_reasoning_engine PUBLIC nexus_cognitive_atoms nexus_memory_engine nexus_semantic_engine)
target_link_libraries(nexus_reasoning_engine PUBLIC nexus_cognitive_atoms nexus_memory_engine nexus_semantic_engine)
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
    cognitive_synthesis/chain_audit.cpp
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

add_library(nexus_domain_knowledge STATIC
    domain_knowledge/code_decomposer.cpp
    domain_knowledge/code_pattern.cpp
    domain_knowledge/code_synthesizer.cpp
    domain_knowledge/concept_schema.cpp
    domain_knowledge/corpus.cpp
    domain_knowledge/corpus_ingestor.cpp
    domain_knowledge/cross_project.cpp
    domain_knowledge/domain_knowledge.cpp
    domain_knowledge/domain_ontology.cpp
    domain_knowledge/error_pattern.cpp
    domain_knowledge/intent_mapper.cpp
    domain_knowledge/language_grammar.cpp
    domain_knowledge/schema_projector.cpp
    domain_knowledge/semantic_programming.cpp
    domain_knowledge/compositional_synthesis.cpp
    domain_knowledge/abstract_program.cpp
    domain_knowledge/problem_solver.cpp
    domain_knowledge/composable_shape.cpp
    domain_knowledge/emit/emitter.cpp
    domain_knowledge/emit/verifier.cpp
)
target_link_libraries(nexus_domain_knowledge PUBLIC nexus_cognitive_atoms nexus_reasoning_engine)
target_include_directories(nexus_domain_knowledge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_system_model STATIC
    system_model/system_model.cpp
    system_model/engineering_reasoning.cpp
)
target_link_libraries(nexus_system_model PUBLIC nexus_cognitive_atoms nexus_domain_knowledge)
target_include_directories(nexus_system_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_epistemic STATIC
    epistemic/knowledge_version.cpp
    epistemic/epistemic_state.cpp
    epistemic/revision_record.cpp
    epistemic/snapshot.cpp
    epistemic/epistemic_store.cpp
)
target_link_libraries(nexus_epistemic PUBLIC nexus_infrastructure)
target_include_directories(nexus_epistemic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_concept_model STATIC
    concept_model/schema.cpp
    concept_model/recognizer.cpp
    concept_model/inference.cpp
    concept_model/boundary.cpp
    concept_model/mapping.cpp
    concept_model/revision_policy.cpp
    concept_model/concept_object.cpp
    concept_model/concept_registry.cpp
)
target_link_libraries(nexus_concept_model PUBLIC nexus_infrastructure nexus_epistemic)
target_include_directories(nexus_concept_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nexus_acquisition STATIC
    acquisition/observation.cpp
    acquisition/pattern_miner.cpp
    acquisition/acquisition_cycle.cpp
)
target_link_libraries(nexus_acquisition PUBLIC nexus_concept_model nexus_epistemic)
target_include_directories(nexus_acquisition PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Web acquisition: fetch + extract. Kept as its own library because it needs
# the platform HTTP stack (WinHTTP on Windows).
add_library(nexus_web STATIC
    acquisition/web_fetch.cpp
    acquisition/js_runtime.cpp
    acquisition/js_shim_embed.cpp
    acquisition/inflate.cpp
    acquisition/pdf_text.cpp
)
target_include_directories(nexus_web PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(WIN32)
    target_link_libraries(nexus_web PUBLIC winhttp)
endif()
if(WIN32)
    # WinHTTP already provides TLS on Windows.
else()
    # POSIX: sockets are in libc, TLS needs OpenSSL when it is available.
    find_package(OpenSSL QUIET)
    if(OpenSSL_FOUND)
        target_link_libraries(nexus_web PUBLIC OpenSSL::SSL OpenSSL::Crypto)
        target_compile_definitions(nexus_web PRIVATE NEXUS_HAVE_OPENSSL=1)
        message(STATUS "nexus_web: TLS via OpenSSL ${OPENSSL_VERSION}")
    else()
        message(STATUS "nexus_web: no OpenSSL found, plain HTTP only on POSIX")
    endif()
endif()
if(TARGET nexus_quickjs)
    target_link_libraries(nexus_web PUBLIC nexus_quickjs)
    target_compile_definitions(nexus_web PRIVATE NEXUS_HAVE_QUICKJS=1)
endif()

add_library(nexus_core STATIC
    core/nexus.cpp
    core/nexus_neural.cpp
    core/nexus_lm.cpp
)
target_link_libraries(nexus_core PUBLIC
    nexus_infrastructure
    nexus_neural
    nexus_storage
    nexus_lm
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
    nexus_system_model
    nexus_domain_knowledge
    nexus_epistemic
    nexus_concept_model
    nexus_acquisition
)
target_include_directories(nexus_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Web acquisition cycle. Depends on core (it teaches through Nexus), so it is
# declared after nexus_core.
add_library(nexus_web_cycle STATIC
    acquisition/web_cycle.cpp
)
target_link_libraries(nexus_web_cycle PUBLIC nexus_core nexus_storage nexus_web)
target_include_directories(nexus_web_cycle PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# ---------------------------------------------------------------------------
# Evaluation layer: independent verifiers, benchmark harness, AetherLang.
# ---------------------------------------------------------------------------
add_library(nexus_evaluation STATIC
    evaluation/verifier.cpp
    evaluation/benchmark.cpp
    evaluation/aetherlang.cpp
    evaluation/stability.cpp
    evaluation/final_report.cpp
)
target_link_libraries(nexus_evaluation PUBLIC nexus_core)
target_include_directories(nexus_evaluation PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# ---------------------------------------------------------------------------
# Executables
# ---------------------------------------------------------------------------
add_executable(nexus_cli interfaces/cli_main.cpp)
target_link_libraries(nexus_cli PRIVATE nexus_core nexus_domain_knowledge nexus_storage nexus_web_cycle)

# Minimal HTTP server exposing NEXUS to the browser UI. No external deps.
add_executable(nexus_server interfaces/server_main.cpp server/http_server.cpp)
target_link_libraries(nexus_server PRIVATE nexus_core nexus_domain_knowledge nexus_storage nexus_web_cycle ws2_32)

add_executable(nexus_eval evaluation/nexus_eval.cpp)
target_link_libraries(nexus_eval PRIVATE nexus_evaluation)

add_executable(nexus_eval_diag evaluation/diag_eval.cpp)
target_link_libraries(nexus_eval_diag PRIVATE nexus_evaluation)

# Cognitive benchmark harness: in-process measurement, no CLI. See benchmarks/.
add_executable(nexus_bench
    benchmarks/bench_harness.cpp
    benchmarks/bench_pipeline.cpp
)
target_link_libraries(nexus_bench PRIVATE nexus_core nexus_domain_knowledge)
target_include_directories(nexus_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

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
