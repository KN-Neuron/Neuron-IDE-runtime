# cmake/StaticAnalysis.cmake

# --- Clang-Tidy Configuration ---
# Runs clang-tidy next to the compiler on every file, which costs several times more than the
# compile itself. CI turns it off and runs clang-tidy in a separate job instead.
option(NEURON_IDE_ENABLE_CLANG_TIDY "Run clang-tidy on every file as part of the build" ON)

if(NEURON_IDE_ENABLE_CLANG_TIDY)
    find_program(CLANG_TIDY_EXE NAMES "clang-tidy-20")
    if(CLANG_TIDY_EXE)
        message(STATUS "clang-tidy found: ${CLANG_TIDY_EXE}")
        set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_EXE}")
    else()
        message(WARNING "clang-tidy not found.")
    endif()
endif()

# --- Clang-Format Target ---
# The same version as CI, because the formatting clang-format asks for changes between releases.
find_program(CLANG_FORMAT_20_EXE NAMES "clang-format-20")
if(NOT CLANG_FORMAT_20_EXE AND APPLE)
    # Homebrew's llvm@20 is keg-only and installs no versioned names.
    find_program(CLANG_FORMAT_20_EXE NAMES "clang-format" NO_DEFAULT_PATH
        PATHS /opt/homebrew/opt/llvm@20/bin /usr/local/opt/llvm@20/bin)
endif()
if(CLANG_FORMAT_20_EXE)
    file(GLOB_RECURSE ALL_CXX_SOURCE_FILES
        "src/*.cpp" "src/*.hpp"
        "include/*.hpp"
        "tests/*.cpp" "tests/*.hpp"
    )
    add_custom_target(
        format
        COMMAND ${CLANG_FORMAT_20_EXE} -i -style=file ${ALL_CXX_SOURCE_FILES}
        COMMENT "Formatting source code with clang-format"
    )
else()
    message(WARNING "clang-format-20 not found, so there is no format target.")
endif()