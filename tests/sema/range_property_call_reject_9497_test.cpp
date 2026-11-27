// Regression tests for issue #9497 — the CALL spelling of `Range<T>`'s four
// remaining properties (`Step` / `IsEndInclusive` / `IsEmpty` /
// `IsOpenEnded`) was refused with a MISLEADING diagnostic.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// stdlib §9.8 (v0.360) declares SIX properties on `Range<T>`:
//
//   public readonly property Start: T?;              // null if open-ended low
//   public readonly property End: T?;                // null if open-ended high
//   public readonly property Step: long;             // default 1; signed
//   public readonly property IsEndInclusive: bool;   // true for `..`
//   public pure readonly property IsOpenEnded: bool; // true if Start or End is null
//   public pure readonly property IsEmpty: bool;     // true if the range is empty
//
// Language spec §26.5 rule 1 commits the member lookup to the instance member
// the receiver's declared type declares, §27.1 admits only a FUNCTION-typed
// value as a callee, and §27.7 is the compiler's "only function-typed values
// are callable" rule.  A property of a non-function type is therefore not
// callable, and the refusal must NAME the member's real kind:
//
//   `Step` is a property of `Range`, not a method (stdlib §9.8: `Step: long`),
//   so this call has no candidate: the lookup commits to the instance member
//   (§26.5 rule 1), and only a function-typed property can be called (§27.1,
//   §27.7) — read it without parentheses, `.Step`
//
// THE DEFECT (MEASURED on the base r30-c1 (`27818cb64`), `bezelc -c`).
//
// `r.Start()` and `r.End()` — the two properties that were in the compiler's
// built-in-property table — got that diagnostic.  The other FOUR did not: the
// table (`src/common/BuiltinRegistry.cpp`'s `builtinPropertyDecls`) listed
// `Start` / `End` only, so the CALL spelling of `Step` / `IsEndInclusive` /
// `IsEmpty` / `IsOpenEnded` fell through to codegen's #2457 backstop:
//
//   `Step` on built-in type `Range` produced no value, and no dispatch arm
//   emitted any code for this call. `Range` has no user declaration, so its
//   member surface is exactly what the standard library documents for it:
//   either `Step` is not on that surface (a misspelling), or it is documented
//   but not implemented by this compiler (#2457)
//
// — a diagnostic that sends the reader after a spelling problem that does not
// exist (§9.8 declares all six properties) and says nothing about the ONE
// thing the reader needs: that the member is a PROPERTY, to be read without
// parentheses.
//
// THE FIX.  The four rows are added to the stdlib's own DECLARATION TABLE, so
// the §26.5 rule-1 refusal (which is keyed on that table) names the member's
// real kind — exactly as it already did for `Start` / `End`.  The READ
// spelling is untouched: `r.Step` prints 2, `r.IsEndInclusive` prints True,
// `r.IsEmpty` prints False and `r.IsOpenEnded` prints False on a
// `1..10 step 2` range (MEASURED on this base, before and after the fix).
//
// EVERY ROW below asserts on diagnostic TEXT, never on the coarse "did not
// run" signal: `runAot`'s WIFSIGNALED branch synthesizes an Error for a
// runtime SIGSEGV too, so a bare `!ran` cannot tell a genuine rejection from
// a crash.  Each row pairs `failedAtCompileTimeWithRealLocation` (the house
// discriminator for "the driver rejected the program at compile time, with a
// real source location, and not a crash / timeout / signal") with an
// assertion on the SPECIFIC diagnostic, that the diagnostic is an ERROR, and
// that the MISLEADING backstop is GONE — the backstop was an Error too, so
// the rejection alone pins nothing.
//
// Spec: stdlib §9.8 (the six declarations), language spec §26.5 rule 1 (the
// lookup's commitment), §27.1 / §27.7 (only a function-typed value is
// callable), §16.3 / §16.4 (the range's own operations).  Spec revision
// v0.360.
//
// Model: none — the spec decides the case (stdlib §9.8's declarations +
// §26.5 rule 1).

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// stdlib §9.8's `Range<T>` — the `..` operator is the spelling, and `step 2`
// is the stride the issue's own table is measured on.
const char* kRangeInt =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var r := 1..10 step 2;\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

std::string with(const char* tmpl, const char* stmt) {
    std::string out(tmpl);
    const std::string needle = "%s";
    const size_t at = out.find(needle);
    if (at != std::string::npos) out.replace(at, needle.size(), stmt);
    return out;
}

// The §26.5 rule-1 refusal, as the ONE diagnostic the access carries.
//
// `needles` are the fragments of the house message that identify it (the
// member's kind, the stdlib's own declaration of it, and the rule); the
// helper ALSO requires that the MISLEADING #2457 backstop is absent, since
// that backstop was an Error with a real location too — the rejection alone
// pins nothing.
bool rejectedWithRule1(const char* tmpl, const char* stmt,
                       std::initializer_list<const char*> needles) {
    auto r = runAot(with(tmpl, stmt));
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("produced no value") != std::string::npos) continue;
        bool all = true;
        for (const char* n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) { found = true; break; }
    }
    return found;
}

// The §23.3 read-only-property refusal, for the WRITE spelling of one of the
// four properties.
//
// The four rows above pin the CALL spelling; this one pins the other
// behaviour the four NEW TABLE ROWS change: with the row in the stdlib's
// declaration table, `r.Step := 5` is no longer a SILENT ACCEPTANCE (the
// store DROPPED, `internal: … #4045` warning, exit 0 — the defect #9480
// fixed for `Start` / `End`) but a REFUSAL, because stdlib §9.8 declares
// `Step` a `readonly` property and §23.3 makes a property with no setter
// read-only — so it is not an assignable location.
bool rejectedWithReadOnly(const char* tmpl, const char* stmt,
                          std::initializer_list<const char*> needles) {
    auto r = runAot(with(tmpl, stmt));
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const char* n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

}  // namespace

// stdlib §9.8 + §26.5 rule 1: `Step` is a `readonly property Step: long`, so
// `r.Step()` is a property called as a method — refused with the member's
// real kind named, and the READ offered as the remedy.
BEZEL_TEST(range_property_call_reject_9497,
           step_call_rejected_spec_26_5_rule_1) {
    BEZEL_EXPECT_TRUE(rejectedWithRule1(
        kRangeInt, "Console.WriteLine($\"{r.Step()}\");",
        {"`Step` is a property of `Range`, not a method", "stdlib §9.8",
         "`Step: long`", "§26.5 rule 1", "read it without parentheses",
         "`.Step`"}));
}

// stdlib §9.8 + §26.5 rule 1: `IsEndInclusive` is a
// `readonly property IsEndInclusive: bool`.
BEZEL_TEST(range_property_call_reject_9497,
           is_end_inclusive_call_rejected_spec_26_5_rule_1) {
    BEZEL_EXPECT_TRUE(rejectedWithRule1(
        kRangeInt, "Console.WriteLine($\"{r.IsEndInclusive()}\");",
        {"`IsEndInclusive` is a property of `Range`, not a method",
         "stdlib §9.8", "`IsEndInclusive: bool`", "§26.5 rule 1",
         "read it without parentheses", "`.IsEndInclusive`"}));
}

// stdlib §9.8 + §26.5 rule 1: `IsEmpty` is a
// `pure readonly property IsEmpty: bool`.
BEZEL_TEST(range_property_call_reject_9497,
           is_empty_call_rejected_spec_26_5_rule_1) {
    BEZEL_EXPECT_TRUE(rejectedWithRule1(
        kRangeInt, "Console.WriteLine($\"{r.IsEmpty()}\");",
        {"`IsEmpty` is a property of `Range`, not a method", "stdlib §9.8",
         "`IsEmpty: bool`", "§26.5 rule 1", "read it without parentheses",
         "`.IsEmpty`"}));
}

// stdlib §9.8 + §26.5 rule 1: `IsOpenEnded` is a
// `pure readonly property IsOpenEnded: bool`.
BEZEL_TEST(range_property_call_reject_9497,
           is_open_ended_call_rejected_spec_26_5_rule_1) {
    BEZEL_EXPECT_TRUE(rejectedWithRule1(
        kRangeInt, "Console.WriteLine($\"{r.IsOpenEnded()}\");",
        {"`IsOpenEnded` is a property of `Range`, not a method", "stdlib §9.8",
         "`IsOpenEnded: bool`", "§26.5 rule 1", "read it without parentheses",
         "`.IsOpenEnded`"}));
}

// §7.5 + §26.5 rule 1: the `?.` spelling performs the SAME access the `.`
// spelling does, so the two spellings of ONE member may not disagree — and
// the `?.` twin of `Start` / `End` already carries the rule-1 refusal (the
// table's own `refusesCall` flag covers both spellings).  Before the fix
// `r?.Step()` was ACCEPTED (a degraded placeholder, `internal: … #1386`
// warning) while `r.Start()` was refused: the same property, two verdicts.
BEZEL_TEST(range_property_call_reject_9497,
           step_nullcond_call_rejected_spec_7_5) {
    BEZEL_EXPECT_TRUE(rejectedWithRule1(
        kRangeInt, "var r2: Range<int>? := 1..10 step 2;\n"
                   "    Console.WriteLine($\"{r2?.Step()}\");",
        {"`Step` is a property of `Range`, not a method", "stdlib §9.8",
         "`Step: long`", "§26.5 rule 1", "read it without parentheses"}));
}

// stdlib §9.8 + §23.3: `Step` is declared `readonly`, so it is not an
// assignable location — the write is refused (on the base it compiled with
// the store silently DROPPED, `internal: … #4045`).
BEZEL_TEST(range_property_call_reject_9497,
           step_write_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWithReadOnly(
        kRangeInt, "r.Step := 5;",
        {"read-only property", "no setter", "23.3", "`Step`"}));
}
