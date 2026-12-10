// fix #10537 / spec §23.5 *Restrictions*, §15.1.2, §9.7's *Member stores*
// bullet, §3.2 (v0.361).
//
// §23.5, verbatim: "Assigning to a member of a value-typed indexer result is
// a compile error: `g[0].X := 5` would modify a discarded copy. Read,
// modify, write back through the setter."
//
// THE RULE IS ABOUT AN INDEXER GET — a CALL that returns a COPY. It is NOT
// about an inline array's ELEMENT: §15.1.2 gives `[N]T` the surface "Indexer
// `arr[i]` for read and write", and the element is STORAGE INSIDE the array
// value, so `a[0].Item := e` lands in the array's slot and the write is NOT
// lost. Two spec statements say so in as many words, with this very example:
//
//   §9.7 *Records and disposal* — the *Member stores* bullet: "…and at an
//     inline-array slot as §15.1.2's slot store into that array (`a[0].Item :=
//     e` over a local `[2]Box` adds to `a`'s one set)."
//
// THE DEFECT. The §23.5 indexer-leg check (`src/sema/ExprTypecheck.cpp`,
// added for #1147) fired on EVERY `<index>.member` target whose index result
// is a record or an enum. It did not distinguish an inline-array SLOT from
// an indexer GET, so it rejected a program whose write is NOT lost — with a
// diagnostic whose factual claim ("the write is lost") is false.
//
// THE FIX narrows the check to exactly what §23.5 forbids: it does NOT fire
// when the index hop reads a SLOT of an inline array held in storage (a
// local, a field, a record component) — `indexHopsIntoInlineArraySlot` /
// `namesStoragePlace` in `src/sema/ExprTypecheck.cpp`. The property leg and
// the #2940 inline-array-property leg are untouched.
//
// The two shapes that genuinely lose the write keep their §23.5 verdict —
// a USER-DECLARED indexer get (#1147's `c[0].X := 99`; a call returning a
// copy) and an inline-array-typed PROPERTY get (#2940's `obj.P[0].X := e`;
// the property get yields the array BY VALUE). Both are spec-decided and
// green on the base, so they are lane CORPUS CANDIDATES, not gtest rows
// (lane contract §7); they are measured in
// `<scratch>/probes/corpus-candidates/`.
//
// Every row below is RED on the base (the program was REJECTED with §23.5's
// "assigning to a member of a value-typed indexer result modifies a discarded
// copy") and GREEN with the fix — and each asserts the VALUE, not just the
// absence of a diagnostic: the write must land in the array's slot.
//
// The ORACLE is `runAot` (the strict AOT path). A rejected program never
// runs, so `ran` stays false and there is no stdout / exit code to assert;
// the control row at the end is the 200-iteration twin, and it DOES run —
// under the checked oracle with the ASan/LSan net.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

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

}  // namespace

// ============================================================================
// ADMIT ROWS — the inline-array SLOT store (§15.1.2's slot store).
// ============================================================================

// Row (1) — the issue's literal repro: `a[0].Item := 5` over a LOCAL
// `[2]Box`. §9.7's *Member stores* bullet names this very program shape
// ("`a[0].Item := e` over a local `[2]Box` adds to `a`'s one set"), and
// §15.1.2's "Indexer `arr[i]` for read and write" is the surface it names.
//
// On the base the program was REJECTED with §23.5's "assigning to a member of
// a value-typed indexer result modifies a discarded copy — the indexer returns
// a value, so the write is lost". The write was NOT lost: the element is a
// slot inside the array value (§15.1.2), so the store lands there.
//
// RED on the base: the program never runs (the diagnostic rejects it).
BEZEL_TEST(inline_array_element_member_store_10537,
           local_inline_array_element_member_store_admitted_spec_23_5) {
    auto r = runAot(
        "module Conf;"
        "public record Box"
        "  public Item: int;"
        "  public constructor() Item := 0; end constructor;"
        "end Box;"
        "public class Program"
        "  public static method Main()"
        "    var a: [2]Box := [new Box(), new Box()];"
        "    a[0].Item := 5;"
        "    Console.WriteLine(a[0].Item);"
        "  end Main;"
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// Row (2) — the FIELD form: the same store into an inline-array field of a
// local record (`g.Cells[0].Item := 5`). The array is stored inline in the
// record (§9.2 / §15.1), so its element is a slot in the record's own
// storage and the write lands there.
//
// RED on the base: the same §23.5 diagnostic rejected it.
BEZEL_TEST(inline_array_element_member_store_10537,
           record_field_inline_array_element_member_store_admitted_spec_23_5) {
    auto r = runAot(
        "module Conf;"
        "public record Box"
        "  public Item: int;"
        "  public constructor() Item := 0; end constructor;"
        "end Box;"
        "public record Grid"
        "  public Cells: [2]Box;"
        "  public constructor() Cells := [new Box(), new Box()]; end constructor;"
        "end Grid;"
        "public class Program"
        "  public static method Main()"
        "    var g := new Grid();"
        "    g.Cells[0].Item := 5;"
        "    Console.WriteLine(g.Cells[0].Item);"
        "  end Main;"
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// Row (3) — the CLASS-field form: the same store into an inline-array field
// of a class instance (`h.Cells[0].Item := 5`). The field's slot lives in
// the referenced heap object, so the element is storage there too and the
// write lands.
//
// RED on the base: the same §23.5 diagnostic rejected it.
BEZEL_TEST(inline_array_element_member_store_10537,
           class_field_inline_array_element_member_store_admitted_spec_23_5) {
    auto r = runAot(
        "module Conf;"
        "public record Box"
        "  public Item: int;"
        "  public constructor() Item := 0; end constructor;"
        "end Box;"
        "public class Holder"
        "  public Cells: [2]Box;"
        "  public constructor() Cells := [new Box(), new Box()]; end constructor;"
        "end Holder;"
        "public class Program"
        "  public static method Main()"
        "    using var h := new Holder();"
        "    h.Cells[0].Item := 5;"
        "    Console.WriteLine(h.Cells[0].Item);"
        "  end Main;"
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// ============================================================================
// CONTROL ROW — the 200-iteration twin, under the ASan/LSan net.
// ============================================================================

// The same admitting store, 200 times, under the checked oracle (generated
// code instrumented with AddressSanitizer, LeakSanitizer watching the
// allocations). The slot store must not leak the record the array holds and
// must not write out of the array's bounds.
//
// This is the suite's control row (lane contract §7: at most two named gtest
// boundary controls per suite, and only where a corpus case cannot express
// the check — the 200-iteration leak/ASan leg is exactly that). It is RED
// under a plausible wrong fix: one that rejects the slot store, or one that
// admits the write without landing it.
//
// RED on the base: the program is rejected, so it never runs.
BEZEL_TEST(inline_array_element_member_store_10537,
           local_inline_array_element_member_store_runs_200x_control_spec_23_5) {
    auto r = runAotChecked(
        "module Conf;"
        "public record Box"
        "  public Item: int;"
        "  public constructor() Item := 0; end constructor;"
        "end Box;"
        "public class Program"
        "  public static method Main()"
        "    for var i in 0..<200 do"
        "      var a: [2]Box := [new Box(), new Box()];"
        "      a[0].Item := 5;"
        "      Console.WriteLine(a[0].Item);"
        "    end for;"
        "  end Main;"
        "end Program;");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "5\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
