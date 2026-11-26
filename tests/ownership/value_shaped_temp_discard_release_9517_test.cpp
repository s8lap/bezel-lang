// fix #9517 (§28.3 / §28.9 / §21.9 / §17.13, v0.360): a value-shaped
// TEMPORARY — a `record` or a copyable `choice` CONSTRUCTION — DISCARDED as an
// expression statement, or with `_ :=`, never released its runtime-managed
// payload.
//
// THE DEFECT (issue #9517). A `record` or a copyable `choice` is a VALUE with
// no disposer of its own (§9.7), but its `string` component is a
// RUNTIME-MANAGED reference (§28.9) and the construction site's store is a
// BARE store — the value ALIASES the +1 the argument producer minted, so
// that +1 is the VALUE's to discharge.
//
// BOUND, the value's scope-end pass discharges it (the `recordStringFields` /
// `valueLikeChoiceStrRelease` Disposals). DISCARDED, there is no scope: the
// value is dropped on the floor and NOTHING released its payload.
//
// MEASURED on the base (r30-c1 @ 9a91d6792), 200 iterations under
// LeakSanitizer:
//
//   `Shape.Named("p" + (i + 1000).ToString());`   → "7600 byte(s) leaked in
//                                                    400 allocation(s)";
//   `_ := Shape.Named("p" + (i + 1000).ToString());` → the same;
//   `new N("p" + (i + 1000).ToString(), 30);`        → the same;
//   `new Outer(new Inner("p" + …), 30);`             → the same;
//   `Make();` (a factory that MINTS the payload)     → "7000 byte(s) leaked in
//                                                    400 allocation(s)";
//
// and the BOUND twins of all of them → 0 B. The asymmetry is the defect: the
// BOUND value's scope-end pass discharges its payload; the DISCARDED value
// has no scope and nothing discharged it.
//
// THE SPEC.
//
// §21.9 (v0.360) *Statement form of expressions*: "An expression statement
// whose result is a non-`()` type is permitted but the compiler emits a
// warning: the result is silently discarded" — and the very warning names
// the remedy: "To suppress this warning, use the discard form `_ :=
// expression;` (§17.13)". The remedy leaked exactly as much as the disease.
//
// §28.3 K8 / §28.3.11 (v0.360) *Unbound owned temporaries*: "Such a
// temporary is disposed at the **end of the full expression** in which it is
// produced" — and "in an expression statement, 'end of the full expression'
// and 'end of the statement' coincide" (§21.9). §17.13 puts the discard
// spelling's boundary at "the end of the discard statement".
//
// §28.9 (v0.360) *Runtime-managed types*: the `string` is runtime-managed —
// "the type's lifetime is managed by the runtime without user involvement" —
// so the discharge the statement owes it is the runtime's release of that one
// reference, not a user-code `Dispose()`. §9.7: the record/choice value has
// no disposer of its own, so the release has to come from the temporary's own
// end-of-statement release.
//
// ORACLE. `runAotChecked` — the checked AOT path: the program is compiled,
// linked with the generated-code AddressSanitizer, run, and LeakSanitizer
// checks the exit. Every row asserts the program's own output and exit value
// as well as the leak count, so a silent zero-fill cannot pass, and the rows
// LOOP 200 times (the issue's own measurement) so a per-statement leak cannot
// hide under the sanitizer's noise. The sanitizer leg is NOT skipped: the
// rows assert `checkedToolchainSkipped` is false, so a box without clang
// fails the row instead of passing it vacuously.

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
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

// The issue's own repro, verbatim: the choice construction DISCARDED as an
// expression statement. The payload is a fresh `+` producer ("p" + the
// iteration's number), so the construction transfers a +1 nobody owns once
// the value is dropped.
std::string choiceDiscardProgram(const char* discard) {
    return std::string(
               "module M; "
               "import System; "
               "public choice Shape Circle(r: int), Named(n: string); "
               "  public method Size(): int => (case this of "
               "Named(n) => n.Length, Circle(r) => r); "
               "end Shape; "
               "public class Program "
               "  public static method Main() "
               "    var i := 0; "
               "    var total := 0; "
               "    while i < 200 do "
               "      ") +
           discard +
           "      total := total + 1; "
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(total); "
               "  end Main; "
               "end Program; ";
}

// The RECORD twin: a record construction discarded as an expression
// statement. The record has no disposer of its own (§9.7), so the string it
// holds is the record's to release.
std::string recordDiscardProgram(const char* discard) {
    return std::string(
               "module M; "
               "import System; "
               "public record N(s: string, n: int); "
               "public class Program "
               "  public static method Main() "
               "    var i := 0; "
               "    var total := 0; "
               "    while i < 200 do "
               "      ") +
           discard +
           "      total := total + 1; "
           "      i := i + 1; "
               "    end; "
               "    Console.WriteLine(total); "
               "  end Main; "
               "end Program; ";
}

// The NESTED-RECORD twin: the discarded value's payload sits TWO levels deep
// (a record whose component is a record whose component is the string).
std::string nestedRecordDiscardProgram(const char* discard) {
    return std::string(
               "module M; "
               "import System; "
               "public record Inner(s: string); "
               "public record Outer(i: Inner, n: int); "
               "public class Program "
               "  public static method Main() "
               "    var i := 0; "
               "    var total := 0; "
               "    while i < 200 do "
               "      ") +
           discard +
           "      total := total + 1; "
               "      i := i + 1; "
               "    end; "
               "    Console.WriteLine(total); "
               "  end Main; "
               "end Program; ";
}

}  // namespace

// THE REGRESSION ROW: the issue's own repro, the choice construction
// DISCARDED as an expression statement. RED on the base (7600 B / 400
// allocations), GREEN with the fix.
BEZEL_TEST(ownership_value_shaped_temp_discard_release_9517,
           discarded_choice_case_construction_released) {
    auto r = runAotChecked(
        choiceDiscardProgram("Shape.Named(\"p\" + (i + 1000).ToString());\n      "));
    expectClean(r, 0, std::string("200\n"));
}

// The §17.13 DISCARD spelling of the same shape (`_ := …;`) — §21.9's own
// warning names it as the remedy for the bare statement. RED on the base (the
// same 7600 B / 400 allocations), GREEN with the fix.
BEZEL_TEST(ownership_value_shaped_temp_discard_release_9517,
           discard_spelling_choice_case_construction_released) {
    auto r = runAotChecked(
        choiceDiscardProgram("_ := Shape.Named(\"p\" + (i + 1000).ToString());\n      "));
    expectClean(r, 0, std::string("200\n"));
}

// The RECORD twin: `new N("p" + …, 30);` discarded. RED on the base (the same
// 7600 B / 400 allocations), GREEN with the fix.
BEZEL_TEST(ownership_value_shaped_temp_discard_release_9517,
           discarded_record_construction_released) {
    auto r = runAotChecked(
        recordDiscardProgram("new N(\"p\" + (i + 1000).ToString(), 30);\n      "));
    expectClean(r, 0, std::string("200\n"));
}

// The NESTED-RECORD twin: the payload sits two levels deep inside the
// discarded value. RED on the base (the same 7600 B / 400 allocations), GREEN
// with the fix.
BEZEL_TEST(ownership_value_shaped_temp_discard_release_9517,
           discarded_nested_record_construction_released) {
    auto r = runAotChecked(nestedRecordDiscardProgram(
        "new Outer(new Inner(\"p\" + (i + 1000).ToString()), 30);\n      "));
    expectClean(r, 0, std::string("200\n"));
}

// The DISCARDED CALL returning a record: the factory MINTS the payload
// itself (`new N("p" + n.ToString(), 7)`), so the returned value carries the
// +1 out to the caller, which owns it and must release it when it drops the
// value. RED on the base (7000 B / 400 allocations), GREEN with the fix.
//
// The factory-parameter PASSTHROUGH twin (`Make(s: string)` returning
// `new N(s, 7)`) is NOT this row: there the construction aliases the
// CALLER's string and the CALLER discharges its own reference, so releasing
// the discarded value's payload there would be a DOUBLE FREE. That shape is
// left out of the fix's gate on purpose (see the commit body).
BEZEL_TEST(ownership_value_shaped_temp_discard_release_9517,
           discarded_record_factory_call_released) {
    const std::string source =
        "module M; "
        "import System; "
        "public record N(s: string, n: int); "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      Make(i); "
        "      total := total + 1; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "  public static method Make(k: int): N "
        "    return new N(\"p\" + k.ToString(), 7); "
        "  end Make; "
        "end Program; ";
    auto r = runAotChecked(source);
    expectClean(r, 0, std::string("200\n"));
}

// THE BOUNDARY CONTROL: a BORROWED FIELD READ of a record value (`h.V;`)
// discarded as an expression statement. The value read out of the field is a
// BORROW of the field's storage (§28.3 K1.5) — the field owns the string —
// so the discarded read must NOT release it.
//
// This row is GREEN on the base (there was nothing to release) and is the
// control for the fix's gate: it is RED under the PLAUSIBLE WRONG FIX that
// releases every discarded record-typed value (the over-broad reading of
// "release the discarded temporary's payload"), which frees the field's
// string and leaves `h.V` dangling — a use-after-free / double free. The
// `assertNoLeak` over 200 iterations is a check a conformance-corpus case
// cannot express (the corpus checks stdout, not the sanitizer's verdict), so
// it is admitted as the suite's boundary control.
BEZEL_TEST(ownership_value_shaped_temp_discard_release_9517,
           discarded_borrowed_field_read_not_released) {
    const std::string source =
        "module M; "
        "import System; "
        "public record N(s: string, n: int); "
        "public class Holder "
        "  public V: N := new N(\"holder\", 1); "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var h := new Holder(); "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      h.V; "
        "      total := total + 1; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(h.V.s.Length); "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program; ";
    auto r = runAotChecked(source);
    expectClean(r, 0, std::string("6\n200\n"));
}
