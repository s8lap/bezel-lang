// Regression tests for issue #9602 — a METHOD REFERENCE through `?.`
// (`hn?.M`) lowered to NOTHING, so `hn?.M ?? G` read the left operand's
// closure cell through a null pointer (SIGSEGV at offset 8) and a local
// bound from `hn?.M` was a NULL function value whatever the receiver was.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §7.5 (v0.360) *Null-conditional access*: `a?.M` is `null` when `a` is
//     null; otherwise it is the member's value lifted to nullable. The
//     member here is a METHOD, so §27.6 (v0.360) governs the non-null value:
//     "a reference to an instance method forms a function value bound to the
//     receiver", captured by reference for a class-typed receiver.
//   * §7.7 (v0.360) *Evaluation*: "the right operand is evaluated only when
//     the left operand's value is `null`" — so a null receiver selects the
//     right operand `G`, and a non-null receiver selects the bound `M`.
//   * §28.9 / §28.3.4 (v0.360): the cell the reference forms is a fresh +1
//     production; the `??` join carries exactly one reference on every path.
//
// THE DEFECT. `lowerExprInner`'s NullCondMemberExpr arm had no MethodSymbol
// case: a `?.` access is a DISTINCT AST node, so the MemberAccessExpr arm's
// CG60 method-reference formation never ran for it, the access fell through
// to the storage-field path and the expression lowered to nothing (the
// #2434 zero-initialisation fallback). A `??` over that null `Value*` read
// the closure's fn pointer through null.
//
// THE FIX forms the §27.6 cell in the non-null arm of a null-checked branch
// (PHI with null), and makes `isPlusOneClosureProducer` admit it so the
// binding / the `??` join discharges the cell's single reference.
//
// ORACLE. `runAot` for the output rows (the real AOT path: compile, link,
// native exec); `runAotChecked` for the loop and the leak rows (the checked
// path with ASan over the generated module and LeakSanitizer at exit).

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

// The checked oracle ran (no toolchain skip), the program exited with `0`
// and printed exactly `out`, neither AddressSanitizer nor the runtime's
// §28.9 over-release check fired, and LeakSanitizer counted nothing.
void expectCheckedClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The issue's class and the right operand's method.
const char* kHeader = R"BZL(
module M;
public class Hx
  public method M(i: int): int => i + 5;
  public constructor() end constructor;
end Hx;
public class Program
  static method G(i: int): int => i + 1;
)BZL";

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: `hn?.M ?? G` with a NULL receiver.
// §7.5: `hn?.M` is null; §7.7 selects the right operand `G`, `G(1)` = 2.
//
// RED on the base: SIGSEGV (a read through null at offset 8).
// ===========================================================================
BEZEL_TEST(safenav_method_ref_coalesce_9602,
           issue_repro_null_receiver_selects_the_right_operand_spec_7_7) {
    const JitResult r = runAot(std::string(kHeader) + R"BZL(
  public static method Main(): int
    var hn: Hx? := null;
    var r := hn?.M ?? G;
    Console.WriteLine(r(1));
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// ===========================================================================
// ROW 2 — the mirror: a NON-NULL receiver selects the left operand, the
// §27.6 reference bound to the receiver: `M(1)` = 6.
//
// RED on the base: SIGSEGV (the left operand lowered to nothing whatever the
// receiver was).
// ===========================================================================
BEZEL_TEST(safenav_method_ref_coalesce_9602,
           non_null_receiver_selects_the_bound_method_spec_7_5_27_6) {
    const JitResult r = runAot(std::string(kHeader) + R"BZL(
  public static method Main(): int
    using var h := new Hx();
    var hn: Hx? := h;
    var r := hn?.M ?? G;
    Console.WriteLine(r(1));
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n");
}

// ===========================================================================
// ROW 3 — the `?.` method reference bound to a NULLABLE function local first
// (the spelling the issue says "works"): it only appeared to, because the
// local was a null function value for EVERY receiver. A non-null receiver
// must yield the bound `M`: `M(1)` = 6, not the right operand's 2.
//
// RED on the base: prints 2 (the local degraded to null, so `??` took `G`).
// ===========================================================================
BEZEL_TEST(safenav_method_ref_coalesce_9602,
           local_bound_from_a_non_null_receiver_is_the_bound_method_spec_7_5) {
    const JitResult r = runAot(std::string(kHeader) + R"BZL(
  public static method Main(): int
    using var h := new Hx();
    var hn: Hx? := h;
    var q: ((int) -> int)? := hn?.M;
    var r := q ?? G;
    Console.WriteLine(r(1));
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n");
}

// ===========================================================================
// ROW 4 — 200 iterations alternating a NULL and a NON-NULL receiver, under
// the checked oracle: ASan over the generated module and LeakSanitizer at
// exit. Even `i` binds the receiver (`M(i)` = i + 5), odd `i` leaves it null
// (`G(i)` = i + 1): 19900 + 5 x 100 + 1 x 100 = 20500. The join carries one
// +1 on EVERY path (§28.3.4), so nothing leaks and nothing is over-released.
//
// RED on the base: the first null iteration SIGSEGVs.
// ===========================================================================
BEZEL_TEST(safenav_method_ref_coalesce_9602,
           alternating_receivers_200_iterations_are_clean_spec_28_3_4) {
    expectCheckedClean(runAotChecked(std::string(kHeader) + R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := null;
      if i mod 2 = 0 then hn := h; end if;
      var r := hn?.M ?? G;
      sum := sum + r(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL"),
                       "20500\n");
}

// ===========================================================================
// ROW 5 — the nested join (#9531's fix-forward shape) over two `?.` method
// references, one receiver null and one not, with a producer right arm: the
// outer join is +1 on every path. `(n1?.M ?? n2?.M) ?? G` with `n1` null and
// `n2` non-null selects `n2`'s `M`: `M(1)` = 6.
//
// RED on the base: SIGSEGV.
// ===========================================================================
BEZEL_TEST(safenav_method_ref_coalesce_9602,
           nested_join_of_two_safenav_method_references_spec_7_7_28_3_4) {
    expectCheckedClean(runAotChecked(std::string(kHeader) + R"BZL(
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var n1: Hx? := null;
      var n2: Hx? := h;
      var r := (n1?.M ?? n2?.M) ?? G;
      t := t + r(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                       "1200\n");
}
