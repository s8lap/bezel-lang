// #11148 (§37.8, §3.6 rule 2, v0.376): the trivial-dispose classification's
// walk over a set of classes that own each other was EXPONENTIAL — the walk
// re-walked a class once per PATH that reached it (its re-entry guard was a
// PATH set of DECLARATIONS), and N such classes have exponentially many paths
// (#11148's measured N = 10 → 51.7 s; N = 12 → over 60 s). The walk is now a
// MEMO walk: each node (a declaration plus the instantiation it was reached
// at, §3.6 rule 2) is walked once per question and its answer remembered.
//
// THE ROW. The issue's repro at N = 13: on the unfixed compiler the compile
// needs MINUTES (measured: over 400 s here), so the AOT harness's compile
// deadline (120 s, `aotCompileTimeoutSec`) fires and the row fails; on the
// fixed compiler the same program compiles in a fraction of a second
// (measured: 0.20 s at N = 13, 1.21 s at N = 40 — the growth is the program's
// size, not its path count). The row's own limit is therefore generous: the
// program is one that would need minutes before the fix.
//
// §37.8 is the rule this row cites: "Mutually-recursive `owned` trivial-
// dispose references are admitted; the property is evaluated coinductively
// (assume the types under test trivial-dispose, then check the rules)" — the
// cycle is ADMITTED, so the program compiles and runs. The verdict itself is
// pinned by the conformance corpus (the harvest lane's case), not here: a
// control a spec sentence decides belongs there, not in a gtest row.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's repro, N = 13: thirteen sealed classes, each with an `owned`
// nullable field of every other class.
const char* kOwningCycleProgram = R"(
module M;
import System;
public sealed class K0
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K0;
public sealed class K1
  public owned F0: K0? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K1;
public sealed class K2
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K2;
public sealed class K3
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K3;
public sealed class K4
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K4;
public sealed class K5
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K5;
public sealed class K6
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K6;
public sealed class K7
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K7;
public sealed class K8
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K8;
public sealed class K9
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K9;
public sealed class K10
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F11: K11? := null;
  public owned F12: K12? := null;
end K10;
public sealed class K11
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F12: K12? := null;
end K11;
public sealed class K12
  public owned F0: K0? := null;
  public owned F1: K1? := null;
  public owned F2: K2? := null;
  public owned F3: K3? := null;
  public owned F4: K4? := null;
  public owned F5: K5? := null;
  public owned F6: K6? := null;
  public owned F7: K7? := null;
  public owned F8: K8? := null;
  public owned F9: K9? := null;
  public owned F10: K10? := null;
  public owned F11: K11? := null;
end K12;
public class Program
  public static method Main(): int
    using var k := new K0();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;)";

}  // namespace

BEZEL_TEST(trivial_dispose_owning_cycle_11148, owning_cycle_compiles_and_runs_spec_37_8) {
    auto r = runAot(kOwningCycleProgram);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
}
