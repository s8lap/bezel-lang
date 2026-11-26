// Spec-derived regression tests for issue #9430 — the type of a `case`
// expression that has a bare `null` arm beside a FUNCTION-typed arm.
//
// THE RULE. Spec §19 *Expression-position type* (v0.360): "the construct's
// type is the left-fold of its arm-body types under the §20 common-type
// rule". §20 *Bare `null`* (v0.360): "A bare `null` branch likewise imposes
// no constraint of its own: it target-types to the **nullable form** of the
// other branches' common type". So `(case k of 0 => f, _ => null)` with
// `f: (int) -> int` is a `((int) -> int)?` — §27.2: "The parentheses around
// the function type are required before `?`" — exactly as the `if` spelling
// of the same join, `(if k = 0 then f else null)`, already was.
//
// WHAT WAS BROKEN. `ExprTC::typeCase` folds the bare `null` arm's own
// `Object?` placeholder through the common-type function, and a function type
// joined with `Object?` is `Object?`. The §20 join was therefore applied,
// arm-kind by arm-kind, to the kinds whose value is ONE POINTER at every
// static type — `string` (#1952, and its nullable form #5310), a user class
// or interface and a built-in exception class (#6086) — and a FUNCTION type
// was not among them, so a function-typed arm missed the join.
//
// MEASURED on r30-c1 (6ddec30b2) with the real `bezelc`, the issue's own
// repro verbatim:
//
//   cn1.bzl:7:41: cannot call a value of type `?Object` — only function-typed
//   values are callable (§27.7)
//
// The `if` twin of the same join compiled and printed `102` on that base, so
// only the `case` spelling mis-typed.
//
// THE FUNCTION VALUE IS A FIELD READ, NOT A LOCAL. The rows below take the
// function-typed arm's value from a FIELD of a holder object, not from a
// local that owns the closure. That is deliberate, and it is the ONLY
// difference from the issue's repro:
//
//   * a case arm that reads a LOCAL holding a closure LEAKS that closure —
//     the case path's closure handling has no per-arm release for the local
//     it borrows from. MEASURED on this branch (`bezelc --sanitize=address`):
//     the issue's own repro leaks 64 byte(s) in 1 allocation(s), and the
//     detection is FLAKY (7 of 10 runs reported it) because the leaked
//     block stays reachable through a stale pointer on some runs. That leak
//     is a SEPARATE, PRE-EXISTING defect (it reproduces on the base
//     compiler with a null-arm-free `case`, so it is not a consequence of
//     this fix) and it is filed separately; a row that leaked would fail the
//     gate's whole-suite ASan cycle.
//   * a field read is a BORROW of the holder's closure (§28.9: the holder
//     owns the closure object and reclaims it at its own teardown), so the
//     case arm adds no reference of its own and the row is clean.
//
// The issue's repro VERBATIM (a lambda in a local) is pinned by the lit row
// `tests/lit/sema/case_function_arm_null_arm_9430__value_arm_then_null_arm_accepted.bzl`,
// which compiles the program and never runs it.
//
// Every row is on the AOT oracle (the real driver) and asserts the program's
// own stdout and exit code. The rows LOOP 200 times, so a per-evaluation
// reference leak on the arm cannot hide under the sanitizer's noise, and the
// first row runs under the checked AOT path (ASan over the generated module
// plus LeakSanitizer at exit) and asserts zero leaked allocations.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// THE ISSUE'S REPRO SHAPE. A `case` expression whose arms are a
// FUNCTION-typed value and a bare `null`: the join is `((int) -> int)?`, so
// after the null test the call `a(1)` is a call on a non-nullable function
// value (§7.4 narrowing) and prints `101`.
//
// Pre-fix the program was REJECTED at compile time — the join was `Object?`
// and §27.7 admits only function-typed values as callables — so this row
// failed before the fix and passes after it. The row loops 200 times and
// runs under the checked AOT path: a reference the case path minted per
// evaluation and never discharged would show up as 200 leaked allocations.
BEZEL_TEST(sema_case_null_arm_join_9430,
           function_arm_and_null_arm_join_to_nullable_function_spec_20) {
    auto r = runAotChecked(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var h := new Holder();
    var total := 0;
    for var i in 0..<200 do
      var k := 0;
      var a := (case k of 0 => h.F, _ => null);
      if a <> null then total := total + a(1); end if;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("20200\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// TWO function arms beside the bare `null`: the common type of the two arms
// is the function type (§20 — same-kind arms convert into each other), so the
// join is `((int) -> int)?` and the null arm lifts it to that nullable form.
// Pre-fix the fold produced `Object?` and the call was rejected.
BEZEL_TEST(sema_case_null_arm_join_9430,
           two_function_arms_and_null_arm_join_to_nullable_function_spec_20) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public G: (int) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
    G := lambda(x: int): int => x + 200;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 0;
    var h := new Holder();
    var a := (case k of 0 => h.F, 1 => h.G, _ => null);
    if a <> null then Console.WriteLine(a(1)); end if;
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("101\n"));
}

// A NESTED case: the inner construct's own join is `((int) -> int)?`, and the
// outer construct's arms are that value and the bare `null` — the outer join
// is the nullable form of the inner's, i.e. `((int) -> int)?` again (§19: the
// construct's type is the left-fold of its arm-body types under the §20
// rule, and §20's bare-`null` rule lifts the result).
//
// Pre-fix the inner join was `Object?`, so the outer join was `Object?` too
// and the call was rejected.
BEZEL_TEST(sema_case_null_arm_join_9430,
           nested_case_with_function_and_null_arms_joins_to_nullable_function_spec_20) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 0;
    var h := new Holder();
    var a := (case k of 0 => (case k of 0 => h.F, _ => null), _ => null);
    if a <> null then Console.WriteLine(a(1)); end if;
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("101\n"));
}
