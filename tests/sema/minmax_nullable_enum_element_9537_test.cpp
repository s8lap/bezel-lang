// Spec-derived regression tests for issue #9537 — the no-selector `Min()` /
// `Max()` over an `Array<E?>` (a NULLABLE ENUM element) is ADMITTED by sema
// and reaches CODEGEN, which emits malformed IR and aborts the compiler with
// an LLVM IR verification failure, instead of being refused at the call
// (stdlib §5.1, spec §14.2, v0.360).
//
// THE RULE. stdlib §5.1 (v0.360) declares the no-selector form as
//     public extension IEnumerable<T> where T: IComparable<T>
//       public method Min(): T;              // InvalidOperationException if empty
//       public method Max(): T;              // InvalidOperationException if empty
//       public method MinOrNull(): T?;       // null if empty
//       public method MaxOrNull(): T?;       // null if empty
// and spec §14.2 (v0.360) reads a bound naming a class or an interface as
// admitting "only non-nullable substitutions":
//
//     "A type-bound constraint — naming a class or interface — implies
//      non-null T. A nullable type `MyClass?` or `IFoo?` is distinct from its
//      non-nullable form (§7.1) and a `null` value satisfies no interface
//      contract, so a class or interface bound admits only non-nullable
//      substitutions, as `where T: class` does; inside the generic body, T is
//      non-nullable and `T?` is its nullable companion."
//
// `T` here is the RECEIVER'S ELEMENT type, so `T = E?` cannot satisfy the
// bound — WHATEVER ORDER `E` states: the nullable form of a comparable type is
// not itself comparable, because a `null` value has no place in an order.
// §5.1 spells the nullable RESULT of this family `MinOrNull(): T?` /
// `MaxOrNull(): T?` — the nullable companion of the RESULT, never of the
// element.
//
// The sibling shapes agree, and their verdicts are the measure of this fix:
// a NULLABLE PRIMITIVE element (`Array<int?>`) is REFUSED in sema ("`int?`
// does not implement IComparable<T>"), a NULLABLE `string` element likewise,
// and a NULLABLE CLASS / INTERFACE element is refused by codegen's #2770
// backstop. The NULLABLE ENUM element was in neither — so it fell through to
// the numeric path.
//
// WHAT WAS BROKEN. MEASURED on the base (r30-c1 @ d31be3957), the issue's own
// repro VERBATIM:
//
//     Both operands to ICmp instruction are not of the same type!
//       %22 = icmp sgt { i8, i32 } %19, i32 %21
//     bezelc: codegen error: IR verification failed
//
// A compile must never end in an IR verification failure: the call is refused
// at the call, with the diagnostic the #9471 gate's family already words.
//
// THE GATE. The refusal is the #9471 gate's — `linqNoSelectorEnumNotComparable`
// — read by the lazy, the vtable-backed and the concrete-collection receiver
// arms, so the three receiver families cannot disagree about it.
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

// The issue's own enum, VERBATIM from #9537's repro: an enum that lists NO
// interface — so it states no order (spec §10.5) and does not satisfy
// `IComparable<Self>` (spec §14.2 rule 4).
const char* kPlain =
    "module M;\n"
    "public enum Plain\n"
    "  A, B, C;\n"
    "end Plain;\n";

// The SAME enum with the order STATED — it lists `IComparable<Self>` and
// declares the matching public member (spec §14.2 rule 4 / §10.5), so the
// enum's own order is NOT the reason its nullable element is refused: the
// NULLABLE element is. §10.5's `CompareTo` body makes `C` the largest.
const char* kPlainComparable =
    "module M;\n"
    "public enum Plain: IComparable<Plain>\n"
    "  A, B, C;\n"
    "  public method CompareTo(other: Plain): int =>\n"
    "    (if int(this) < int(other) then -1\n"
    "     elif int(this) > int(other) then 1\n"
    "     else 0);\n"
    "end Plain;\n";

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
// The program the issue filed, unchanged: an `Array<Plain?>` whose element is
// a NULLABLE enum, and the no-selector `Max()` over it.
//
// RED WITHOUT THE FIX: on the base compiler the compile ABORTED with
// "Both operands to ICmp instruction are not of the same type!" and "IR
// verification failed" — so `r.ran` was false but the diagnostic the row
// asserts was NOT there, and the row failed.
//
// The row pins the diagnostic AT THE CALL'S LINE: the `Max` call is on line 8.
BEZEL_TEST(sema_minmax_nullable_enum_element_9537,
           the_issues_own_repro_is_rejected_spec_14_2) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<Plain?>(); lv.Add(Plain.B); "
                    "lv.Add(null);\n"
                    "    var m := lv.Max();\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "Max() without a selector requires the element type to implement "
        "IComparable<T> (stdlib §5.1 / §14.2 / #1198 / #9471 / #9537)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "`Plain?` does not implement IComparable<T>"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "a class or interface bound admits only non-nullable substitutions "
        "(spec §14.2)"));
}

// ── Row 2: the SAME shape with the enum's order STATED ─────────────────────
// The enum now lists `IComparable<Plain>` and declares `CompareTo`, so the
// enum HAS an order — the element is refused for the NULLABLE reason alone,
// and the row says so: `Plain?` is not `IComparable<Plain?>`.
//
// This is the row that distinguishes the two reasons: on a fix that refused
// only the enum-with-no-order shape, this row would be ADMITTED (and crash).
//
// RED WITHOUT THE FIX: the compile ABORTED with the IR verification failure.
BEZEL_TEST(sema_minmax_nullable_enum_element_9537,
           a_comparable_enum_element_is_refused_when_nullable_spec_14_2) {
    auto r = runAot(std::string(kPlainComparable) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<Plain?>(); lv.Add(Plain.B); "
                    "lv.Add(null);\n"
                    "    var m := lv.Max();\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 12,
        "Max() without a selector requires the element type to implement "
        "IComparable<T> (stdlib §5.1 / §14.2 / #1198 / #9471 / #9537)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 12, "`Plain?` does not implement IComparable<T>"));
}

// ── Row 3: the LAZY receiver ───────────────────────────────────────────────
// stdlib §5's `Where(...)` returns a lazy `IEnumerable<T>`, and the terminal
// `Max()` runs on THAT receiver — a different receiver family from the
// concrete `Array<T>` of the rows above, so the two must not disagree.
//
// RED WITHOUT THE FIX: the compile ABORTED with the IR verification failure.
BEZEL_TEST(sema_minmax_nullable_enum_element_9537,
           the_lazy_receiver_refuses_a_nullable_enum_element_spec_14_2) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<Plain?>(); lv.Add(Plain.B); "
                    "lv.Add(null);\n"
                    "    var m := lv.Where(lambda(x) => true).Max();\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "Max() without a selector requires the element type to implement "
        "IComparable<T> (stdlib §5.1 / §14.2 / #1198 / #9471 / #9537)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "`Plain?` does not implement IComparable<T>"));
}

// ── Row 4: the ADMITTING TWIN + the MEMORY-SAFETY leg (the named control) ───
// The SAME nullable element, ordered through a SELECTOR whose result type is
// NOT nullable (`x ?? Ord.A`): stdlib §5's `Max<U>(selector: (T) -> U): U`
// binds `U = Ord`, and `Ord` conforms to `IComparable<Ord>`, so the call is
// admitted and the MAXIMUM is `C` — the enum's own order, by its own
// `CompareTo`.
//
// This row is the suite's named boundary control (lane contract §7): it is
// GREEN on the base (the shape has always worked), and it goes RED under a
// plausible wrong fix — one that widens the refusal to the SELECTOR form, or
// to every nullable enum element in every form. It loops 200 times and runs
// under the CHECKED AOT path (AddressSanitizer over the generated module plus
// LeakSanitizer at exit), because the `Array<Ord?>` allocated per iteration
// is 200 heap blocks and a per-iteration leak would hide under the
// sanitizer's noise (CLAUDE.md, *Test and oracle rules*).
//
// The pure admitting twin (one call, no leak loop) is in the lane's
// `corpus-candidates/` directory — the corpus expresses it; this row cannot be
// expressed there because it carries the leak check.
BEZEL_TEST(sema_minmax_nullable_enum_element_9537,
           a_nullable_enum_element_is_still_ordered_through_a_selector_spec_5_1) {
    auto r = runAotChecked(
        "module M;\n"
        "public enum Ord: IComparable<Ord>\n"
        "  A, B, C;\n"
        "  public method CompareTo(other: Ord): int =>\n"
        "    (if int(this) < int(other) then -1\n"
        "     elif int(this) > int(other) then 1\n"
        "     else 0);\n"
        "end Ord;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var lv := new Array<Ord?>();\n"
        "      lv.Add(Ord.B); lv.Add(null); lv.Add(Ord.C);\n"
        "      total := total + int(lv.Max(lambda(x) => x ?? Ord.A));\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations, each answering the MAXIMUM by the enum's own
    // `CompareTo` — `C`, ordinal 2 — so the total is 400.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("400\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
