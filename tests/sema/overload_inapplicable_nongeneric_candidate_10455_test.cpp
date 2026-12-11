// Sema — #10455 / §22.6 step 3 *Applicability over the (substituted)
// signatures*, §14.5 phase 1, §12.9, §5.1 (v0.361).
//
// THE DEFECT. §22.6 (v0.361), *Implicit conversions and tie-breaking*,
// step 3: "Applicability over the (substituted) signatures" — a candidate
// is applicable iff every argument is implicitly convertible to its
// (substituted) parameter. §14.5 phase 1: "a parameter type that is a bare
// type parameter X binds X to the argument's static type", so `Array<T>`
// against `Array<Box>` binds `T := Box` and the generic candidate's
// substituted signature is `(Array<Box>, out Box)`.
//
//     public static method TryFirst(xs: Array<string>, out r: string): bool
//     public static method TryFirst<T>(xs: Array<T>, out r: T): bool
//     ...
//     var xs: Array<Box> := [new Box("ann")];
//     if Seq.TryFirst(xs, out var r) then Console.WriteLine(r.Name); end;
//
// The NON-generic candidate is INAPPLICABLE — §12.9 makes `Array` invariant
// in its element, so `Array<Box>` does not convert to `Array<string>`, and
// §5.1 admits no such conversion — while the generic one is applicable
// (`T := Box`). The call must therefore resolve to the generic candidate.
//
// MEASURED on the base (r30-c1 @ 40fef5b5a): REJECTED — "the argument `xs`
// to call to `TryFirst` has a type that is not implicitly convertible to the
// target type (§5.1)" — naming the NON-generic candidate's `Array<string>`,
// so the overload resolver KEPT a candidate that §22.6 step 3 rules
// inapplicable and reported the failure against it.
//
// WHY the resolver kept it. `resolveOverload`'s `judgeable` predicate admits
// only a primitive or a non-generic named type, so the ARGUMENT's own type
// (`Array<Box>`, a generic instantiation) makes the whole applicability grid
// UNDECIDABLE: every candidate is marked inapplicable without a single cell
// being judged, and the `Undecidable` path then falls back to the
// first-declared candidate.
//
// THE FIX is in `resolveMethodOverload` (src/sema/ExprTypecheck_Calls.cpp):
// on that `Undecidable` path a candidate whose SUBSTITUTED signature no
// argument reaches is marked inapplicable, on the certain evidence the file
// already uses for the explicit-list case, so the resolution continues among
// the candidates that remain.
//
// THE VALUES. Every accepted row asserts the program's EXACT stdout, so a
// candidate that was admitted but not lowered (a degraded slot) fails the
// row, and the accepted rows run the call 200 times so the sanitizer leg has
// a leak signal.
//
// ORACLE. `runAot`. Each row asserts EXACT stdout, the exit code, and no
// leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The `Box` class the repro's argument needs.
const char* kBox =
    "public class Box "
    "  public Name: string; "
    "  public constructor(n: string) Name := n; end constructor; "
    "end Box; ";

// The overload set of the issue's repro: the INAPPLICABLE non-generic
// candidate first, the applicable generic one second.
const char* kOverloads =
    "public static class Seq "
    "  public static method TryFirst(xs: Array<string>, out r: string): bool "
    "    r := \"s\"; "
    "    return true; "
    "  end TryFirst; "
    "  public static method TryFirst<T>(xs: Array<T>, out r: T): bool "
    "    r := xs[0]; "
    "    return true; "
    "  end TryFirst; "
    "end Seq; ";

// The program: the overload set plus a `Main` that calls it `loops` times
// and prints the LAST value the out variable received. `loops` of 1 keeps
// the cheap rows cheap; the leak row uses 200.
std::string program(const std::string& overloads, int loops) {
    return std::string("module M10455; ") + kBox + overloads +
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Box> := [new Box(\"ann\")]; "
           "    var last: string := \"\"; "
           "    for var i in 0..<" + std::to_string(loops) + " do "
           "      if Seq.TryFirst(xs, out var r) then last := r.Name; end; "
           "    end for; "
           "    Console.WriteLine(last); "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// §22.6 step 3: the non-generic candidate's substituted signature is
// `(Array<string>, out string)`, which the `Array<Box>` argument does not
// reach (§12.9 invariance, §5.1), so it is inapplicable; the generic
// candidate's is `(Array<Box>, out Box)` (`T := Box`), which it does.
//
// MEASURED pre-fix (r30-c1): REJECTED — "the argument `xs` to call to
// `TryFirst` has a type that is not implicitly convertible to the target
// type (§5.1)", naming the NON-generic candidate's `Array<string>`.
BEZEL_TEST(overload_inapplicable_nongeneric_candidate_10455,
           inapplicable_nongeneric_candidate_drops_out_spec_22_6) {
    JitResult r = runAot(program(kOverloads, 200));
    didNotCrash(r, 0, "ann\n");
    assertNoLeak(r);
}

// The issue's TWIN: the same shape with a PRIMITIVE element type in the
// non-generic candidate (`Array<int>` / `out int`). §12.9's invariance and
// §5.1's conversion table judge it the same way — the argument's type is
// `Array<Box>`, which reaches neither `Array<string>` nor `Array<int>` —
// so the generic candidate wins here too.
//
// MEASURED pre-fix (r30-c1): REJECTED — the same §5.1 diagnostic, naming the
// non-generic candidate's `Array<int>`.
BEZEL_TEST(overload_inapplicable_nongeneric_candidate_10455,
           primitive_element_twin_selects_the_generic_candidate_spec_22_6) {
    JitResult r = runAot(program(
        "public static class Seq "
        "  public static method TryFirst(xs: Array<int>, out r: int): bool "
        "    r := 7; "
        "    return true; "
        "  end TryFirst; "
        "  public static method TryFirst<T>(xs: Array<T>, out r: T): bool "
        "    r := xs[0]; "
        "    return true; "
        "  end TryFirst; "
        "end Seq; ",
        1));
    didNotCrash(r, 0, "ann\n");
    assertNoLeak(r);
}

// The USER-GENERIC-CLASS twin: the argument's element type is a user class
// with its own type parameter (`Box<int>`), so §12.9's invariance is a USER
// declaration's (§12.9: a class or record is invariant in its type
// arguments) rather than the built-in `Array`'s. The generic candidate's
// `T` binds to `Box<int>` and its substituted signature is
// `(Array<Box<int>>, out Box<int>)`.
//
// MEASURED pre-fix (r30-c1): REJECTED — the same §5.1 diagnostic.
BEZEL_TEST(overload_inapplicable_nongeneric_candidate_10455,
           user_generic_element_twin_selects_the_generic_candidate_spec_12_9) {
    JitResult r = runAot(
        "module M10455; "
        "public class Box<T> "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "end Box; "
        "public static class Seq "
        "  public static method TryFirst(xs: Array<string>, out r: string): bool "
        "    r := \"s\"; "
        "    return true; "
        "  end TryFirst; "
        "  public static method TryFirst<T>(xs: Array<T>, out r: T): bool "
        "    r := xs[0]; "
        "    return true; "
        "  end TryFirst; "
        "end Seq; "
        "public class Program "
        "  public static method Main() "
        "    var xs: Array<Box<int>> := [new Box<int>(\"ann\")]; "
        "    var last: string := \"\"; "
        "    if Seq.TryFirst(xs, out var r) then last := r.Name; end; "
        "    Console.WriteLine(last); "
        "  end Main; "
        "end Program; ");
    didNotCrash(r, 0, "ann\n");
    assertNoLeak(r);
}
