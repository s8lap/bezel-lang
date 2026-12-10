// fix #10552 (stdlib §4.4 / §4.5, spec §27.1.1 / §27.3 / §27.4 / §5.1,
// v0.361): the COMPARER of `Array<T>.Sort(cmp)` is the DECLARED formal
// `(T, T) -> int`, and the comparer's OWN declared slots are judged against
// it.
//
// THE ISSUE'S REPRO, VERBATIM. `Array<int>.Sort(lambda(x: string, y: string)
// => x.CompareTo(y))` compiled with NO diagnostic and then SEGFAULTED at
// runtime (the closure read the two `int` arguments as `string`s). The row
// below is that program through the AOT path: it is now REJECTED at compile
// time, with a real source location — never a runtime crash.
//
// THE BOUNDARY CONTROL (the second row). The issue's SHAPE in its ADMITTED
// form — the two-parameter comparer the formal declares — must keep working
// EXACTLY as before: the sort orders the array, the closure cell is released
// at each scope end (#8382's shape), and nothing leaks over 200 iterations.
// This row is the check a conformance corpus case cannot express (an
// ASan/LSan leg over a loop), so it is a gtest row; it is RED under a
// plausible wrong fix — one that rejects EVERY comparer lambda rather than
// the ones that miss the formal — because then the program does not compile
// at all and the row's `ran` oracle fails.
//
// The rejected-shape rows live beside this one, in
// tests/sema/sort_comparer_param_slots_10552_test.cpp; the ADMITTING TWINS
// (base-green controls) are left for the conformance corpus under
// `<scratch>/probes/corpus-candidates/`.

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

const bezel::Diagnostic* findDiag(const bezel::test::JitResult& r,
                                  const char* needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return &d;
    return nullptr;
}

constexpr const char* kLambdaParamNeedle =
    "the argument `comparer` to call to `Sort` is a lambda whose parameter 1 "
    "type annotation does not agree with the target function type's parameter "
    "slot";

}  // namespace

// ---------------------------------------------------------------------------
// The ISSUE'S REPRO, verbatim (issue #10552's own `## Repro` block).
// Pre-fix: `bezelc` exited 0 with no diagnostic and the program SEGFAULTED
// (ASan: SEGV in `bz_str_compare_cp`, the closure reading the two `int`
// arguments as `string`s). Post-fix: a compile error naming the mismatched
// parameter type.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552_aot, issue_repro_rejected) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    a.Sort(lambda(x: string, y: string) => x.CompareTo(y));
    Console.WriteLine($"{a[0]} {a[1]} {a[2]}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kLambdaParamNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROL: the issue's shape in its ADMITTED form — the
// two-parameter comparer the formal declares — still sorts, and the closure
// cell is released at every scope end (no leak over 200 iterations).
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552_aot,
           admitted_comparer_sorts_and_leaks_nothing) {
    auto r = runAotChecked(R"(module M;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      var cmp: (int, int) -> int := lambda(x: int, y: int) => x - y;
      var a: Array<int> := [3, 1, 2];
      a.Sort(cmp);
      total += a[0] + a[2];
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)");
    // ASan/LSan: `ran == false` IS the leak assertion.
    BEZEL_EXPECT_TRUE(r.ran);
    if (!r.ran) return;
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("800\n"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}
