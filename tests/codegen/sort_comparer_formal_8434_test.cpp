// fix #8434 (stdlib §4.4 / §4.5, spec §27.1.1 / §27.3 / §5.1, v0.361): the
// COMPARER of `Array<T>.Sort(cmp)` is the DECLARED formal `(T, T) -> int`.
//
// THE ISSUE'S REPRO, VERBATIM. `Array<int>.Sort(lambda(x) => 1)` compiled and
// RAN with no diagnostic, and the sort SILENTLY DID NOTHING (the array came
// back in its original order — the one-parameter closure cannot answer the
// two-argument trampoline the runtime calls it through). The row below is
// that program, and it is now REJECTED at compile time with the house
// §5.1 sentence for an argument that does not convert to its formal's type.
//
// THE BOUNDARY CONTROL (the second row). The issue's SHAPE in its ADMITTED
// form — the two-parameter comparer the formal declares — must keep working
// EXACTLY as before: the sort orders the array, the closure cell is released
// at each scope end (#8382's shape: a closure local handed to `Sort` leaked
// 64 bytes per execution before that fix), and nothing leaks over 200
// iterations. This row is the check a conformance corpus case cannot
// express (an ASan/LSan leg over a loop), so it is a gtest row; it is RED
// under a plausible wrong fix — one that rejects EVERY comparer lambda
// rather than the ones that miss the formal — because then the program does
// not compile at all and the row's `ran` oracle fails.
//
// The rejected-shape rows live beside this one, in
// tests/sema/sort_comparer_formal_8434_test.cpp.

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

constexpr const char* kArityNeedle =
    "the argument `comparer` to call to `Sort` has a type that is not "
    "implicitly convertible to the target type (\xc2\xa7""5.1)";

}  // namespace

// ---------------------------------------------------------------------------
// The ISSUE'S REPRO, verbatim (issue #8434's own `## Repro` block).
// Pre-fix: `bezelc` exited 0 and the program ran, leaving the array in its
// original order. Post-fix: a compile error naming the arity mismatch.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_formal_8434_aot, issue_repro_rejected) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main()
    var a: Array<int> := [3, 1, 2];
    a.Sort(lambda(x) => 1);
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kArityNeedle);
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
BEZEL_TEST(sort_comparer_formal_8434_aot, admitted_comparer_sorts_and_leaks_nothing) {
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
