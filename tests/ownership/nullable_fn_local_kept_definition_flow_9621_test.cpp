// Regression test for issue #9621 — a KEPT nullable function-typed local
// whose definitions the per-definition analysis could not follow kept EVERY
// value it held, and a kept local declared in a loop body lost the
// scope-end release of the value it was overwritten with.
//
// THE RULE. §28.9 (v0.360): a function value is runtime-managed — "the
// type's lifetime is managed by the runtime without user involvement" — so
// each holder that took a reference gives exactly that one back, and a value
// a site holds WITHOUT a reference must stay alive. §6.6 (v0.360): "`x ??= e`
// assigns `e` only when `x`'s current value is null" — the compound store
// displaces nothing.
//
// THE DEFECT. `collectClosureReleaseEligible`
// (src/codegen/LlvmBackend_Setup.cpp), the reaching-definition analysis
// that decides, per DEFINITION of a reassigned closure local, whether the
// overwrite releases the displaced value (closureReassignKeepsOld_) and
// whether the local keeps its scope-end release (closureReassignedKeptAtExit_):
//
//   (a) a local declared in a NESTED statement list (every shape of the
//       issue: the declaration sits in a `for` body) answered "kept at
//       exit" whenever ANY of its definitions had ever been kept. A
//       definition kept by `b := g;` / `var t := k ?? g;` and then
//       overwritten (`g := lambda …;`) therefore also lost the release of
//       the NEW value: two closures leaked per iteration where the
//       pre-#9365 base leaked one.
//   (b) a `g ??= e;` store made the analysis give up, and fix-forward
//       #9365's fallback then kept every value the local held — no
//       overwrite release and no scope-end release.
//   (c) the forwarded-bind pass read the bind of a forwarded local into an
//       OWNED alias (`var t := k ?? g; var u := t;`, where `u` takes its own
//       reference) as a keep of `g`'s value, which erased `g`'s scope-end
//       release.
//
// THE FIX. (a) the nested local's verdict is read at the points its scope
// ends (the end of the declaring list, `break` / `continue`, the method's
// exits); (b) `g ??= e;` is a definition that keeps every reaching one and
// adds the store's own; (c) the owned-alias bind is reference-taking.
//
// The issue's own shapes (rows 1-5) still leak the value the reference-less
// holder (`b`, the `Object` local, the `if` / `??` bind) keeps: that holder
// takes no reference and never gives one back (#6213 / #8881's class). The
// rows bound the leak at ONE closure per iteration (200 allocations), the
// pre-#9365 level; the base leaks two (400).
//
// ORACLE. `runAotChecked` (ASan over the generated module + LeakSanitizer);
// each loop runs 200x, and each row asserts the program's own output.
//
// per §28.9, §6.6, §27.2, v0.360 (issue #9621)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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

// The program compiled, the sanitizer leg really ran, it printed exactly
// `expectedOut`, and AddressSanitizer did not fire (no use-after-free, no
// double free, no runtime over-release). Returns the number of leaked
// allocations LeakSanitizer counted (~0 for a report without a SUMMARY).
unsigned long long leakedAllocationsOf(const std::string& prog,
                                       const std::string& expectedOut) {
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, expectedOut);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("did not compile") == std::string::npos);
    unsigned long long bytes = 0, allocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    if (!sawSummary &&
        text.find("ERROR: LeakSanitizer") != std::string::npos)
        return ~0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s)\n";
    return sawSummary ? allocs : 0ull;
}

// No sanitizer report at all and a normal exit.
void expectClean(const std::string& prog, const std::string& expectedOut) {
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedOut);
    const std::string text = diagnosticText(r);
    unsigned long long bytes = 0, allocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The loop every row below runs its body in.
std::string inLoop(const std::string& body) {
    return "module P;\n"
           "import System;\n"
           "import System.Collections;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var acc := 0;\n"
           "    for var i in 0..<200 do\n" +
           body +
           "    end for;\n"
           "    Console.WriteLine(acc);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 1 — the issue's m01: a `null`-initialised nullable local `b` takes
// `g`'s value (a plain store: `b` owns nothing), then `g` is overwritten.
// The overwrite must keep the value `b` names (it does), and `g`'s NEW value
// is released at the end of the iteration.
//
// 1 + 5 per iteration: 1200 over 200.
//
// RED on the base: 400 allocations leaked (the new value too).
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           issue_m01_null_init_alias_then_overwrite_spec_28_9) {
    const std::string src = inLoop(
        "      var g: (() -> int)? := lambda() => 1;\n"
        "      var b: (() -> int)? := null;\n"
        "      b := g;\n"
        "      g := lambda() => 5;\n"
        "      acc := acc + b!() + g!();\n");
    BEZEL_EXPECT_TRUE(leakedAllocationsOf(src, "1200\n") <= 200ull);
}

// ROW 2 — the issue's m12: an `Object`-typed local bound from `g`.
//
// RED on the base: 400 allocations leaked.
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           issue_m12_object_alias_then_overwrite_spec_28_9) {
    const std::string src = inLoop(
        "      var g: (() -> int)? := lambda() => 1;\n"
        "      var b: Object := g;\n"
        "      g := lambda() => 5;\n"
        "      var f := b as (() -> int)?;\n"
        "      acc := acc + f!() + g!();\n");
    BEZEL_EXPECT_TRUE(leakedAllocationsOf(src, "1200\n") <= 200ull);
}

// ROW 3 — the issue's m13: an `if`-expression bind over `g` and `null`.
//
// RED on the base: 399 allocations leaked.
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           issue_m13_if_join_bind_then_overwrite_spec_28_9) {
    const std::string src = inLoop(
        "      var g: (() -> int)? := lambda() => 1;\n"
        "      var t := (if i >= 0 then g else null);\n"
        "      g := lambda() => 5;\n"
        "      acc := acc + t!() + g!();\n");
    BEZEL_EXPECT_TRUE(leakedAllocationsOf(src, "1200\n") <= 200ull);
}

// ROW 4 — the issue's m14: a `??` bind (`k` is null, so `t` is `g`'s value).
//
// RED on the base: 400 allocations leaked.
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           issue_m14_coalesce_bind_then_overwrite_spec_28_9) {
    const std::string src = inLoop(
        "      var g: (() -> int)? := lambda() => 1;\n"
        "      var k: (() -> int)? := null;\n"
        "      var t := k ?? g;\n"
        "      g := lambda() => 5;\n"
        "      acc := acc + t!() + g!();\n");
    BEZEL_EXPECT_TRUE(leakedAllocationsOf(src, "1200\n") <= 200ull);
}

// ROW 5 — the issue's f04: the `??` bind `t` is bound on into an OWNED alias
// `u`, then `g ??= arr[0];` (a no-op: `g` is not null) and `g := arr[1];`.
// `u` gives back the reference it took; `g` gives back the one it retained
// for `arr[1]`; only the value `t` names without a reference stays.
//
// 1 + 1 per iteration: 400 over 200.
//
// RED on the base: 400 allocations leaked (the `??=` made the analysis give
// up, and the bind into `u` read as a keep of `g`'s value).
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           issue_f04_owned_alias_of_coalesce_bind_and_coalesce_assign_spec_28_9) {
    const std::string src = inLoop(
        "      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();\n"
        "      arr.Add(lambda() => 2);\n"
        "      arr.Add(lambda() => 3);\n"
        "      var k: (() -> int)? := null;\n"
        "      var g: (() -> int)? := lambda() => 1;\n"
        "      var t := k ?? g;\n"
        "      var u := t;\n"
        "      g ??= arr[0];\n"
        "      g := arr[1];\n"
        "      arr.Clear();\n"
        "      acc := acc + t!() + u!();\n");
    BEZEL_EXPECT_TRUE(leakedAllocationsOf(src, "400\n") <= 200ull);
}

// ROW 6 — the issue's k02: `g ??= g;` over an owned alias of an `Array`
// element. §6.6: the store happens only when `g` is null, and then it
// stores `g`'s own `null` — it changes nothing. `g`'s reference (taken at
// the bind) is released at the end of the iteration, after `arr.Clear()`.
//
// 2 per iteration: 400 over 200.
//
// RED on the base: 200 allocations leaked (the fallback kept the value).
// It was a heap-use-after-free before fix #9365.
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           issue_k02_self_coalesce_assign_releases_spec_6_6) {
    const std::string src = inLoop(
        "      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();\n"
        "      arr.Add(lambda() => 2);\n"
        "      arr.Add(lambda() => 3);\n"
        "      var g := arr[0];\n"
        "      g ??= g;\n"
        "      arr.Clear();\n"
        "      acc := acc + g!();\n");
    expectClean(src, "400\n");
}

// ROW 7 — the issue's q16: `g ??= t;` stores the value of an owned alias
// `t` into a `g` that was set to `null`. The `??=` store takes a reference
// of its own (fix #9365), so `g` outlives both `t := null;` and
// `arr.Clear()`, and gives that reference back at the end of the iteration.
//
// 2 per iteration: 400 over 200.
//
// RED on the base: 200 allocations leaked. It was a heap-use-after-free
// before fix #9365.
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           issue_q16_coalesce_assign_from_alias_after_null_spec_6_6) {
    const std::string src = inLoop(
        "      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();\n"
        "      arr.Add(lambda() => 2);\n"
        "      arr.Add(lambda() => 3);\n"
        "      var g: (() -> int)? := arr[0];\n"
        "      var t := g;\n"
        "      g := null;\n"
        "      g ??= t;\n"
        "      t := null;\n"
        "      arr.Clear();\n"
        "      acc := acc + g!();\n");
    expectClean(src, "400\n");
}

// ROW 8 — an owned alias of a `??` bind RETURNED: `u` hands the caller the
// reference it took, `g` releases its own, and `g`'s lambda captures a
// local the method reassigns (a capture cell), which must not be freed with
// the method's scope — the caller still calls the closure.
//
// m = n + 1 and the closure returns m + 1, with n = i mod 3: the loop adds
// (i mod 3) + 2, 599 over 200.
//
// RED on the base: 600 allocations leaked (`g`'s reference was never given
// back, so its closure and the capture cell it names stayed live).
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           owned_alias_of_coalesce_bind_returned_capture_cell_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method R(n: int): (() -> int)?
    var m := n;
    m := m + 1;
    var k: (() -> int)? := null;
    var g: (() -> int)? := lambda() => m + 1;
    var t := k ?? g;
    var u := t;
    return u;
  end R;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var r := Program.R(i mod 3);
      acc := acc + r!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(src, "599\n");
}

// CONTROL 1 (green on the base) — the scope of `g` ends at `continue` too.
// `b` (declared outside the loop, a plain store: it owns nothing) names
// `g`'s first value across the iteration boundary; on the even iterations
// the `continue` leaves `g`'s scope with that value still the one `b` reads
// at the top of the next iteration. The scope-end release must not run
// there. A fix that read the nested scope's verdict at the end of the
// declaring list only (not at `continue`) releases it: a
// heap-use-after-free at `b!()`.
//
// 199 * 1 + 100 * 5 = 699.
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           control_continue_keeps_value_an_outer_holder_names_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    var b: (() -> int)? := null;
    for var i in 0..<200 do
      if b <> null then acc := acc + b!(); end if;
      var g: (() -> int)? := lambda() => 1;
      b := g;
      if i mod 2 = 0 then continue; end if;
      g := lambda() => 5;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    (void)leakedAllocationsOf(src, "699\n");
}

// CONTROL 2 (green on the base) — `g ??= e;` over a non-null `g` keeps the
// value it held, and that value is still the one `b` names without a
// reference. A fix that modelled the `??=` like `:=` (a new definition that
// replaces the reaching ones) would arm `g`'s scope-end release over the
// value `b` reads at the top of the next iteration: a heap-use-after-free.
//
// 199 * 1 + 200 * 1 = 399.
BEZEL_TEST(nullable_fn_local_kept_definition_flow_9621,
           control_coalesce_assign_keeps_value_an_outer_holder_names_spec_6_6) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    var b: (() -> int)? := null;
    for var i in 0..<200 do
      if b <> null then acc := acc + b!(); end if;
      var g: (() -> int)? := lambda() => 1;
      b := g;
      g ??= lambda() => 9;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    (void)leakedAllocationsOf(src, "399\n");
}
