// fix #9720 (§19.3 *Case patterns* / §27.5 *Closures* / §28.9
// *Runtime-managed types*, v0.360): the NON-escaping twin of #9706. A lambda
// bound to a local in a deeper scope of a `case` arm (`Named(n) => do var g
// := lambda() => n.Length; k := g(); end`), capturing the arm's `string`
// payload binding over a scrutinee that LENDS its payload (`this`, a `string`
// parameter, a field read, an indexer read), gave back at the arm's end a
// reference nobody took: "refcount over-release (string)" (rc 134).
//
// THE DEFECT. A pattern binding extracts the payload RAW, so it owns no
// reference. The #3752 deferred CONTENT release (a capture in a strictly
// deeper scope by a non-escaping lambda) treats the first capture as
// inheriting "the local's single +1": it suppresses the envdtor's release and
// releases the cell's content once at the owner scope. Over a lending
// scrutinee there is no such +1, and the suppression also switched off
// #9706's first-capture retain, so the deferred release dropped the
// scrutinee owner's reference.
//
// THE FIX. Such a binding is not given the deferred release: it is captured
// the way a `string` PARAMETER is (#2689), so every capture retains and its
// envdtor releases. §27.5 makes the closure a holder, and §28.9 releases a
// runtime-managed reference once, when its last holder lets go.
//
// ORACLE. `runAotChecked` (LeakSanitizer ON), exact stdout and 0 leaked
// allocations / bytes; every row loops 200 times. `p1000`..`p1199` are five
// characters each.
//
// FAIL-WITHOUT (MEASURED on r30-c1 @ e62e12d81, `bezelc --sanitize=address`,
// and with --no-results-cache): rows 1-6 abort with "refcount over-release
// (string)" (rc 134). The two CONTROLS are green on the base and stay green:
// the held-back local (its withheld release must still be discharged exactly
// once) and a non-escaping plus an escaping lambda in one arm.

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


// The 200-pass driver: `call` runs once per pass with `s` = `p1000`..`p1199`,
// and Main sums its results and then every stored closure's result.
const char* kShape =
    "module M; import System; "
    "public choice Shape Circle(r: int), Named(n: string); "
    "  public method Len(): int "
    "    var k := 0; "
    "    case this of "
    "      Named(n) => do var g := lambda() => n.Length; k := g(); end, "
    "      Circle(r) => k := r "
    "    end case; "
    "    return k; "
    "  end Len; "
    "  public method Twice(): int "
    "    var k := 0; "
    "    case this of "
    "      Named(n) => do var g := lambda() => n.Length; k := g() + g() - 5; end, "
    "      Circle(r) => k := r "
    "    end case; "
    "    return k; "
    "  end Twice; "
    "  public method TwoLambdas(): int "
    "    var k := 0; "
    "    case this of "
    "      Named(n) => do "
    "        var g := lambda() => n.Length; "
    "        var h := lambda() => n.Length + 1; "
    "        k := g() + h() - 6; "
    "      end, "
    "      Circle(r) => k := r "
    "    end case; "
    "    return k; "
    "  end TwoLambdas; "
    "  public method Mixed(fs: Array<() -> int>): int "
    "    var k := 0; "
    "    case this of "
    "      Named(n) => do "
    "        var g := lambda() => n.Length; "
    "        k := g(); "
    "        fs.Add(lambda() => n.Length - 5); "
    "      end, "
    "      Circle(r) => k := r "
    "    end case; "
    "    return k; "
    "  end Mixed; "
    "end Shape; "
    "public record RW(sh: Shape, k: int); ";

std::string withMain(const std::string& statics, const std::string& call) {
    return std::string(kShape) +
           "public class Program " + statics +
           "  public static method Main() "
           "    var fs := new Array<() -> int>(); "
           "    var i := 0; "
           "    var total := 0; "
           "    while i < 200 do "
           "      var s := \"p\" + (i + 1000).ToString(); " + call +
           "      i := i + 1; "
           "    end; "
           "    for var f in fs do total := total + f(); end; "
           "    Console.WriteLine(total); "
           "  end Main; "
           "end Program;";
}

} // namespace

// Row 1 — THE ISSUE'S REPRO 1: over `this`, the method called on a local.
// `this` is a borrow (§9.4). 200 × 5.
BEZEL_TEST(case_payload_capture_nonescaping_9720,
           case_this_payload_captured_by_local_lambda_balanced_spec_27_5) {
    auto r = runAotChecked(withMain(
        "", "      var sh := Shape.Named(s); total := total + sh.Len(); "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// Row 2 — THE ISSUE'S REPRO 2: over a `string` parameter (`case t of var u`).
BEZEL_TEST(case_payload_capture_nonescaping_9720,
           case_string_param_binding_captured_by_local_lambda_balanced_spec_27_5) {
    auto r = runAotChecked(withMain(
        "  public static method L(t: string): int "
        "    var k := 0; "
        "    case t of var u => do var g := lambda() => u.Length; k := g(); end "
        "    end case; "
        "    return k; "
        "  end L; ",
        "      total := total + L(s); "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// Row 3 — over a FIELD read (`case rw.sh of`, `rw` a record local).
BEZEL_TEST(case_payload_capture_nonescaping_9720,
           case_field_payload_captured_by_local_lambda_balanced_spec_27_5) {
    auto r = runAotChecked(withMain(
        "  public static method L(t: string): int "
        "    var rw := new RW(Shape.Named(t), 1); "
        "    var k := 0; "
        "    case rw.sh of "
        "      Named(n) => do var g := lambda() => n.Length; k := g(); end, "
        "      Circle(r) => k := r "
        "    end case; "
        "    return k; "
        "  end L; ",
        "      total := total + L(s); "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// Row 4 — over an INDEXER read (`case arr[0] of`).
BEZEL_TEST(case_payload_capture_nonescaping_9720,
           case_indexer_payload_captured_by_local_lambda_balanced_spec_27_5) {
    auto r = runAotChecked(withMain(
        "  public static method L(t: string): int "
        "    var arr := new Array<Shape>(); "
        "    arr.Add(Shape.Named(t)); "
        "    var k := 0; "
        "    case arr[0] of "
        "      Named(n) => do var g := lambda() => n.Length; k := g(); end, "
        "      Circle(r) => k := r "
        "    end case; "
        "    return k; "
        "  end L; ",
        "      total := total + L(s); "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// Row 5 — the local lambda CALLED TWICE over `this`: 5 + 5 - 5 per pass.
BEZEL_TEST(case_payload_capture_nonescaping_9720,
           case_this_payload_local_lambda_called_twice_balanced_spec_27_5) {
    auto r = runAotChecked(withMain(
        "", "      var sh := Shape.Named(s); total := total + sh.Twice(); "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// Row 6 — TWO non-escaping lambdas over the same binding (the second capture
// takes the `alreadyBoxed` retain): 5 + 6 - 6 per pass.
BEZEL_TEST(case_payload_capture_nonescaping_9720,
           case_this_payload_two_local_lambdas_balanced_spec_27_5) {
    auto r = runAotChecked(withMain(
        "", "      var sh := Shape.Named(s); total := total + sh.TwoLambdas(); "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// CONTROL (green on the base) — a HELD-BACK choice local in the callee: the
// escape walk withholds `sh`'s release and the first capture inherits it, so
// the capture must not take a reference of its own: a retain here leaks one
// string per pass, a second release aborts.
BEZEL_TEST(case_payload_capture_nonescaping_9720,
           control_case_local_payload_local_lambda_keeps_deferred_release_spec_28_9) {
    auto r = runAotChecked(withMain(
        "  public static method L(t: string): int "
        "    var sh := Shape.Named(t + \"\"); "
        "    var k := 0; "
        "    case sh of "
        "      Named(n) => do var g := lambda() => n.Length; k := g(); end, "
        "      Circle(r) => k := r "
        "    end case; "
        "    return k; "
        "  end L; ",
        "      total := total + L(s); "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// CONTROL (green on the base) — a non-escaping AND an escaping lambda over
// `this` in one arm: the escaping capture keeps the binding out of the
// deferred route, and #9706's retain balances both envs. 200 × 5 + 200 × 0.
BEZEL_TEST(case_payload_capture_nonescaping_9720,
           control_case_this_payload_local_and_stored_lambda_spec_27_5) {
    auto r = runAotChecked(withMain(
        "", "      var sh := Shape.Named(s); total := total + sh.Mixed(fs); "));
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}
