#!/usr/bin/env bash
# cmake_configure.sh — the ONE configure path for a lane/gate build tree.
#
# SOURCED, not executed. The callers run `cmake` themselves, through
# scripts/dev_heavy.sh, so the configure stays inside the shared cgroup slice.
#
#   . scripts/cmake_configure.sh
#   bezel_cmake_configure_args <source-dir> <build-dir>
#   "$DH" build cmake "${BEZEL_CMAKE_CONFIGURE_ARGS[@]}"
#
# WHY (#2293). Every script that configures a build tree used to spell its own
# cmake command — the RETIRED spelling, quoted here only to say what was
# retired (it pins the build type and NOT the generator):
#
#     cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
#
# In a FRESH worktree (no CMake cache) that picks CMake's DEFAULT generator —
# Unix Makefiles on this box — while the repo's own CMakePresets.json declares
# Ninja, and the three spellings could drift apart. The build type was pinned
# by #3013, but the GENERATOR was not, and the generator decides whether
# CMake re-globs the test sources: tests/CMakeLists.txt says CONFIGURE_DEPENDS
# is reliable under the Ninja preset, so under Makefiles a NEW test .cpp could
# go unnoticed in a worktree — exactly the failure mode gate.sh's explicit
# reconfigure step exists to prevent.
#
# The settings below MIRROR CMakePresets.json's `default` configure preset —
# the repo's declared build — so the preset and these scripts cannot drift.
# scripts/gate/tests/test_cmake_configure_determinism.py pins that equality,
# and pins that NO script configures a build tree outside this file.

# The canonical settings. Not overridable from the environment on purpose:
# determinism is the whole point of this file (#2293), and an inherited
# override is exactly how a lane and the gate drift apart.
BEZEL_CMAKE_GENERATOR="Ninja"
BEZEL_CMAKE_BUILD_TYPE="RelWithDebInfo"
BEZEL_CMAKE_C_COMPILER="clang"
BEZEL_CMAKE_CXX_COMPILER="clang++"

# bezel_cmake_configure_args <source-dir> <build-dir>
#   Sets BEZEL_CMAKE_CONFIGURE_ARGS to the arguments that configure
#   <build-dir> from <source-dir> the way this repo builds.
bezel_cmake_configure_args() {
  local src="${1:?source dir}" bdir="${2:?build dir}"
  # The build type is always pinned: it decides what is compiled (-O2 -g
  # -DNDEBUG), and #3013 REFUSES an unpinned one (CMakeLists.txt makes it a
  # FATAL_ERROR).
  BEZEL_CMAKE_CONFIGURE_ARGS=(-S "$src" -B "$bdir"
                               -DCMAKE_BUILD_TYPE="$BEZEL_CMAKE_BUILD_TYPE")
  if [ ! -f "$bdir/CMakeCache.txt" ]; then
    # A FRESH tree: pin EVERYTHING, so two trees configured by two different
    # scripts are the same build — same generator, same build type, same
    # toolchain.
    BEZEL_CMAKE_CONFIGURE_ARGS+=(-G "$BEZEL_CMAKE_GENERATOR"
                                 -DCMAKE_C_COMPILER="$BEZEL_CMAKE_C_COMPILER"
                                 -DCMAKE_CXX_COMPILER="$BEZEL_CMAKE_CXX_COMPILER")
  fi
  # An EXISTING cache keeps its generator and its compiler. CMake REFUSES to
  # change the generator of a configured tree ("The generator in the cache
  # does not match"), and a -D compiler override DOES switch the compiler
  # (measured: re-configuring a g++ cache with -DCMAKE_CXX_COMPILER=clang++
  # re-resolves the compiler, so every object is rebuilt by a different
  # compiler). Changing the generator of an existing tree would mean throwing
  # the tree away, so an already-configured tree keeps what it has; only a
  # FRESH tree is pinned to the canonical generator.
}

# bezel_cmake_configure_cmd <source-dir> <build-dir>
#   Prints the ONE canonical configure command for <build-dir> — the argument
#   vector bezel_cmake_configure_args produces, as a copy-pasteable command
#   line.
#
# WHY (#10292). Three scripts have to TELL A HUMAN how to configure a tree:
# dev_heavy.sh's "not configured" abort hint, run-tests.sh's "configure first"
# hint and check_dangling_capture.py's "no compile database" hint. Each used
# to SPELL its own cmake command inside the message, and each spelling pinned
# only PART of the settings — so a tree configured from the hint was a
# DIFFERENT build from the gate's: CMake's default generator instead of the
# repo's declared Ninja, and in one case no build type at all (which
# CMakeLists.txt REFUSES, #3013). The drift pin could not see any of it: the
# spelling sat inside a quoted string, and the pin skipped quoted strings.
#
# So the hint is COMPOSED from this file rather than spelled in the hint's own
# file: ONE place writes the settings down, and a hint cannot drift from it.
bezel_cmake_configure_cmd() {
  local src="${1:?source dir}" bdir="${2:?build dir}"
  bezel_cmake_configure_args "$src" "$bdir"
  printf 'cmake'
  printf ' %q' "${BEZEL_CMAKE_CONFIGURE_ARGS[@]}"
  printf '\n'
}
