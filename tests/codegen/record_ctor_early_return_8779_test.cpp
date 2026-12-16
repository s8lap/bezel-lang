// Codegen - #8779 / §21.7 + §22.7 + §28.3 (v0.361).
//
// THE ISSUE. A `return;` inside a CONSTRUCTOR body ends the CONSTRUCTOR
// (§21.7, v0.359: "Constructors and destructors use `return;` to exit early.")
// — it does not end the function the constructor was written in.
//
// THE DEFECT. A constructor body that is INLINED into the CALLER's function
// has no function of its own to return from, and the `return;` was lowered as
// the ENCLOSING function's return:
//
//   * a RECORD's explicit constructor — buildRecordValue's inline path
//     (src/codegen/LlvmBackend_Exprs2.cpp) lowers the body into the CALLER's
//     function;
//   * a GENERIC CLASS's constructor — `inlineCtorBody`
//     (src/codegen/LlvmBackend_Setup.cpp), the `needsInlineForLayout` path.
//
// So the FIRST construction in the caller returned from the CALLER, and
// everything the caller had left to do was skipped.
//
// MEASURED on the base (r30-c1 @ a58e4fade), the issue's literal repro:
//
//   record:  prints `e`, exit 0   (expected `ee2006`)
//   class:   prints nothing, exit 0   (expected `30100`)
//
// THE FIX. The inlined constructor body gets an END BLOCK, exactly as an
// inlined accessor body has had since §21.7 / #739 (`inlinedAccessorEnd_`):
// a `return;` inside the body branches to it, so the CONSTRUCTOR ends and the
// CALLER continues. The constructor body's OWN scopes are disposed on that
// edge (its `lowerScopedBlock` skips them on a terminated path); the
// enclosing function's scopes are not — the caller continues after the
// construction.
//
// THE FIX-FORWARD (review rev-m09, FINDING 1). The end-block branch must NOT
// bypass an in-flight `finally`: §31.2 (v0.361) — "`finally` runs whether the
// protected block completed normally, was exited by an exception (caught or
// uncaught), or was exited by `return`". So an early `return;` inside a
// `try`/`finally` IN THE CONSTRUCTOR BODY routes through that finally's
// dispatch (the sync return edge's mechanism, `LlvmBackend_Stmts.cpp`'s
// `finallyStack_` routing) and ends the CONSTRUCTOR when the finally has run.
// Only a finally INSIDE the constructor body is the constructor's own — a
// finally of the CALLER's belongs to the caller's protected block, which the
// construction does not leave.
//
// The compiled-constructor twin (a NON-generic class) is the admitting
// control: it was already correct before this fix and stays correct.
//
// Every row runs the program through the AOT path (`runAot` /
// `runAotChecked`), so the values are the ones the generated program prints.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran, exited 0, and printed exactly `out`.
void expectRan(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The program ran, exited 0, printed exactly `out`, and tripped no sanitizer
// report (no use-after-free, no over-release, no leak).
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                    leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The issue's literal repro: a RECORD whose constructor returns early. The
// record's constructor body is INLINED into the caller's function
// (buildRecordValue's explicit-constructor path), so the `return;` used to
// return from `Main` itself.
//
// §21.7 (v0.359): the `return;` ends the CONSTRUCTOR. So `new P(0).Y` is 0,
// `new P(1).Y` is 1001 (the constructor ran to its end), `new P(2).Y` is 2
// (the constructor returned early, after `Y := x`), `new P(3).Y` is 1003 —
// and the caller prints `ee` for the two even constructions and the sum
// 0 + 1001 + 2 + 1003 = 2006.
//
// (The issue's own text says `ee2004`; the arithmetic above is the spec's —
// `Y := x` runs BEFORE the early `return;`, so the third construction's `Y` is
// 2, not 0.)
BEZEL_TEST(codegen_record_ctor_early_return_8779,
           issue_repro_record_ctor_early_return_ends_the_constructor_spec_21_7) {
    JitResult r = runAot(R"BZL(
module T;
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    if x mod 2 = 0 then
      return;
    end if;
    Y := Y + 1000;
  end constructor;
end P;
public static class Program
  public static method Main(): int
    var i := 0; var tot := 0;
    while i < 4 do
      if i mod 2 = 0 then Console.Write("e"); end if;
      tot := tot + new P(i).Y;
      i := i + 1;
    end;
    Console.Write(tot);
    return 0;
  end;
end;
)BZL");
    expectRan(r, "ee2006");
}

// The GENERIC CLASS twin (the issue's second comment): a generic class's
// constructor is inlined into the caller too (the `needsInlineForLayout`
// path), so its early `return;` returned from `Main` as well. 200
// constructions, so a single early exit cannot hide.
//
// §21.7 (v0.359): the `return;` ends the CONSTRUCTOR, so `v` is `n + 1` for
// an even `n` and `2n + 1` for an odd one — the same values the COMPILED
// (non-generic) constructor produces, whose sum over n in 0..<200 is
// 10000 + 20100 = 30100.
BEZEL_TEST(codegen_record_ctor_early_return_8779,
           generic_class_ctor_early_return_ends_the_constructor_spec_21_7) {
    JitResult r = runAot(R"BZL(
module T;
public class G<T>
  public v: int;
  public constructor(x: T, n: int)
    v := n + 1;
    if n mod 2 = 0 then return; end;
    v := v + n;
  end;
end;
public static class Program
  public static method Main(args: Array<string>): int
    var i := 0; var tot := 0;
    while i < 200 do using var h := new G<string>("a", i); tot := tot + h.v; i := i + 1; end;
    Console.Write(tot);
    return 0;
  end;
end;
)BZL");
    expectRan(r, "30100");
}

// The ASan/LSan leg of the generic-class twin: the early `return;` ends the
// CONSTRUCTOR, so the constructor's own scope ends with it and the locals it
// declared are released — 200 constructions, no leak, and the program runs to
// completion (on the base it returned from `Main` at the first construction,
// so the program never reached its own `Console.Write`).
//
// The values: an even `n` returns early, so `v` is `n + 1` (10000 over the
// 100 even n); an odd `n` runs to the end, so `v` is `2n + 1 + len(s)` —
// 20100 for the `2n + 1` part and 345 for the lengths of `"n" + n` (5
// one-digit, 45 two-digit and 50 three-digit odd n, plus the leading `"n"`).
BEZEL_TEST(codegen_record_ctor_early_return_8779,
           generic_class_ctor_early_return_releases_the_ctor_scope_200x_spec_28_3) {
    JitResult r = runAotChecked(R"BZL(
module T;
public class G<T>
  public v: int;
  public constructor(x: T, n: int)
    var s := "n" + n.ToString();
    v := n + 1;
    if n mod 2 = 0 then return; end;
    v := v + n + s.Length;
  end;
end;
public static class Program
  public static method Main(args: Array<string>): int
    var i := 0; var tot := 0;
    while i < 200 do using var h := new G<string>("a", i); tot := tot + h.v; i := i + 1; end;
    Console.Write(tot);
    return 0;
  end;
end;
)BZL");
    expectClean(r, "30445");
    assertNoLeak(r);
}

// The review's BLOCKING probe (review rev-m09, FINDING 1): a RECORD
// constructor whose body is `try { if x mod 2 = 0 then return; end if; }
// finally { Console.Write("F"); end;`.
//
// §31.2 (v0.361): "`finally` runs whether the protected block completed
// normally, was exited by an exception (caught or uncaught), or was exited by
// `return`". The constructor body is INLINED into the caller's function, so
// its `return;` ends the CONSTRUCTOR — and the `finally` that belongs to the
// constructor body must still run.
//
// MEASURED, the same program, three compilers:
//   base (r30-c1 @ 4eebb03c2)  ->  AF1001BF    (the `finally` ran; the caller
//                                         was then aborted — the #8779 defect)
//   the rejected fix c79215039  ->  AF1001B2C   (the caller continued, but the
//                                         `finally` was SKIPPED — review FINDING 1)
//   this fix                   ->  AF1001BF2C  (the spec's value)
//
// So the probe is CLEAN on the base — it compiles, it runs, and the base's
// `finally` runs on the early-return edge — and it is the plausible wrong fix
// that breaks it: this row is red under `c79215039` (it prints `AF1001B2C`,
// the `F` after the `B` is missing) as well as on the base (whose #8779
// defect prints `AF1001BF`).
//
// The values: `new P(1).Y` — an odd `x`, no early return, so the constructor
// runs to its end and `Y` is `1 + 1000` = 1001; `new P(2).Y` — an even `x`,
// so the constructor returns early after `Y := x` and `Y` is 2. The
// construction runs BEFORE the `Console.Write` that prints it, so the
// `finally`'s `F` precedes each value.
BEZEL_TEST(codegen_record_ctor_early_return_8779,
           record_ctor_early_return_runs_the_ctor_finally_spec_31_2) {
    JitResult r = runAotChecked(R"BZL(
module T;
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      if x mod 2 = 0 then
        return;
      end if;
    finally
      Console.Write("F");
    end;
    Y := Y + 1000;
  end constructor;
end P;
public static class Program
  public static method Main(): int
    Console.Write("A");
    Console.Write(new P(1).Y);
    Console.Write("B");
    Console.Write(new P(2).Y);
    Console.Write("C");
    return 0;
  end;
end;
)BZL");
    expectClean(r, "AF1001BF2C");
    assertNoLeak(r);
}

// The GENERIC-CLASS twin of the row above (the review's `d6` probe): the
// generic class's constructor is inlined too (`inlineCtorBody`), and its
// `finally` must run on the early-return edge as well.
//
// The values: 4 constructions, `n` = 0..3. An even `n` returns early, so `v`
// is `n + 1` (1 and 3); an odd `n` runs to the end, so `v` is `2n + 1` (3 and
// 7) — the total is 14. The `finally` runs on EVERY exit edge, so the
// counter reaches 4.
//
// MEASURED: the base (r30-c1 @ 4eebb03c2) aborts the caller (it prints
// nothing); the rejected fix c79215039 prints `142done` (the counter is 2 —
// the `finally` was skipped on the two early-return edges); this fix prints
// `144done`.
BEZEL_TEST(codegen_record_ctor_early_return_8779,
           generic_class_ctor_early_return_runs_the_ctor_finally_spec_31_2) {
    JitResult r = runAotChecked(R"BZL(
module T;
public static class Counter
  public static n: int;
end Counter;
public class G<T>
  public v: int;
  public constructor(x: T, n: int)
    v := n + 1;
    try
      if n mod 2 = 0 then
        return;
      end if;
    finally
      Counter.n := Counter.n + 1;
    end;
    v := v + n;
  end;
end;
public static class Program
  public static method Main(args: Array<string>): int
    var i := 0; var tot := 0;
    while i < 4 do
      using var h := new G<string>("a", i);
      tot := tot + h.v;
      i := i + 1;
    end;
    Console.Write(tot);
    Console.Write(Counter.n);
    Console.Write("done");
    return 0;
  end;
end;
)BZL");
    expectClean(r, "144done");
    assertNoLeak(r);
}
