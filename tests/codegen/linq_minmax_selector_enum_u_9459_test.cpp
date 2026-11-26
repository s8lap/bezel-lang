// Regression tests for issue #9459 — the SELECTOR `Min`/`Max` whose result type
// `U` is an ENUM that declares its own `CompareTo`.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §5 (v0.360) declares the selector form as
//         public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//         public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//     ⇒ `U` is the SELECTOR's RETURN TYPE — here the ENUM itself — and the
//     ORDER is that type's own `IComparable<U>.CompareTo`.
//   * stdlib §2.8 (v0.360) declares `IComparable<T>` and fixes what the ORDER
//     means: "`a.CompareTo(b)` returns a negative number if `a < b`, zero if
//     equal, a positive number if `a > b`."
//   * spec §14.2 *Interface conformance* rule 4 (v0.360) admits an ENUM as
//     that `U`: "T is an enum that lists I (or any interface extending I) in
//     its inheritance clause and declares the matching public members" — and
//     spec §10.5 *Ordering* says the same of an enum: "An enum has no
//     intrinsic ordering. […] An enum that wants an order states it: […] or,
//     for interface-constrained generics such as `Sort` and `OrderBy`, by
//     implementing `IComparable<E>` as above."
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 40a47dd0f, with the issue's own
// repro — an enum whose `CompareTo` makes `Hi` the SMALLEST).
//
//   * The ORDER was the enum's ORDINAL: the program printed `True` / `False`
//     where the `CompareTo` order answers `False` / `True`.
//   * The enum's own `CompareTo` was NEVER called.
//
// The defect site was `src/codegen/LlvmBackend_Calls.cpp`'s
// `Emitter::tryLowerCollectionInstanceCall`, the SELECTOR `Min`/`Max` arm: the
// POINTER-`U` arm that dispatches `CompareTo` admits only a `Class` /
// `Interface` `U` (an enum reaches neither — `selfComparableIfaceCompareTo`
// requires an `Interface` declaration, spec §14.2 rule 3), the RECORD fold
// (fix #9367) requires a `Record` declaration, and the NUMERIC arm keys its
// accumulator off `uRef->primitive` — a `Kind::Primitive` test an enum never
// satisfies. An enum `U` therefore reached the NUMERIC arm and was compared
// as an `int`: the ORDINAL. The `Array<T>.Sort()` / `Sorted()` family already
// had the enum arm (fix #8652, `buildEnumCompareToThunk`); the SELECTOR arm
// had none.
//
// ⇒ EVERY ROW HERE IS POSITIVE AND RED ON THE BASE: the program must COMPILE,
// RUN and PRINT the expected values. A refusal, a wrong order and a crash are
// all observed as a FAILURE of the row.
//
// ⚠ THE LAST ROW IS NO LONGER A CONTROL (fix #9471, spec §14.2 *Interface
// conformance* rule 4 / §10.5, v0.360): the enum that declares NO
// `CompareTo` does not satisfy stdlib §5's `U: IComparable<U>`, so the call
// is REFUSED at the call instead of answering by the ORDINAL. That row is now
// a REJECT row (RED on the base), and the suite's named boundary control is
// the leak-looped admitting twin in
// `tests/sema/minmax_enum_icomparable_9471_test.cpp`.
//
// New tests use the `runAot` oracle only (the in-process JIT harness is
// deprecated); the memory-safety leg uses the checked oracle
// (`runAotChecked`), so the generated code is compiled with AddressSanitizer
// and LeakSanitizer counts the loop's allocations.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own enum, VERBATIM from #9459's repro: an enum whose `CompareTo`
// makes `Hi` the SMALLEST (`Hi.CompareTo(x)` is -1 for every `x` <> `Hi`), so
// by that member the MINIMUM is `Hi` and the MAXIMUM is `Lo` — the opposite of
// the ORDINAL order (`Lo` < `Mid` < `Hi` by declaration).
const char* kLvl =
    "module M;\n"
    "public enum Lvl: IComparable<Lvl>\n"
    "  Lo, Mid, Hi;\n"
    "  public method CompareTo(other: Lvl): int =>\n"
    "    (if this = other then 0 else (if this = Lvl.Hi then -1 else 1));\n"
    "end Lvl;\n";

// The issue's own element sequence: Mid (ordinal 1), Hi (ordinal 2), Lo
// (ordinal 0).
const char* kFill =
    "    var lv := new Array<Lvl>();\n"
    "    lv.Add(Lvl.Mid); lv.Add(Lvl.Hi); lv.Add(Lvl.Lo);\n";

// The order the enum's own `CompareTo` defines: the MAXIMUM is `Lo` (so
// `Max(...) = Lvl.Hi` is False) and the MINIMUM is `Hi` (so
// `Min(...) = Lvl.Hi` is True).
const char* kByCompareTo = "False\nTrue\n";
// (The ORDINAL order — the MAXIMUM is `Hi` and the MINIMUM is `Lo` — was the
// pre-#9471 answer for an enum with no `CompareTo`; fix #9471 REFUSES that
// shape, so the constant that named it is gone with the row that used it.)

// The program's stdout, verbatim. "<did-not-run>" when the program was
// rejected, crashed or timed out.
std::string out(const std::string& program) {
    auto r = runAot(program);
    if (!r.ran) return std::string("<did-not-run>");
    return r.stdoutText;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    return text;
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void expectClean(const JitResult& r, int exitCode, const std::string& text) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, text);
    assertNoLeak(r);
}

}  // namespace

// ── Row 1: the `Max` half of the issue's own repro ─────────────────────────
// stdlib §5 / §2.8 / spec §14.2 rule 4 / §10.5: the `Max` over an enum `U`
// is the element the enum's own `CompareTo` ranks HIGHEST — here `Lo`, not
// `Hi`.
//
// MEASURED on the base: the program printed `True` (the ORDINAL's maximum is
// `Hi`).
BEZEL_TEST(linq_minmax_selector_enum_u_9459,
           max_over_an_enum_u_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kLvl) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kFill +
                    "    Console.WriteLine(lv.Max(lambda(x) => x) = Lvl.Hi);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "False\n");
}

// ── Row 2: the `Min` half of the issue's own repro ─────────────────────────
// The sibling of row 1: the `Min` over an enum `U` is the element the enum's
// own `CompareTo` ranks LOWEST — here `Hi`, not `Lo`.
//
// MEASURED on the base: the program printed `False` (the ORDINAL's minimum is
// `Lo`).
BEZEL_TEST(linq_minmax_selector_enum_u_9459,
           min_over_an_enum_u_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kLvl) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kFill +
                    "    Console.WriteLine(lv.Min(lambda(x) => x) = Lvl.Hi);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\n");
}

// ── Row 3: the MEMORY-SAFETY / LEAK leg, under the checked oracle ──────────
// The issue's own repro, looped 200× so the dispatch's ABI (an enum's
// `CompareTo` takes the enum VALUE as `this` — CG30 / §10.3 — and its one
// operand BY VALUE) is exercised hundreds of times and a leak or a
// use-after-free in it is not a one-shot accident the sanitizer can miss
// (CLAUDE.md, *Test and oracle rules*: "one-shot leak repros (loop 50–500×)").
//
// The row pins the ORDER as well as the memory: the base's ordinal order
// fails the stdout assertion, so the row is RED on the base.
//
// MEASURED on the base: the program printed the ORDINAL's answers
// (`True` / `False`).
BEZEL_TEST(linq_minmax_selector_enum_u_9459,
           enum_u_minmax_over_200_iterations_leaks_nothing) {
    auto r = runAotChecked(std::string(kLvl) +
                           "public class Program\n"
                           "  public static method Main()\n" +
                           kFill +
                           "    var maxIsHi := false;\n"
                           "    var minIsHi := false;\n"
                           "    for var i in 0..<200 do\n"
                           "      maxIsHi := lv.Max(lambda(x) => x) = Lvl.Hi;\n"
                           "      minIsHi := lv.Min(lambda(x) => x) = Lvl.Hi;\n"
                           "    end for;\n"
                           "    Console.WriteLine(maxIsHi);\n"
                           "    Console.WriteLine(minIsHi);\n"
                           "  end Main;\n"
                           "end Program;\n");
    expectClean(r, 0, std::string(kByCompareTo));
}

// ── Row 4: the GENERIC-BODY twin ───────────────────────────────────────────
// Inside a generic body the selector's result type `U` is a type PARAMETER,
// and spec §3.6 rule 2 (v0.360) evaluates the body's use of it "at each
// instantiation, after substituting the type arguments" (spec §14.1) — so at
// the `Lvl` instantiation the order is the ENUM's own `CompareTo` there too.
// The `U` is read through the SAME generic substitution the `Sum` arm and the
// no-selector element type use (fix #8689), which is what makes the arm see
// the enum at all.
//
// MEASURED on the base: the program printed `True` (the ORDINAL's maximum is
// `Hi`).
BEZEL_TEST(linq_minmax_selector_enum_u_9459,
           max_over_an_enum_u_inside_a_generic_body) {
    auto r = runAot(std::string(kLvl) +
                    "public class Program\n"
                    "  static method H<T,U>(a: Array<T>, f: (T) -> U): U\n"
                    "    where U: IComparable<U> => a.Max(f);\n"
                    "  public static method Main()\n" +
                    kFill +
                    "    Console.WriteLine(H(lv, lambda(x) => x) = Lvl.Hi);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "False\n");
}

// ── Row 5: the CONTROL — FLIPPED by fix #9471 (RED on the base) ─────────────
// The SAME shape — a SELECTOR `Min`/`Max` whose result type `U` is an ENUM —
// but the enum declares NO `CompareTo` at all, and lists NO interface: since
// #9398 an enum that lists `IComparable<Lvl>` without declaring `CompareTo` is
// rejected (§10.5 / §14.2 rule 4, v0.360), so the control cannot list it.
//
// ⚠ BEHAVIOUR FLIP (fix #9471, spec §14.2 *Interface conformance* rule 4 /
// §10.5 *Ordering*, v0.360). This row USED to pin the OLD ADMISSION: the
// program compiled and ran, and printed `True` / `False` — the ORDINAL order.
// It now pins the REFUSAL: stdlib §5's selector form declares
//     public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
// and spec §14.2 rule 4 admits an enum only when it "lists I (or any
// interface extending I) in its inheritance clause and declares the matching
// public members", so an enum that states no order does NOT satisfy the
// bound, and spec §10.5 says why: "An enum has no intrinsic ordering. […] An
// enum that wants an order states it".
//
// MEASURED on the base (r30-c1 @ aba40331b): the program compiled and ran
// (exit 0) and printed `True` / `False`. On the tip it is REJECTED, with the
// diagnostic on the CALL's line (the `Max` call is on line 8 and the `Min`
// call on line 9).
//
// The row is now RED on the base (it asserts a refusal the base does not
// make), so it is no longer this suite's green boundary control — the
// admitting twin (an enum that DOES declare `CompareTo`) is in the lane's
// `corpus-candidates/` directory, and the leak-looped twin is the named
// boundary control of `tests/sema/minmax_enum_icomparable_9471_test.cpp`.
BEZEL_TEST(linq_minmax_selector_enum_u_9459,
           enum_u_without_a_compare_to_is_rejected_spec_14_2) {
    const char* kNoCompareTo =
        "module M;\n"
        "public enum Lvl\n"
        "  Lo, Mid, Hi;\n"
        "end Lvl;\n";
    auto r = runAot(std::string(kNoCompareTo) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kFill +
                    "    Console.WriteLine(lv.Max(lambda(x) => x) = Lvl.Hi);\n"
                    "    Console.WriteLine(lv.Min(lambda(x) => x) = Lvl.Hi);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "Max(selector) requires the selector's result type to satisfy "
        "`U: IComparable<U>` (stdlib §5 / spec §14.2 / #9471)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "Min(selector) requires the selector's result type to satisfy "
        "`U: IComparable<U>` (stdlib §5 / spec §14.2 / #9471)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`Lvl` does not conform to `IComparable<Lvl>`"));
}
