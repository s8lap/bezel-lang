// Regression tests for issue #10474 — in an `extension int` block, the method
// group `this.Twice` was over-rejected as an illegal capture.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ dd0381abb).
//
// The literal repro:
//
//     extension int
//       public method Twice(): int => this * 2;
//       public method Make(): owned H
//         return new H(this.Twice);      // <- rejected
//       end Make;
//     end;
//
// with `H`'s primary constructor `public constructor(scoped f: () -> int)`.
//
// was rejected with:
//
//     a capture-bearing closure is not admitted here: the call's bounding
//     object does not resolve to a `using var`/`await using var` local or to
//     `this` (§28.14 — a plain expression, a borrow-field hop, an indexer, a
//     getter, or a non-initializer receiver admits only capture-free
//     callbacks); ...
//
// THE ROOT CAUSE. The §28.14 admission reduced a captured `this`/`base` to
// "capture-bearing" WITHOUT looking at the RECEIVER's kind: every `this`
// capture set the flag, so the admission demanded a bounding object for a
// capture that carries no borrow at all.
//
// THE SPEC.
//
//   §27.6 (v0.361): "Method references work for static methods, instance
//   methods (the instance is captured at formation — by reference for class-
//   or interface-typed receivers, by copy for value-shaped receivers — a
//   record, an enum, a copyable choice, a non-owning inline array, a
//   primitive, the unit value, and the two identity-free reference values,
//   `string` and a function value — ...)".
//
//   §9.4 (v0.340): "The capture contributes to the closure's source set
//   exactly what a captured local of the receiver's type contributes (§28.3's
//   closure bullet, provenance clause 1): nothing where the type holds no
//   borrows (§3.6), so such a closure is capture-free and goes wherever a
//   capture-free function value goes — returned, stored, passed to a
//   set-erasing position — ...".
//
//   §28.14 (v0.359): a `scoped` position "admits no capture-bearing
//   arguments (capture-free callbacks are always admitted)".
//
// An `int` receiver is a PRIMITIVE — a value-shaped receiver, captured BY
// COPY — and it holds no borrows, so the capture is capture-free and the
// program is valid.
//
// THE FIX. `MethodOwnership::receiverCaptureContributesSource` (the ownership
// pass) reads the receiver's own type through the compiler's closed, positive
// "a value type that holds no borrow" test (`captureTypeHoldsNoBorrow`,
// §28.3 provenance clause 1, §3.6, §9.7, §35.4) and answers "this capture
// contributes nothing" only for a receiver that is positively borrow-free.
// Everything else — a class or an interface receiver, a value receiver that
// holds borrows, and a GENERIC receiver (never positively no-borrow: §3.6
// rule 2 reads the property at each instantiation, and the body is not
// re-checked at one) — still counts, and still needs a bound.
//
// ORACLE. `runAotChecked` — the checked AOT oracle, the one the neighbouring
// leak rows use (#9442): it is the AOT path under the ASan/LSan net, and it
// reports the program's own output and exit code, so a silent zero-fill
// cannot pass. Every row LOOPS (200 iterations inside the program), so a
// per-formation leak cannot hide under the sanitizer's noise, and each row
// asserts the program's own output.
//
// FAIL-WITHOUT / PASS-WITH. Row 1 is RED on the base: the program is REJECTED
// at compile time, so it never runs. Rows 2 and 3 are the boundary controls —
// the shapes the rejection still protects — and are GREEN on the base (they
// are rejected there too); each is RED under the plausible wrong fix the
// commit body names (a fix that treats EVERY `this` capture as capture-free).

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

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The §28.14 admission's own wording for a capture-bearing argument at a
// `scoped` position whose bounding object resolves to none.
const char* kCaptureBearingNotAdmitted =
    "a capture-bearing closure is not admitted here";

// The shape under test: a holder whose primary constructor takes a `scoped`
// callback, and the receiver's method group passed to it.
const char* const kPrelude =
    "module M; import System;\n"
    "public class H\n"
    "  private scoped cb: () -> int;\n"
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor;\n"
    "  public method Run(): int => cb();\n"
    "end H;\n";

}  // namespace

// ---- ROW 1: the issue's literal repro -------------------------------------
//
// An `extension int` block whose method passes the method group `this.Twice`
// to a `scoped` parameter. The receiver is an `int` — a PRIMITIVE, a
// value-shaped receiver, captured BY COPY (§27.6) — and it holds no borrows,
// so the capture is capture-free (§9.4) and §28.14 admits it.
//
// RED on the base (r30-c1 @ dd0381abb): the program is REJECTED at compile
// time ("a capture-bearing closure is not admitted here: ..."), so it never
// runs. GREEN with the fix.
//
// The expected total: each iteration's `h.Run()` calls the captured
// `this.Twice` over the receiver `3` — 3 * 2 = 6 — so the sum over 200
// iterations is 1200.
BEZEL_TEST(ext_int_method_group_scoped_capture_10474,
           extension_int_this_method_group_is_capture_free_spec_27_6_9_4) {
    const std::string source =
        std::string(kPrelude) +
        "extension int\n"
        "  public method Twice(): int => this * 2;\n"
        "  public method Make(): owned H\n"
        "    return new H(this.Twice);\n"
        "  end Make;\n"
        "end;\n"
        "public static class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0..<200 do\n"
        "      var r := (3);\n"
        "      using var h := r.Make();\n"
        "      total := total + h.Run();\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "1200\n");
}

// ---- CONTROL 1: the CLASS receiver still needs a bound ----------------------
//
// GREEN on the base, GREEN with the fix: §27.6 captures a class- or
// interface-typed receiver BY REFERENCE, so the capture is a borrow of the
// caller's object and the §28.14 admission still demands a bounding object.
// The row pins that the fix did not widen the admission to a reference-typed
// receiver.
//
// It is RED under the plausible wrong fix the commit body names — one that
// treats EVERY `this` capture as capture-free.
BEZEL_TEST(ext_int_method_group_scoped_capture_10474,
           control_class_receiver_still_needs_a_bound_spec_27_6_28_14) {
    const std::string source =
        std::string(kPrelude) +
        "public class C\n"
        "  public v: int;\n"
        "  public constructor(x: int) v := x; end constructor;\n"
        "  public method Get(): int => v;\n"
        "end C;\n"
        "extension C\n"
        "  public method Make(): owned H\n"
        "    return new H(this.Get);\n"
        "  end Make;\n"
        "end;\n"
        "public static class Program\n"
        "  public static method Main(): int\n"
        "    var r := new C(7);\n"
        "    using var h := r.Make();\n"
        "    Console.WriteLine(h.Run());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, kCaptureBearingNotAdmitted));
}

// ---- CONTROL 2: a value receiver that HOLDS a borrow still needs a bound ---
//
// GREEN on the base, GREEN with the fix: a record whose component is a class
// reference holds a borrow (§9.7: "Reference-typed fields in records are
// always borrows"), so the by-copy capture of the receiver carries that
// borrow's source (§9.4) and the closure is capture-BEARING — the §28.14
// admission still demands a bounding object.
//
// It is RED under the plausible wrong fix the commit body names — one that
// treats EVERY `this` capture as capture-free.
BEZEL_TEST(ext_int_method_group_scoped_capture_10474,
           control_borrow_bearing_value_receiver_still_needs_a_bound_spec_9_7) {
    const std::string source =
        std::string(kPrelude) +
        "public class C\n"
        "  public v: int;\n"
        "  public constructor(x: int) v := x; end constructor;\n"
        "  public method Get(): int => v;\n"
        "end C;\n"
        "public record RC(c: C)\n"
        "  public method Get(): int => c.v;\n"
        "end RC;\n"
        "extension RC\n"
        "  public method Make(): owned H\n"
        "    return new H(this.Get);\n"
        "  end Make;\n"
        "end;\n"
        "public static class Program\n"
        "  public static method Main(): int\n"
        "    var r := new RC(new C(7));\n"
        "    using var h := r.Make();\n"
        "    Console.WriteLine(h.Run());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, kCaptureBearingNotAdmitted));
}
