// Regression tests for #9612 — a member CALL on a value-shaped LOCAL record
// whose CALLEE forms a LAMBDA over the receiver (`Outer(): () -> int =>
// lambda() => Age`) left the local's scope-end release WITHHELD, so the
// local's own +1 on the receiver's runtime-managed payload was orphaned.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 28d7a8635).
//
// §27.6 (v0.360) captures the receiver of a value-shaped member "by copy",
// and §9.4 (*Value receivers are borrows*) says the same of a closure formed in
// a value-shaped member body: it "captures the fixed receiver value by copy,
// taken at the closure's formation into its heap capture cell". A by-copy
// capture of a value that owns a runtime-managed reference (§28.9: a `string`
// payload) is a NEW HOLDER of that reference: it takes its own +1 at the
// formation and drops it at the cell's death. #9492 gave the receiver-mode
// escape walk (`ValueParamEscapeWalker`, `trackReceiver`) that reading for a
// §27.6 METHOD REFERENCE over the receiver; the walk still scored a LAMBDA
// over the receiver as an ESCAPE, so the #1747 receiver-taint withheld the
// caller's scope-end release of the local and the payload leaked once per
// iteration (7562-7600 B / 398-400 allocations over 200 iterations).
//
// THE FIX. The walk reads a lambda over the receiver as the same disciplined
// capture, with the two conditions #9492's fix-forwards established for the
// reference: (a) INVOKING the closure hands back no alias of the captured
// payload (its result is unit, a scalar or a non-null `string`), and (b) the
// lambda's BODY is itself receiver-non-escaping under the same walk (it is
// walked, at nesting depth one; a nested lambda, an async lambda, a `this`
// handed anywhere, a bare call of a receiver member all stay escapes).
//
// WHAT THIS FIX DOES NOT CLOSE: the issue's headline spelling
// `Outer(): () -> N => lambda() => this` (a lambda whose RESULT is the
// receiver). Invoking that closure hands back a raw copy of the captured
// payload, so admitting it is a heap-use-after-free wherever the invoker
// keeps the result past the receiver (control row 4 below, measured with the
// admission forced on: "heap-use-after-free ... in main"). It stays an
// escape (a leak, never a UAF) until the unowned-alias channel of #9542 is
// closed, so this commit is `narrow #9612`.
//
// ORACLE: `runAotChecked` (AddressSanitizer over the generated module,
// LeakSanitizer at exit), every row LOOPS 200 times and asserts the program's
// own output, so a per-iteration leak cannot hide under the sanitizer's noise
// and a silent zero-fill cannot pass.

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

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("double-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long allocs = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long bytes = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// Memory SAFETY only (the controls): the whole output, and no AddressSanitizer
// report. A leak is NOT checked — `runAotChecked` reports one as `ran ==
// false`, and the controls' base verdict is a leak.
// LeakSanitizer's byte count (0 when it printed no summary); prints it.
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

void expectNoUseOfFreedPayload(const JitResult& r, const std::string& out,
                               unsigned long long maxLeakBytes) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("double-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    // The measured leak is the row's CEILING (#9952): a leak that grows fails.
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// A fresh `string` payload per iteration, so a leaked one is counted once per
// iteration (200 iterations: 7562-7600 B / 398-400 allocations on the base).
constexpr const char* kMk = "\"p\" + (i + 1000).ToString()";

}  // namespace

// ---- ROW 1: the issue's third row — a lambda reading only an int field ------
//
// The issue's table row `Outer(): () => int => lambda() => Age`: the closure
// captures the receiver but reads a scalar, so it hands back no alias and
// its body mentions the receiver only through a scalar storage read. The
// closure is invoked in the receiver's scope.
//
// RED on the base: "SUMMARY: AddressSanitizer: 7562 byte(s) leaked in 398
// allocation(s)". GREEN with the fix. The total is 200 x 30 = 6000.
BEZEL_TEST(receiver_lambda_capture_release_9612,
           lambda_over_receiver_reading_a_scalar_field_releases_the_local_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Outer(): () -> int => lambda() => Age;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var n := new N(" + std::string(kMk) + ", 30);\n"
        "      var g := n.Outer();\n"
        "      total := total + g();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "6000\n");
}

// ---- ROW 2: the closure OUTLIVES the receiver and reads its string payload -
//
// The lambda reads the receiver's `string` field (`Name`) into a NEW string
// (an interpolation, a string-read position) and returns it; the closure is
// kept past the receiver's scope and invoked there, so the capture cell's own
// +1 is what keeps the payload alive (§28.9) — dropping the local's release
// must not free it early, and withholding it must not leak.
// This is the row that fails under a fix that admits the lambda but forgets
// the capture's own +1.
//
// RED on the base: 7562-7600 B leaked. GREEN with the fix. The string is
// "p1000:30" (8 characters): 200 x 8 = 1600.
BEZEL_TEST(receiver_lambda_capture_release_9612,
           lambda_over_receiver_returning_its_string_field_outlives_the_local_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Outer(): () -> string => lambda() => $\"{Name}:{Age}\";\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> string := lambda() => \"\";\n"
        "      do\n"
        "        var n := new N(" + std::string(kMk) + ", 30);\n"
        "        f := n.Outer();\n"
        "      end;\n"
        "      var s := f();\n"
        "      total := total + s.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1600\n");
}

// ---- ROW 3: a BLOCK-bodied lambda, a scalar result ---------------------------
//
// The lambda's body is a block that reads the payload's length into a local
// and returns a scalar. Pins that the statements of a block body are walked
// (not just an expression body).
//
// RED on the base: leaked. GREEN with the fix. Each iteration adds
// Name.Length (5) + Age (30) = 35: 200 x 35 = 7000.
BEZEL_TEST(receiver_lambda_capture_release_9612,
           block_bodied_lambda_over_receiver_releases_the_local_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Outer(): () -> int => lambda() => do\n"
        "    var k := Name.Length;\n"
        "    return k + Age;\n"
        "  end;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var n := new N(" + std::string(kMk) + ", 30);\n"
        "      var g := n.Outer();\n"
        "      total := total + g();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "7000\n");
}

// ---- CONTROL 4: a lambda whose RESULT is the receiver stays an escape ------
//
// The issue's headline spelling. Invoking the closure hands back a raw copy of
// the CAPTURED receiver, which IS the caller's receiver's payload, so a
// caller that keeps the result past the receiver holds an unowned alias. GREEN
// on the base (the #1747 taint withholds the release: a leak, not a UAF) and
// it must stay green: a fix that admits a lambda without the result-type gate
// makes this "heap-use-after-free ... in main" (MEASURED with the gate forced
// off). Asserts memory SAFETY only — the leak is the base's known residual.
BEZEL_TEST(receiver_lambda_capture_release_9612,
           lambda_returning_the_receiver_kept_past_it_never_dangles_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public class Holder\n"
        "  public _n: N? := null;\n"
        "end Holder;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Outer(): () -> N => lambda() => this;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var h := new Holder();\n"
        "      do\n"
        "        var n := new N(" + std::string(kMk) + ", 30);\n"
        "        var g := n.Outer();\n"
        "        h._n := g();\n"
        "      end;\n"
        "      total := total + h._n!.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- CONTROL 5: a lambda BODY that stores `this` stays an escape -----------
//
// The twin for condition (b): the lambda's result is a scalar (so condition
// (a) admits it) but its BODY stores the captured receiver into a longer-
// lived location (`h._n := this`, the holder arrives as the lambda's
// argument). GREEN on the base (leak only) and it must stay green: a fix that
// admits every scalar-result lambda without walking the body re-arms the
// receiver's release, and `h._n` dangles once the cell and the receiver are
// released ("heap-use-after-free ... in main"). Asserts memory SAFETY only.
BEZEL_TEST(receiver_lambda_capture_release_9612,
           lambda_body_that_stores_the_receiver_never_dangles_spec_27_6_9_4) {
    const std::string source =
        "module M; import System;\n"
        "public class Holder\n"
        "  public _n: N? := null;\n"
        "end Holder;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Outer(): (Holder) -> int => lambda(h: Holder): int => do\n"
        "    h._n := this;\n"
        "    return 0;\n"
        "  end;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var h := new Holder();\n"
        "      do\n"
        "        var n := new N(" + std::string(kMk) + ", 30);\n"
        "        var g := n.Outer();\n"
        "        total := total + g(h);\n"
        "      end;\n"
        "      total := total + h._n!.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}
