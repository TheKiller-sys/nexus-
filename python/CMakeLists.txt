# NEXUS Alpha — Python bindings (pybind11)
#
# Optional target. Enable with:  cmake -DNEXUS_BUILD_PYTHON=ON ..
# Requires pybind11 available to CMake (pip install pybind11 or a system package).

find_package(pybind11 CONFIG QUIET)

if(NOT pybind11_FOUND)
    message(STATUS "pybind11 no encontrado: se omite el módulo Python")
    return()
endif()

pybind11_add_module(nexus_py nexus_bindings.cpp)
target_link_libraries(nexus_py PRIVATE nexus_core)
target_include_directories(nexus_py PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)

install(TARGETS nexus_py DESTINATION .)
