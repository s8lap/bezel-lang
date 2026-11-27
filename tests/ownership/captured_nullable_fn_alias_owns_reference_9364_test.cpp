// Regression test for issue #9364 — a NULLABLE function-typed local bound from
// an `Array` element read and CAPTURED by a lambda took no reference of its
// own, so it dangled once the `Array` released its own reference to the
// element: `var g := arr[0]; var h := lambda() => g!(); arr.Clear()` was a
// heap-use-after-free. The residue of #9327 (which fixed the UNCAPTURED
// spelling).
//
// THE RULE. §28.9 (v0.360): a function value is runtime-managed and lives
// until its LAST holder lets go. A local read out of an array before the
// array releases its own reference to that element is a second holder, so it
// must keep the value alive across the release — captured or not. §27.5: a
// captured variable is shared by reference (§27.5's cell), so the capturing
// closure reads the SAME value the local names.
//
// THE DEFECT. Two classifications of the same local disagreed.
//
//   1. `collectClosureReleaseEligible` (src/codegen/LlvmBackend_Setup.cpp)
//      admitted a NULLABLE function-typed local bound from an `Array` element
//      read as an OWNED ALIAS (it takes its own reference at the bind,
//      `closureAliasOwned_`, fix #8440 / #8479 / #9327) only when NO lambda
//      captured it (`isCapturedByLambda`). A CAPTURED one therefore held the
//      ARRAY's reference, and its `:=` overwrite was a plain store
//      (`lowerClosureLocalReassign` / `lowerCapturedClosureLocalReassign`
//      bail on `nullable`), so the cell the capture reads held a value nobody
//      owned: `arr.Clear()` freed it and the closure read it —
//      heap-use-after-free.
//
//   2. `collectCapturedCellClosureLocals` (the same file) classified a
//      captured local as a captured CELL only for a NON-nullable function
//      type, and the env destructor's content release reads that
//      classification. A captured NULLABLE function local was therefore
//      neither a captured cell nor released by the env destructor: the
//      deferred content release that replaces the env destructor's release
//      when the enclosing body writes the cell is gated on the same set, so
//      NEITHER fired and the reference the alias owned leaked
//      (12800 B over 200 iterations).
//
// THE FIX. The nullable function type (`T?`, the carrier of a function value)
// is classified like the non-nullable one: a captured nullable alias owns its
// reference from the bind, the capture machinery takes it over, and the
// release happens exactly once (the env destructor, or the deferred content
// release that replaces it when the enclosing body writes the cell). The
// `isCapturedByLambda` exclusion is gone, so the two classifications cannot
// disagree.
//
// ORACLE. `runAotChecked` (ASan over the generated module + LeakSanitizer);
// each loop runs 200x so a leak or a use-after-free cannot hide under
// sanitizer noise, and each row asserts the program's own output.
//
// per §28.9, §27.5, v0.360 (issue #9364)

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

// LeakSanitizer counted nothing and AddressSanitizer did not fire.
void assertNoSanitizerReport(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program compiled, the sanitizer leg really ran (a toolchain SKIP fails
// the row), it exited normally with the exact expected output, and neither
// sanitizer fired.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoSanitizerReport(r);
}

}  // namespace

// ROW 1 — the ISSUE'S OWN REPRO: `var g := arr[0]; var h := lambda() => g!()
// + 1; g := arr[1]; arr.Clear();`.
//
// The capture shares the local by reference (§27.5), so the closure reads the
// value the local holds AFTER the overwrite: `g!()` is 3 and `h()` is 3 + 1 =
// 4, i.e. 7 per iteration and 1400 over 200.
//
// RED on the base: heap-use-after-free (the array released the element the
// captured alias still named).
BEZEL_TEST(captured_nullable_fn_alias_owns_reference_9364,
           issue_repro_captured_alias_survives_clear_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := arr[0];
      var h := lambda() => g!() + 1;
      g := arr[1];
      arr.Clear();
      acc := acc + g!() + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "1400\n");
}

// ROW 2 — the ESCAPE-BEFORE-CAPTURE shape the issue's addendum measured: the
// alias escapes (it is passed to a function) BEFORE the lambda captures it.
// That escape is what #9327's capture test stopped at, so the alias was
// admitted as an owned alias even though it WAS captured — and the capture
// machinery, which classified only non-nullable captured locals, never
// released the reference it owned.
//
// `Program.Call(g)` reads the alias (2), the closure reads the overwritten
// value (5 + 1 = 6), and `g!()` reads 5: 2 + 6 + 5 = 13 per iteration and
// 2600 over 200.
//
// RED on the base: 12800 B leaked in 200 allocations (the program's output
// was already correct).
BEZEL_TEST(captured_nullable_fn_alias_owns_reference_9364,
           escape_before_capture_leaks_nothing_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Call(f: (() -> int)?): int
    return f!();
  end Call;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 5);
      var g := arr[0];
      acc := acc + Program.Call(g);
      var h := lambda() => g!() + 1;
      g := arr[1];
      arr.Clear();
      acc := acc + h() + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "2600\n");
}

// ROW 3 — the NULLABLE-NULL CONTROL: the captured alias gives its reference
// back when it is overwritten with `null`, and the closure then reads the
// null through the shared cell.
//
// The retain and the release of a null are no-ops (`bz_closure_retain` /
// `bz_closure_release` are null-safe), so the row asserts that the NULL
// path is clean and that the reference the alias held for the element the
// `Array` released is given back exactly once.
//
// GREEN on the base (the base's captured nullable alias owns no reference at
// all, so there is nothing to give back) — kept as this suite's ONE
// boundary control, because it is RED under a plausible wrong fix: an
// "admit the captured nullable alias as an owned alias" that leaves the
// overwrite a plain store strands the alias's reference on the element the
// `Array` released (12800 B over 200 iterations). A corpus case cannot
// express the check — it needs `assertNoLeak` over 200 iterations.
BEZEL_TEST(captured_nullable_fn_alias_owns_reference_9364,
           nullable_null_captured_alias_releases_its_reference_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      var g := arr[0];
      var h := lambda(): int => (if g = null then 0 else g!());
      g := null;
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "0\n");
}

// ROW 4 — the ASSIGNED spelling of the captured alias: `var g: (() -> int)?
// := null;` and then `g := arr[0];` — the local owns its reference from the
// first assignment on, and the capture takes it over.
//
// The closure reads the element (2 + 1 = 3) and `g!()` reads it too (2):
// 5 per iteration and 1000 over 200.
//
// RED on the base: heap-use-after-free.
BEZEL_TEST(captured_nullable_fn_alias_owns_reference_9364,
           assigned_spelling_captured_alias_survives_clear_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      var g: (() -> int)? := null;
      g := arr[0];
      var h := lambda() => g!() + 1;
      arr.Clear();
      acc := acc + g!() + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "1000\n");
}
