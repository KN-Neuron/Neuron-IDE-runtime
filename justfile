# `test` and `lint` run ci/checks.sh, the script GitHub Actions runs.

_default:
    @just --list

# Build into build/
build:
    cmake -B build -G Ninja -DNEURON_IDE_ENABLE_CLANG_TIDY=OFF
    cmake --build build

# Build, run the tests and check coverage
test: (_ci "test")

# Check formatting; run clang-tidy on files changed since origin/main
lint: (_ci "format") (_ci "tidy" `git merge-base HEAD origin/main 2>/dev/null || true`)

# Everything CI runs on a pull request
check: lint test

_ci step base="": _tools
    PATH="$PWD/build-ci/tools:$PATH" BUILD_DIR=build-ci/native ci/checks.sh {{step}} {{base}}

# Gives ci/checks.sh the tool names it expects where the system lacks them (macOS).
_tools:
    #!/usr/bin/env bash
    set -euo pipefail
    tools=build-ci/tools
    rm -rf "$tools" && mkdir -p "$tools"
    shim() { printf '#!/bin/sh\nexec %s "$@"\n' "$2" > "$tools/$1" && chmod +x "$tools/$1"; }
    llvm="$(brew --prefix llvm@20 2>/dev/null || true)/bin"
    command -v clang-format-20 > /dev/null || shim clang-format-20 "$llvm/clang-format"
    if ! command -v clang-tidy-20 > /dev/null; then
        # Homebrew's clang-tidy needs the macOS SDK path. Its newer protobuf marks functions
        # nodiscard and libc++ trips bugprone-exception-escape in a test helper; neither
        # happens with CI's toolchain, so both are off here.
        shim clang-tidy-20 "$llvm/clang-tidy --extra-arg=-isysroot$(xcrun --show-sdk-path) --extra-arg=-Wno-unused-result --checks=-bugprone-exception-escape"
    fi
    command -v nproc > /dev/null || shim nproc "getconf _NPROCESSORS_ONLN"
