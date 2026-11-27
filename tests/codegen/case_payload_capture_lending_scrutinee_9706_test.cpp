// fix #9706 (§19.3 *Case patterns* / §27.5 *Closures* / §28.9
// *Runtime-managed types*, v0.360): a lambda formed in a `case` arm that
// captures the arm's string PAYLOAD BINDING and is stored past the call gives
// back a reference its capture never took.
//
// THE DEFECT. A pattern binding extracts the payload RAW (no retain), so it
// aliases whatever reference the scrutinee's storage holds. §27.5 makes a
// capture a new holder of the binding, and the env destructor releases the
// captured string. Which reference that release balances depends on the
// scrutinee:
//   * over a LOCAL or a by-value record / choice PARAMETER the escape walks
//     WITHHOLD the source's scope-end release when an arm binding is captured,
//     and the first env inherits it — balanced;
//   * over `this` (§9.4: a value receiver is a borrow), a field read, or a
//     `string` parameter nothing is withheld, so the env released a
//     reference nobody took: the issue's "refcount over-release (string)",
//     and a heap-use-after-free over a `string` parameter.
// And inside a LOOP the arm binding's capture cell was never counted, so its
// holder was never nulled and every pass shared ONE cell: every closure read
// the LAST pass's payload (wrong output) and every env released that one
// string (an over-release). The `int` twin was already counted and correct.
// A record-destructuring binding never recorded its declaring scope, so its
// cell was never counted either: the same shared cell, wrong output for an
// `int` field too.
//
// THE FIX. (1) A binding bound from a scrutinee that LENDS its payload
// (`this`, a member / indexer read, a non-value-shaped parameter, a `for`
// variable, a binding of an enclosing lending arm) RETAINS at its first
// capture, as a captured parameter does (#2689); a binding over a local or a
// by-value record / choice parameter keeps inheriting the withheld release.
// (2) A pattern binding's `string` cell joins the counted-cell protocol
// (#9631's admission), so each pass gets a fresh cell (§27.5 "each execution
// of its declaration binds a fresh variable"). (3) A record-destructuring
// binding records its declaring scope depth, as the choice-case binding does
// (#4523).
//
// ORACLE. `runAotChecked` (LeakSanitizer ON, generated-code ASan per the
// lane's forced mode). Every row asserts the exact stdout — data-dependent on
// each pass's own payload, so a shared cell that reads the last pass cannot
// pass — and 0 leaked allocations / bytes. Every row loops 200 times.
//
// FAIL-WITHOUT (MEASURED on r30-c1 @ 6e64f0daa, `bezelc --sanitize=address`):
//   row 1  prints 21100, then "refcount over-release (string)" (rc 134);
//   row 2  heap-use-after-free in lam$0;
//   row 3  prints 800 (correct 690), then the over-release;
//   row 4  prints 40800 (correct 20900), then the over-release;
//   row 5  1600 B / 200 allocations leaked (the uncounted cell). Under the
//          plausible wrong fix that retains at EVERY pattern-binding capture
//          (not only over a lending scrutinee) this row leaks the strings
//          instead (the withheld release is never discharged).
// The two CONTROLS (rows 6, 7) are green on the base and stay green.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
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

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The 200-pass driver every row but 3, 4 and the controls shares: `Reg`
// registers one closure per call into `fs`, and Main sums the counts and then
// every closure's result. `p1000`..`p1199` are five characters each.
const char* kShape =
    "module M; import System; "
    "public choice Shape Circle(r: int), Named(n: string); "
    "  public method RegN(xs: Array<() -> int>): int "
    "    case this of "
    "      Named(n) => xs.Add(lambda() => n.Length), "
    "      Circle(r) => xs.Add(lambda() => r) "
    "    end case; "
    "    return xs.Count; "
    "  end RegN; "
    "end Shape; ";

std::string withMain(const std::string& prefix, const std::string& reg,
                     const std::string& call) {
    return prefix +
           "public class Program " + reg +
           "  public static method Main() "
           "    var fs := new Array<() -> int>(); "
           "    var i := 0; "
           "    var total := 0; "
           "    while i < 200 do " + call +
           "      i := i + 1; "
           "    end; "
           "    for var f in fs do total := total + f(); end; "
           "    Console.WriteLine(total); "
           "  end Main; "
           "end Program;";
}

} // namespace

// Row 1 — THE ISSUE'S REPRO: `case this of Named(n) => xs.Add(lambda() =>
// n.Length)` in a value-like choice's own method, called on a local. `this`
// is a borrow (§9.4), so the capture is a new holder (§27.5) that must take a
// reference of its own. 20100 (the counts 1..200) + 200 × 5.
BEZEL_TEST(case_payload_capture_lending_scrutinee_9706,
           case_this_payload_captured_by_stored_lambda_retains_spec_27_5) {
    auto r = runAotChecked(withMain(
        kShape, "",
        "      var sh := Shape.Named(\"p\" + (i + 1000).ToString()); "
        "      total := total + sh.RegN(fs); "));
    didNotCrash(r, 0, "21100\n");
    assertNoLeak(r);
}

// Row 2 — a `string` PARAMETER as the scrutinee (`case t of var u`): the
// caller's temporary argument is released after the call, so an env that
// took no reference reads freed memory. 20100 + 200 × 5.
BEZEL_TEST(case_payload_capture_lending_scrutinee_9706,
           case_string_param_binding_captured_by_stored_lambda_retains_spec_27_5) {
    auto r = runAotChecked(withMain(
        "module M; import System; ",
        "  public static method Reg(t: string, xs: Array<() -> int>): int "
        "    case t of "
        "      var u => xs.Add(lambda() => u.Length) "
        "    end case; "
        "    return xs.Count; "
        "  end Reg; ",
        "      total := total + Reg(\"p\" + (i + 1000).ToString(), fs); "));
    didNotCrash(r, 0, "21100\n");
    assertNoLeak(r);
}

// Row 3 — a choice LOCAL matched inside a loop: each pass's arm binding is a
// fresh variable (§27.5), so each closure reads its own pass's payload.
// `p0`..`p199`: 10 × 2 + 90 × 3 + 100 × 4 = 690 (a shared cell prints 800).
BEZEL_TEST(case_payload_capture_lending_scrutinee_9706,
           case_local_payload_captured_in_loop_gets_fresh_cell_spec_27_5) {
    auto r = runAotChecked(withMain(
        "module M; import System; "
        "public choice Shape Circle(r: int), Named(n: string); end Shape; ",
        "",
        "      var sh := Shape.Named(\"p\" + i.ToString()); "
        "      case sh of "
        "        Named(n) => fs.Add(lambda() => n.Length), "
        "        Circle(r) => fs.Add(lambda() => r) "
        "      end case; "));
    didNotCrash(r, 0, "690\n");
    assertNoLeak(r);
}

// Row 4 — RECORD DESTRUCTURING inside a loop: `P(a, b)` binds both fields,
// and the closure reads both. 200 × 5 + (0 + … + 199) = 20900 (a shared cell
// reads the last pass's `b` = 199 every time: 40800).
BEZEL_TEST(case_payload_capture_lending_scrutinee_9706,
           record_destructuring_captured_in_loop_gets_fresh_cell_spec_27_5) {
    auto r = runAotChecked(withMain(
        "module M; import System; public record P(a: string, b: int); ",
        "",
        "      var s := \"p\" + (i + 1000).ToString(); "
        "      var p := new P(s, i); "
        "      case p of "
        "        P(a, b) => fs.Add(lambda() => a.Length + b) "
        "      end case; "));
    didNotCrash(r, 0, "20900\n");
    assertNoLeak(r);
}

// Row 5 — a choice LOCAL in the callee (not a lending scrutinee): the escape
// walk withholds `sh`'s release and the env inherits it, so the capture must
// NOT retain again; the arm binding's cell is now counted (was 1600 B / 200
// leaked). 20100 + 200 × 6 (`p1000x`).
BEZEL_TEST(case_payload_capture_lending_scrutinee_9706,
           case_local_payload_capture_inherits_withheld_release_spec_28_9) {
    auto r = runAotChecked(withMain(
        "module M; import System; "
        "public choice Shape Circle(r: int), Named(n: string); end Shape; ",
        "  public static method Reg(t: string, xs: Array<() -> int>): int "
        "    var sh := Shape.Named(t + \"x\"); "
        "    case sh of "
        "      Named(n) => xs.Add(lambda() => n.Length), "
        "      Circle(r) => xs.Add(lambda() => r) "
        "    end case; "
        "    return xs.Count; "
        "  end Reg; ",
        "      total := total + Reg(\"p\" + (i + 1000).ToString(), fs); "));
    didNotCrash(r, 0, "21300\n");
    assertNoLeak(r);
}

// CONTROL (green on the base) — a NON-escaping lambda called inside the arm:
// the cell and the payload stay balanced. 200 × 5.
BEZEL_TEST(case_payload_capture_lending_scrutinee_9706,
           control_case_payload_nonescaping_lambda_balanced_spec_27_5) {
    auto r = runAotChecked(withMain(
        "module M; import System; "
        "public choice Shape Circle(r: int), Named(n: string); end Shape; ",
        "",
        "      var sh := Shape.Named(\"p\" + (i + 1000).ToString()); "
        "      case sh of "
        "        Named(n) => do "
        "          var g := lambda() => n.Length; "
        "          total := total + g(); "
        "        end, "
        "        Circle(r) => total := total + r "
        "      end case; "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// CONTROL (green on the base) — the `int` payload twin of row 3: a scalar
// content was already counted, so each pass already had its own cell.
// 0 + … + 199 = 19900.
BEZEL_TEST(case_payload_capture_lending_scrutinee_9706,
           control_case_int_payload_captured_in_loop_spec_27_5) {
    auto r = runAotChecked(withMain(
        "module M; import System; "
        "public choice Shape Circle(r: int), Named(n: string); end Shape; ",
        "",
        "      var sh := Shape.Circle(i); "
        "      case sh of "
        "        Named(n) => fs.Add(lambda() => n.Length), "
        "        Circle(r) => fs.Add(lambda() => r) "
        "      end case; "));
    didNotCrash(r, 0, "19900\n");
    assertNoLeak(r);
}
