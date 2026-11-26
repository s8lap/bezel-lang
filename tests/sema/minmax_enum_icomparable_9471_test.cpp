// Spec-derived regression tests for issue #9471 — the SELECTOR and
// no-selector `Min`/`Max` do not enforce `U: IComparable<U>` (stdlib §5 / §5.1)
// for an ENUM that does not conform (spec §14.2 *Interface conformance* rule 4
// / §10.5 *Ordering*, v0.360).
//
// THE RULE. stdlib §5 (v0.360) declares the selector form as
//     public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//     public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
// and stdlib §5.1 (v0.360) the no-selector form as
//     public extension IEnumerable<T> where T: IComparable<T>
//       public method Min(): T;  public method Max(): T;
// spec §14.2 *Conditions* (v0.360) reads the bound "at the use, after
// substitution": "Such a call is not a call at a non-satisfying instantiation".
//
// WHICH ENUMS SATISFY THE BOUND. spec §14.2 *Interface conformance* rule 4
// (v0.360) is the ENUM's own rule: "**T is an enum** that lists I (or any
// interface extending I) in its inheritance clause and declares the matching
// public members (§10.5)". So an enum satisfies `IComparable<Self>` only by
// LISTING `IComparable<Self>` — and, since #9398 (spec §10.5 / §11.2), an
// enum that lists an interface must declare the matching public member, so the
// only two legal enum shapes are: one that lists `IComparable<Self>` and
// declares `CompareTo`, and one that lists NO interface at all.
//
// The second shape states NO ORDER, and spec §10.5 *Ordering* (v0.360) says
// so outright: "An enum has no intrinsic ordering. […] An enum that wants an
// order states it". So over that shape the bound is NOT satisfied and the
// call must be REFUSED at the call.
//
// WHAT WAS BROKEN. The call was ADMITTED and answered by the enum's ORDINAL —
// a silently chosen order the program never stated.
//
//   MEASURED on the base (r30-c1 @ aba40331b), the issue's repro verbatim:
//     (no diagnostic — the program compiled and ran, exit 0)
//     and it printed
//         True
//         False
//     (the ORDINAL order: `C` is the maximum, `A` the minimum).
//
// The `Math.Min`/`Math.Max`/`Math.Clamp<T>` sibling of the same bound was
// ALREADY refused in SEMA on the base (the `isSubtype` arm of the stdlib §2.2
// gate), so the shapes that reach this fix are the two LINQ forms.
//
// The rows below are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own enum, VERBATIM from #9471's repro: an enum that lists NO
// interface — so it states no order (spec §10.5) and does not satisfy
// `IComparable<Self>` (spec §14.2 rule 4).
const char* kPlain =
    "module M;\n"
    "public enum Plain\n"
    "  A, B, C;\n"
    "end Plain;\n";

// The ADMITTING TWIN's enum: the SAME shape with the order stated — it lists
// `IComparable<Self>` and declares the matching public member. Its `CompareTo`
// makes `Hi` the SMALLEST (`Hi.CompareTo(x)` is -1 for every `x` <> `Hi`), so
// by that member the MINIMUM is `Hi` and the MAXIMUM is `Lo` — the opposite
// of the ORDINAL order (`Lo` < `Mid` < `Hi` by declaration).
const char* kLvl =
    "module M;\n"
    "public enum Lvl: IComparable<Lvl>\n"
    "  Lo, Mid, Hi;\n"
    "  public method CompareTo(other: Lvl): int =>\n"
    "    (if this = other then 0 else (if this = Lvl.Hi then -1 else 1));\n"
    "end Lvl;\n";

// The issue's own element sequence, VERBATIM: B (ordinal 1), C (ordinal 2),
// A (ordinal 0) — so the ORDINAL's maximum is `C` and its minimum is `A`.
const char* kPlainFill =
    "    var lv := new Array<Plain>(); lv.Add(Plain.B); lv.Add(Plain.C); "
    "lv.Add(Plain.A);\n";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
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
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The driver's captured stderr is ONE blob (every `<path>:<line>:<col>: `
// line of a rejected compile lands in a single `Diagnostic`), so the LINE a
// diagnostic was reported at is read out of that text. This asks the precise
// question: is there a diagnostic ON LINE `line` whose text contains
// `needle`? — the call's line, and the specific diagnostic.
bool reportsAtLine(const JitResult& r, int line, const char* needle) {
    const std::string prefix = ":" + std::to_string(line) + ":";
    const std::string want(needle);
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t pos = 0;
        while ((pos = d.message.find(prefix, pos)) != std::string::npos) {
            const std::size_t end = d.message.find('\n', pos);
            const std::string text =
                d.message.substr(pos, end == std::string::npos
                                          ? std::string::npos
                                          : end - pos);
            if (text.find(want) != std::string::npos) return true;
            pos += prefix.size();
        }
    }
    return false;
}

}  // namespace

// ── Row 1: THE ISSUE'S REPRO, VERBATIM ─────────────────────────────────────
// The program the issue filed, unchanged. Two SELECTOR `Min`/`Max` calls over
// an `Array<Plain>`, where `Plain` lists no interface.
//
// RED WITHOUT THE FIX: on the base compiler the program compiled and ran
// (exit 0, no diagnostic) and printed `True` / `False` — the ORDINAL order —
// so `r.ran` was true and this row failed.
//
// The row pins the diagnostic AT THE CALL'S LINE: the `Max` call is on line 8
// and the `Min` call on line 9, and each carries its OWN diagnostic.
BEZEL_TEST(sema_minmax_enum_icomparable_9471,
           the_issues_own_repro_is_rejected_spec_14_2) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kPlainFill +
                    "    Console.WriteLine(lv.Max(lambda(x) => x) = Plain.C);\n"
                    "    Console.WriteLine(lv.Min(lambda(x) => x) = Plain.C);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "Max(selector) requires the selector's result type to satisfy "
        "`U: IComparable<U>`"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "`Plain` does not conform to `IComparable<Plain>`"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 9,
        "Min(selector) requires the selector's result type to satisfy "
        "`U: IComparable<U>`"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 9, "`Plain` does not conform to `IComparable<Plain>`"));
}

// ── Row 2: the SELECTOR `Max`, on its own ──────────────────────────────────
// One call per program, so the diagnostic's LINE cannot be confused with a
// neighbour's.
//
// RED WITHOUT THE FIX: the program compiled and ran on the base.
BEZEL_TEST(sema_minmax_enum_icomparable_9471,
           selector_max_over_a_plain_enum_is_rejected_spec_14_2) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kPlainFill +
                    "    Console.WriteLine(lv.Max(lambda(x) => x) = Plain.C);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "Max(selector) requires the selector's result type to satisfy "
        "`U: IComparable<U>` (stdlib §5 / spec §14.2 / #9471)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "`Plain` does not conform to `IComparable<Plain>`"));
}

// ── Row 3: the SELECTOR `Min`, on its own ───────────────────────────────────
// RED WITHOUT THE FIX: the program compiled and ran on the base.
BEZEL_TEST(sema_minmax_enum_icomparable_9471,
           selector_min_over_a_plain_enum_is_rejected_spec_14_2) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kPlainFill +
                    "    Console.WriteLine(lv.Min(lambda(x) => x) = Plain.C);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "Min(selector) requires the selector's result type to satisfy "
        "`U: IComparable<U>` (stdlib §5 / spec §14.2 / #9471)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "`Plain` does not conform to `IComparable<Plain>`"));
}

// ── Row 4: the NO-SELECTOR `Min()` ──────────────────────────────────────────
// stdlib §5.1's no-selector form, `where T: IComparable<T>` over the ELEMENT
// type. MEASURED on the base: the call was ADMITTED and answered by the
// ORDINAL (the minimum was `A`, ordinal 0).
//
// RED WITHOUT THE FIX: the program compiled and ran on the base.
BEZEL_TEST(sema_minmax_enum_icomparable_9471,
           no_selector_min_over_a_plain_enum_is_rejected_spec_5_1) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kPlainFill +
                    "    Console.WriteLine(int(lv.Min()));\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "Min() without a selector requires the element type to implement "
        "IComparable<T> (stdlib §5.1 / §14.2 / #1198 / #9471)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "Plain does not implement IComparable<T>"));
}

// ── Row 5: the NO-SELECTOR `Max()` ──────────────────────────────────────────
// RED WITHOUT THE FIX: the program compiled and ran on the base.
BEZEL_TEST(sema_minmax_enum_icomparable_9471,
           no_selector_max_over_a_plain_enum_is_rejected_spec_5_1) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kPlainFill +
                    "    Console.WriteLine(int(lv.Max()));\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "Max() without a selector requires the element type to implement "
        "IComparable<T> (stdlib §5.1 / §14.2 / #1198 / #9471)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "Plain does not implement IComparable<T>"));
}

// ── Row 6: the LAZY receiver's SELECTOR form ───────────────────────────────
// stdlib §5's `Where(...)` returns a lazy `IEnumerable<T>`, and the terminal
// `Max(selector)` runs on THAT receiver — a different receiver family from
// the concrete `Array<T>` of the rows above, so the two must not disagree.
//
// RED WITHOUT THE FIX: the program compiled and ran on the base.
BEZEL_TEST(sema_minmax_enum_icomparable_9471,
           lazy_receiver_selector_over_a_plain_enum_is_rejected_spec_14_2) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n" +
                    kPlainFill +
                    "    Console.WriteLine(lv.Where(lambda(x) => true)"
                    ".Max(lambda(x) => x) = Plain.C);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "Max(selector) requires the selector's result type to satisfy "
        "`U: IComparable<U>` (stdlib §5 / spec §14.2 / #9471)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "`Plain` does not conform to `IComparable<Plain>`"));
}

// ── Row 7: the ADMITTING TWIN + the MEMORY-SAFETY leg (the named control) ───
// The SAME shape with the order STATED: the enum lists `IComparable<Self>`
// and declares the matching public `CompareTo` (spec §14.2 rule 4 / §10.5),
// so the bound IS satisfied and the call is admitted.
//
// The MAXIMUM by that member is `Lo` (ordinal 0) — the opposite of the
// ORDINAL's maximum `Hi` (ordinal 2) — so the row pins the ORDER as well as
// the admission.
//
// This row is the suite's named boundary control (lane contract §7): it is
// GREEN on the base (the conforming enum has always worked), and it goes RED
// under a plausible wrong fix — one that refuses EVERY enum, or one that
// widens the refusal to the conforming twin. It loops 200 times and runs under
// the CHECKED AOT path (AddressSanitizer over the generated module plus
// LeakSanitizer at exit), because the `Array<Lvl>` allocated per iteration is
// 200 heap blocks and a per-iteration leak would hide under the sanitizer's
// noise (CLAUDE.md, *Test and oracle rules*).
//
// The pure admitting twin (one call, no leak loop) is in the lane's
// `corpus-candidates/` directory — the corpus expresses it; this row cannot be
// expressed there because it carries the leak check.
BEZEL_TEST(sema_minmax_enum_icomparable_9471,
           an_enum_that_declares_compare_to_is_still_admitted_spec_10_5) {
    auto r = runAotChecked(std::string(kLvl) +
                           "public class Program\n"
                           "  public static method Main(): int\n"
                           "    var total := 0;\n"
                           "    for var i in 0..<200 do\n"
                           "      using var lv := new Array<Lvl>();\n"
                           "      lv.Add(Lvl.Mid); lv.Add(Lvl.Hi); lv.Add(Lvl.Lo);\n"
                           "      total := total + int(lv.Max(lambda(x) => x));\n"
                           "    end for;\n"
                           "    Console.WriteLine(total);\n"
                           "    return 0;\n"
                           "  end Main;\n"
                           "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations, each answering the MAXIMUM by the enum's own
    // `CompareTo` — `Lo`, ordinal 0 — so the total is 0. The ORDINAL's
    // maximum is `Hi` (ordinal 2), which would answer 400.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
