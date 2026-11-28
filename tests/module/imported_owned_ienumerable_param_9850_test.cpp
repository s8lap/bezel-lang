// Cross-module codegen -- the IMPORTED-callee twin of issue 9850: spec section
// 28.3 *Unbound owned temporaries* ("A temporary that had already transferred
// -- into an `owned` parameter ... -- is not disposed by this pass (its new
// owner's rules govern)"), section 28.8.1 (transfer), section 28.1 (the callee
// owns an `owned` parameter) and section 29.11, v0.360.
//
// A user `IEnumerable<int>` class passed to an `owned IEnumerable<int>`
// parameter of an IMPORTED method is wrapped by the imported-callee argument
// arm (LlvmBackend_Calls2.cpp), which kept the wrapper's scope-end disposal
// although the `owned` formal took it: the callee's stored copy was freed under
// it. The callee module never disposed such a parameter either.
//
// Every row goes through runAotModulesChecked (generated-code ASan + LSan) and
// loops 200 times. `TSource` yields 1, 2, 3, 4, so `Count()` is 4.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const std::string text = diagnosticText(r);
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("internal:") == std::string::npos);
}

const char* kLib = R"BZL(module Lib;
public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end TEnum;
public class TSource: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
end TSource;
public class Holder
  private owned _s: IEnumerable<int>? := null;
  public constructor() end constructor;
  public method Set(owned v: IEnumerable<int>)
    _s := v;
  end Set;
  public method N(): int return _s!.Count(); end N;
end Holder;
public class Runner
  public static method Read(owned v: IEnumerable<int>): int
    return v.Count();
  end Read;
  public static method Read2(owned v: IEnumerable<int>, k: int): int
    return v.Count() + k;
  end Read2;
  public static method Boom(i: int): int
    if i >= 0 then throw new InvalidOperationException("x"); end;
    return i;
  end Boom;
end Runner;
)BZL";

// `members` are extra Program members and must define `Go(i: int): int`.
std::string app(const std::string& members) {
    return R"BZL(module Conf;
import Lib;
public class Program
  public static method Note() end Note;
)BZL" + members + R"BZL(
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      total := total + Go(i);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
}

JitResult run(const std::string& members) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"Conf", app(members)});
    return runAotModulesChecked(std::move(mods), "Conf");
}

}  // namespace

// The issue's repro across a module boundary: a fresh `new` at an imported
// instance method's `owned` formal that stores it into an owned field.
BEZEL_TEST(imported_owned_ienumerable_param_9850,
           new_stored_by_imported_callee_28_3_transferred_temporary) {
    expectClean(run(
        "  public static method Go(i: int): int\n"
        "    var h := new Holder(); h.Set(new TSource()); return h.N();\n"
        "  end Go;\n"), "800\n");
}

// The `move q` spelling (section 28.8.1).
BEZEL_TEST(imported_owned_ienumerable_param_9850,
           move_local_stored_by_imported_callee_28_8_1_transfer) {
    expectClean(run(
        "  public static method Go(i: int): int\n"
        "    var h := new Holder(); var q := new TSource();\n"
        "    h.Set(move q); return h.N();\n"
        "  end Go;\n"), "800\n");
}

// The callee-side half: an imported static callee that only READS its `owned`
// parameter disposes it (section 28.1); the caller moves an
// `IEnumerable<int>`-typed local, which is not wrapped.
BEZEL_TEST(imported_owned_ienumerable_param_9850,
           read_only_imported_callee_disposes_moved_local_28_1_owned_parameter) {
    expectClean(run(
        "  public static method Go(i: int): int\n"
        "    var e: IEnumerable<int> := new TSource(); return Runner.Read(move e);\n"
        "  end Go;\n"), "800\n");
}

// Boundary control (green on the base, named in the commit body): a fresh
// `new` at a read-only imported `owned` formal. Before the fix the caller's
// scope-end entry disposed the wrapper; now the callee does. A fix that made
// the callee dispose without making the imported caller's entry unwind-only
// would free the wrapper twice here.
BEZEL_TEST(imported_owned_ienumerable_param_9850,
           control_new_at_read_only_imported_owned_formal_28_3) {
    expectClean(run(
        "  public static method Go(i: int): int\n"
        "    return Runner.Read(new TSource());\n"
        "  end Go;\n"), "800\n");
}

// A fresh `new` at an imported `owned` formal and a LATER argument throws
// before the call runs: the wrapper is reclaimed once on the caller's unwind
// edge (section 28.3: "a temporary whose transfer point was never reached").
// Red on the base: the #5293 owned-formal class entry and the wrapper's own
// entry both disposed the wrapper (heap-use-after-free).
BEZEL_TEST(imported_owned_ienumerable_param_9850,
           new_then_later_argument_throws_at_imported_owned_formal_28_3) {
    expectClean(run(
        "  public static method Pick(i: int): int\n"
        "    return Runner.Read2(new TSource(), Runner.Boom(i));\n"
        "  end Pick;\n"
        "  public static method Go(i: int): int\n"
        "    try return Pick(i); catch InvalidOperationException => Note(), end try;\n"
        "    return 1;\n"
        "  end Go;\n"), "200\n");
}

// The `move q` spelling of the same later-argument throw.
BEZEL_TEST(imported_owned_ienumerable_param_9850,
           move_local_then_later_argument_throws_at_imported_owned_formal_28_3) {
    expectClean(run(
        "  public static method Pick(i: int): int\n"
        "    var q := new TSource();\n"
        "    return Runner.Read2(move q, Runner.Boom(i));\n"
        "  end Pick;\n"
        "  public static method Go(i: int): int\n"
        "    try return Pick(i); catch InvalidOperationException => Note(), end try;\n"
        "    return 1;\n"
        "  end Go;\n"), "200\n");
}
