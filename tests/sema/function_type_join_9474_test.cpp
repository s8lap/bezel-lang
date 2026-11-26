// Spec-derived regression tests for issue #9474 — the §20 common-type join
// of two FUNCTION-typed arms or branches.
//
// THE RULE. §20 *The `if` Expression* (v0.360): "Both branches must have a
// common type. **The common type:** the common type of branch types A and B is
// whichever of the two the other implicitly converts into — identical types
// trivially; §5.1 widening (including constant narrowing); non-nullable `T`
// into `T?`; a subtype into its base class or implemented interface (a §5.1
// reference conversion). If neither converts into the other, the expression is
// a compile error directing to an explicit conversion or upcast". §19
// *Expression-position type* (v0.360) applies the same rule to a `case`
// expression: "the construct's type is the left-fold of its arm-body types
// under the §20 common-type rule".
//
// §5.1 *Reference conversions* (v0.360) says what converts among reference
// types — and for a function type it routes to §27.1.1: "Function-typed
// *values* additionally convert under the identity-preserving variance rule of
// §27.1.1". §27.1.1 *Function-type assignability* (v0.360) is that rule: "A
// function-typed value may be used where a different function type is
// expected under one narrow variance rule; everything else requires an exact
// match — and every rule below is slot-wise over **equal parameter counts**: a
// value is never usable at a function type with a different number of
// parameter slots, whatever the slots' types"; a class/interface parameter
// slot is **contravariant** ("the target's parameter type must reach the
// value's by a reference conversion, its nullable lift or the nullable view of
// a reference type, never the view's reverse"); a class/interface return slot
// is **covariant** ("the value's return type must reach the target's by a
// reference conversion, its nullable lift or the nullable view of a reference
// type, never the view's reverse"); value-typed, record-typed and primitive
// slots are **invariant**; and modifier slots ("owned"/"ref"/"out"/
// "out owned"/"scoped") must match **exactly**.
//
// ⇒ Two function types have a common type ONLY when one converts into the
// other under §27.1.1. `(int) -> int` and `(string) -> int` do not (the
// parameter slot is a primitive, hence invariant), `(int) -> int` and
// `(int) -> string` do not (the return slot is a primitive, hence
// invariant), and `(int) -> int` and `(int, int) -> int` do not (the
// parameter counts differ). Each of those pairs is a §20 compile error.
//
// WHAT WAS BROKEN. `ExprTC::commonTypeOf` decided the join through a
// `convertsInto` helper whose last line was "Other kinds
// (InlineArray/Function/Unit): conservatively treat same-kind as compatible to
// avoid false positives" — so ANY two function types were mutually
// convertible, the join took the FIRST operand's type, and a call through the
// joined value type-checked against the WRONG signature: the issue's repro
// `(if k = 0 then h.F else h.H)` with `F: (int) -> int` and `H: (string) -> int`
// compiled, and `a(1)` — an `int` — was dispatched to the `(string) -> int`
// closure.
//
// MEASURED on r30-c1 (the base of this branch), with the real `bezelc`:
//   q01 (the `if` spelling)     -> ACCEPTED, printed `7`
//   q02 (the `case` spelling)   -> ACCEPTED, printed `7`
//   q03 (the `case` + null arm) -> ACCEPTED, printed `7`
// The `7` is `H`'s body — the `(string) -> int` closure — reached with an
// `int`.
//
// The rows below are RED on that base: each program's arms/branches have no
// common type, so the base compiler ACCEPTED it and the row's
// "rejected at compile time" assertion failed.
//
// The FUNCTION VALUE IS A FIELD READ, NOT A LOCAL. The rows take the
// function-typed value from a FIELD of a holder object. That is deliberate: a
// `case` arm that reads a LOCAL holding a closure leaks that closure — a
// separate, pre-existing defect in the `case` path's closure handling, filed
// as #9472 — and a row that leaked would fail the gate's whole-suite ASan
// cycle. A field read is a BORROW of the holder's closure (§28.9), so the arm
// adds no reference of its own.
//
// The last row is the suite's BOUNDARY CONTROL: the admitting twin (two arms
// with IDENTICAL signatures), on the checked AOT path, looped 200 times, with
// the stdout, the exit code and a zero-leak assertion. It is GREEN on the
// base (the join was admitted there too) and RED under a plausible wrong fix —
// one that rejected every function-type join, or that took the SECOND arm's
// type instead of the first — and the commit body names it. It is the one
// check a conformance-corpus case cannot express: a per-evaluation reference
// leak over 200 iterations, under ASan.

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

// The §27.1.1 diagnostic: the §20 "no common type" error for a join between
// two FUNCTION types. It names the rule that decides it — "two function types
// share a common type only under §27.1.1's narrow variance rule" — and it
// carries the §27.1.1 citation.
bool reportsFunctionJoinMismatch(const JitResult& r) {
    return bezel::test::diagnosticMessageContains(r, "no common type") &&
           bezel::test::diagnosticMessageContains(r, "27.1.1");
}

}  // namespace

// THE ISSUE'S REPRO, VERBATIM — the `if` spelling. `F` is `(int) -> int` and
// `H` is `(string) -> int`; the branches have no common type under §20
// (§27.1.1: the parameter slot is a primitive, hence invariant), so the
// expression is a compile error. On the base compiler this program was
// ACCEPTED and printed `7` — `H`'s body, reached with an `int`.
BEZEL_TEST(sema_function_type_join_9474,
           if_branches_of_different_param_type_rejected_spec_27_1_1) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public H: (string) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
    H := lambda(s: string): int => 7;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 1;
    var h := new Holder();
    var a := (if k = 0 then h.F else h.H);
    Console.WriteLine(a(1));
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsFunctionJoinMismatch(r));
}

// The `case` spelling of the same join: the arms are the two function types,
// with no bare `null` arm beside them.
BEZEL_TEST(sema_function_type_join_9474,
           case_arms_of_different_param_type_rejected_spec_27_1_1) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public H: (string) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
    H := lambda(s: string): int => 7;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 1;
    var h := new Holder();
    var a := (case k of 0 => h.F, _ => h.H);
    Console.WriteLine(a(1));
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsFunctionJoinMismatch(r));
}

// The `case` spelling WITH a bare `null` arm beside the two function arms.
// §20 *Bare `null`* (v0.360): "A bare `null` branch likewise imposes no
// constraint of its own: it target-types to the **nullable form** of the other
// branches' common type" — so the null arm lifts the OTHER arms' common type,
// and the other arms have none: the join is rejected, and the null arm does
// not paper over it.
//
// On the base compiler this program was ACCEPTED as `((int) -> int)?` — the
// first arm's type — and `a(1)` was dispatched to the `(string) -> int`
// closure. (The base rejected the same program before the #9430 fix, as
// `Object?`; the #9430 fix routed the null-arm spelling into the same join.)
BEZEL_TEST(sema_function_type_join_9474,
           case_arms_of_different_param_type_with_null_arm_rejected_spec_27_1_1) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public H: (string) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
    H := lambda(s: string): int => 7;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 1;
    var h := new Holder();
    var a := (case k of 0 => h.F, 1 => h.H, _ => null);
    if a <> null then Console.WriteLine(a(1)); end if;
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsFunctionJoinMismatch(r));
}

// A RETURN-slot mismatch: `(int) -> int` and `(int) -> string`. §27.1.1's
// second bullet makes a class/interface return slot covariant; a PRIMITIVE
// return slot is invariant ("Value-typed, record-typed, and primitive slots are
// invariant"), so the pair has no common type under §20.
BEZEL_TEST(sema_function_type_join_9474,
           case_arms_of_different_return_type_rejected_spec_27_1_1) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public G: (int) -> string;
  public constructor()
    F := lambda(x: int): int => x + 100;
    G := lambda(x: int): string => "s";
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 1;
    var h := new Holder();
    var a := (case k of 0 => h.F, _ => h.G);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsFunctionJoinMismatch(r));
}

// The same return-slot mismatch in the `if` spelling.
BEZEL_TEST(sema_function_type_join_9474,
           if_branches_of_different_return_type_rejected_spec_27_1_1) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public G: (int) -> string;
  public constructor()
    F := lambda(x: int): int => x + 100;
    G := lambda(x: int): string => "s";
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 1;
    var h := new Holder();
    var a := (if k = 0 then h.F else h.G);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsFunctionJoinMismatch(r));
}

// An ARITY mismatch: `(int) -> int` and `(int, int) -> int`. §27.1.1's
// precondition: "every rule below is slot-wise over **equal parameter
// counts**: a value is never usable at a function type with a different number
// of parameter slots, whatever the slots' types".
BEZEL_TEST(sema_function_type_join_9474,
           case_arms_of_different_arity_rejected_spec_27_1_1) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public G: (int, int) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
    G := lambda(x: int, y: int): int => x + y;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 1;
    var h := new Holder();
    var a := (case k of 0 => h.F, _ => h.G);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsFunctionJoinMismatch(r));
}

// The same arity mismatch in the `if` spelling.
BEZEL_TEST(sema_function_type_join_9474,
           if_branches_of_different_arity_rejected_spec_27_1_1) {
    auto r = runAot(R"bzl(module M;
public class Holder
  public F: (int) -> int;
  public G: (int, int) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
    G := lambda(x: int, y: int): int => x + y;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 1;
    var h := new Holder();
    var a := (if k = 0 then h.F else h.G);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsFunctionJoinMismatch(r));
}

// THE ADMITTING TWIN — the suite's boundary control. Two arms with IDENTICAL
// signatures: §20 admits them ("identical types trivially"), the join is
// `(int) -> int`, and the call through the joined value dispatches to the
// selected arm's closure.
//
// The row loops 200 times under the CHECKED AOT path (ASan over the generated
// module plus LeakSanitizer at exit) and asserts the stdout, the exit code
// and zero leaked allocations: a reference the `case` path minted per
// evaluation and never discharged would show up as 200 leaked allocations.
// It is GREEN on the base (the join was admitted there too) and RED under a
// plausible wrong fix — one that rejected every function-type join, or that
// took the SECOND arm's type instead of the first.
BEZEL_TEST(sema_function_type_join_9474,
           identical_signatures_still_join_spec_27_1_1) {
    auto r = runAotChecked(R"bzl(module M;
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
    var h := new Holder();
    var total := 0;
    for var i in 0..<200 do
      var k := 0;
      var a := (case k of 0 => h.F, _ => h.G);
      total := total + a(1);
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
