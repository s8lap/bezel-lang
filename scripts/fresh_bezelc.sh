#!/usr/bin/env bash
# fresh_bezelc.sh — the ONE way a script makes the compiler binary on disk
# the one THIS source tree produces.
#
# SOURCED, not executed (the same shape as scripts/cmake_configure.sh):
#
#   . scripts/fresh_bezelc.sh
#   bezel_force_fresh <binary-path> <build-command...>
#
# WHY. The gtest suite may SHELL OUT to the compiler: the codegen area's
# compileAndCaptureIR-style helpers resolve <build>/bezelc through
# /proc/self/exe and run it as a SUBPROCESS (tests/codegen/*_test.cpp). So the
# compiler a test measures is whatever happens to be ON DISK — not necessarily
# the one the test's own binary was built from. A stale one therefore produces
# a false red (or a false green) in a phase that cannot notice.
#
#   scripts/agent_check.sh  — the gtest phase and the --probe phase (#2336)
#   scripts/gate.sh        — the canary and the sharded-suite phases (#10280)
#
# BEING PRESENT IS NOT ENOUGH. The build system decides "up to date" by
# comparing MTIMES, and a stale binary whose mtime is NEWER than its inputs (a
# hand-made placeholder, or one left behind by a sibling investigation)
# survives every such check — while a MISSING output is ALWAYS relinked. So
# the guarantee is made by REMOVING the binary and letting the build system
# relink it, not by comparing timestamps.
#
# The relink is cheap (MEASURED 0.31 s warm, no object recompiled) and the
# link is byte-deterministic (MEASURED: two consecutive relinks of the same
# objects gave the same sha256).
bezel_force_fresh() {  # $1 = the binary to refresh ; $2.. = the build command
  local bin="${1:-}"
  if [ -z "$bin" ]; then
    echo "fresh_bezelc: no binary path given" >&2
    return 2
  fi
  shift
  rm -f "$bin"
  "$@"
}
