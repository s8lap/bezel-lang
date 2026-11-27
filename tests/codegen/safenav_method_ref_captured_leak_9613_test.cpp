// Regression tests for issue #9613 — a local bound from a `?.` METHOD
// REFERENCE (`var q := hn?.M`) and then CAPTURED by a lambda leaked its
// 64 B closure cell (and the 8 B receiver-capture env) on every iteration.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §7.5 (v0.360) *Null-conditional access*: `a?.M` is `null` when `a` is
//     null; otherwise it is the member's value lifted to nullable. For a
//     METHOD the value is §27.6's "reference to an instance method … forms a
//     function value bound to the receiver".
//   * §27.6 (v0.360): forming that function value MINT a fresh cell — one
//     +1 production (§28.3.4 / §28.9).
//   * §27.5 (v0.360) *Closures*: a closure captures the variables of its
//     enclosing scope it references, BY REFERENCE — so the captured local's
//     value lives in a shared capture cell.
//   * §28.9 (v0.360): a function-typed value is runtime-managed — "every
//     reference to that object is given back exactly once, by the holder that
//     took it". A captured local's own scope-end release is SUPPRESSED (the
//     capture takes it over) and the capturing environment's destructor
//     gives the reference back.
//
// THE DEFECT. The capture path classified the captured content by the
// captured local's DECLARED TYPE (`semaTy->kind == Function`), and a local
// bound from `hn?.M` has NO declared type: sema does not type a `?.` access
// to a METHOD (a method has no storage component, so `resolveNullCondMember`
// leaves the node UNTYPED), so the local inherits no type. Meanwhile #9602
// made `hn?.M` a +1 PRODUCER, so the local owns a +1 and the capture takes
// NO reference of its own — while the environment destructor, gated on the
// TYPE, gave NOTHING back. The cell's single reference was never discharged.
//
// MEASURED on the base (r30-c1 @ 8af7f548b, the issue's own repro over 200
// iterations under ASan): "SUMMARY: AddressSanitizer: 14328 byte(s) leaked
// in 398 allocation(s)" — one 64 B cell + its 8 B env per iteration. The
// program's OUTPUT was correct (20900).
//
// THE FIX classifies the captured content by the ONE producer predicate
// (`exprMintsClosureCell`, which reads `isPlusOneClosureProducer` — #9602's
// own admission included) when the local has no declared type, so the `?.`
// form is treated exactly like the dot form `h.M`.
//
// ORACLE. `runAotChecked` — the checked AOT path: compile, link, native exec
// with ASan over the generated module and LeakSanitizer at exit.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The checked oracle ran (no toolchain skip), the program exited with `0`,
// printed exactly `out`, neither AddressSanitizer nor the runtime's §28.9
// over-release check fired, and LeakSanitizer counted nothing.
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
// ROW 1 — the issue's LITERAL repro: a `?.` method reference bound to a
// local and CAPTURED by a lambda, 200 iterations under the checked oracle.
//
// §27.6: the reference forms a fresh +1 cell; §27.5: the capture holds it by
// reference; §28.9: the reference is given back exactly once. Every
// iteration's `M(i)` = i + 5, so the sum is 19900 + 5 x 200 = 20900.
//
// RED on the base: "14328 byte(s) leaked in 398 allocation(s)" — one 64 B
// cell + its 8 B env per iteration.
// ===========================================================================
BEZEL_TEST(safenav_method_ref_captured_leak_9613,
           issue_repro_captured_safenav_method_reference_is_clean_spec_27_6_28_9) {
    expectCheckedClean(runAotChecked(std::string(kHeader) + R"BZL(
  public static method Main(): int
    var sum := 0;
    var dflt: (int) -> int := G;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := null;
      if i >= 0 then hn := h; end if;
      var q := hn?.M;
      var l := lambda(x: int) => (q ?? dflt)(x);
      sum := sum + l(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL"),
                       "20900\n");
}

// ===========================================================================
// ROW 2 — the NULL-receiver arm: a `?.` method reference over a null
// receiver is null (§7.5), so the `??` join selects the right operand
// (§7.7) and the captured value is null — the release must be null-safe.
//
// Even `i` binds the receiver (`M(i)` = i + 5): 9900 + 5 x 100 = 10400.
// Odd `i` leaves it null (`G(i)` = i + 1): 10000 + 1 x 100 = 10100.
// Total 20500.
//
// RED on the base: the same 64 B cell + 8 B env per NON-NULL iteration.
// ===========================================================================
BEZEL_TEST(safenav_method_ref_captured_leak_9613,
           alternating_null_receiver_capture_is_clean_spec_7_5_28_9) {
    expectCheckedClean(runAotChecked(std::string(kHeader) + R"BZL(
  public static method Main(): int
    var sum := 0;
    var dflt: (int) -> int := G;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := null;
      if i mod 2 = 0 then hn := h; end if;
      var q := hn?.M;
      var l := lambda(x: int) => (q ?? dflt)(x);
      sum := sum + l(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL"),
                       "20500\n");
}

// ===========================================================================
// ROW 3 — TWO captures of the SAME `q`: the first capture inherits the local's
// own +1 (the local's scope-end release is suppressed by the capture) and the
// SECOND capture must take a reference of its own — so the two environment
// destructors give back exactly two references, and the cell is freed once.
//
// Both lambdas call `M(i)` = i + 5, so the sum is 2 x 20900 = 41800.
//
// RED on the base: the same per-iteration leak (the environments gave
// nothing back at all).
// ===========================================================================
BEZEL_TEST(safenav_method_ref_captured_leak_9613,
           two_captures_of_the_same_safenav_method_reference_are_clean_spec_27_6_28_9) {
    expectCheckedClean(runAotChecked(std::string(kHeader) + R"BZL(
  public static method Main(): int
    var sum := 0;
    var dflt: (int) -> int := G;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := null;
      if i >= 0 then hn := h; end if;
      var q := hn?.M;
      var l1 := lambda(x: int) => (q ?? dflt)(x);
      var l2 := lambda(x: int) => (q ?? dflt)(x);
      sum := sum + l1(i) + l2(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL"),
                       "41800\n");
}
