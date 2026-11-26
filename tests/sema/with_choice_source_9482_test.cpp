// fix #9482 (§3.1 / §35 / §35.10 / §9.5, v0.360) — a `with` over a CHOICE
// source is reported as "class-typed"; a choice is a kind of its own.
//
// THE DEFECT (#9482).  §9.5 (v0.360), verbatim: "The source expression must
// be **record-typed**; `with` produces a copy with the named fields replaced
// — the original record value is unchanged."  §3.1 (v0.360) gives a choice a
// kind of its OWN — "**Choices** — user-defined value types whose values
// carry one of a fixed set of named cases, each with optional payloads"
// (§35) — so a choice-typed source is NOT record-typed and §9.5 rejects it.
//
// The rejection itself was correct; the WORDING was not: the compiler
// classified a choice as a CLASS and reported "this source is class-typed",
// sending the reader after a class-typed remedy — named/optional constructor
// arguments (§22.5), which run the constructor — that a choice does not have
// (a choice's cases carry payloads, §35), and after "assign its members as
// statements", which presupposes members a choice does not have.
//
// MEASURED on r30-c1 (the branch's base) with the issue's own repro:
//
//     public choice Shape
//       Circle(Radius: int), Square(Side: int);
//     end Shape;
//     ...
//     var t := s with(X := 1);
//       -> REJECTED with "`with` requires a record-typed source; this source
//          is class-typed (§9.5, v0.188) — the object-initializer reading …"
//
// THE ROOT CAUSE.  The §9.5 gate is `src/sema/ExprTypecheck_Exprs.cpp`'s
// `ast::WithExpr` arm, and it reads the source's DECLARED kind through
// `src/sema/WithFamily.hpp`'s `withSourceKind`.  That function mapped
// `ast::TypeDeclKind::Choice` onto `WithSourceKind::Class` ("A class, and a
// choice (which is not a record either, §35)"), so the gate could not tell
// the two apart.
//
// THE FIX.  `WithSourceKind` gains a `Choice` member and `withSourceKind`
// maps a choice's declaration onto it, so the gate can state the source's
// REAL kind (§3.1's taxonomy).  The diagnostic names §35.10's remedy —
// "construct the case anew" — because §35.10 decides it: "`with` does not
// apply to choices. §9.5 requires a record-typed source; a choice's payloads
// are not independently replaceable storage (replacing one field of `Failed`
// is constructing a new `Failed`). A `with` over a choice-typed source is a
// compile error naming the remedy (construct the case anew)."
//
// THE ROWS.  The REJECTION row is RED on the base: there the program is
// rejected too, but with the class-typed wording — the very defect the issue
// reports.  The CONTROL row is green on the base by design (it pins what the
// fix must NOT change) and is red under the plausible wrong fix the commit
// body names.

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot / runAotChecked — AOT harness
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro: a `with` over a CHOICE-typed source.
const char* kChoiceSource =
    "module M; import System; "
    "public choice Shape "
    "  Circle(Radius: int), Square(Side: int); "
    "end Shape; "
    "public class Program "
    "  public static method Main(): int "
    "    var s := Shape.Circle(1); "
    "    var t := s with(X := 1); "
    "    Console.WriteLine(t.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// Every diagnostic of `r`, one per line — the channel the sanitizer's report
// and LSan's SUMMARY line arrive on.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S REPRO.  §9.5: the source must be record-typed; a choice is a
// kind of its own (§3.1 / §35), so the `with` is a compile error naming
// §35.10's remedy.
//
// RED on the base: the base rejects it too, but with the CLASS-source
// wording ("this source is class-typed") — the defect #9482 reports.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_choice_source_9482,
           with_over_a_choice_source_is_rejected_as_choice_typed) {
    auto r = runAot(kChoiceSource);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The source's REAL kind (§3.1's "Choices") — never "class-typed".
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`with` requires a record-typed source; this source is "
           "choice-typed (`Shape`)"));
    // §35.10's remedy is named: "construct the case anew".
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "construct the desired case anew instead"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§35.10"));
    // ... and never the class-source wording, which would send the reader
    // after a class-typed remedy for a choice source.
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "this source is class-typed"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "named/optional constructor arguments"));
}

// ---------------------------------------------------------------------------
// CONTROL — the ADMITTING TWIN: a USER's own record keeps the ordinary
// record path, and §9.5's copy still carries the replacement.
//
// The row loops 200× inside ONE program — a one-shot leak repro can hide
// under the sanitizer's noise (lane contract §8) — and asserts the
// ACCUMULATED value on stdout (the total is 400, over the 8-bit exit-code
// channel) under the ASan/LSan leg.
//
// GREEN on the base — and RED under the plausible wrong fix that rejects
// every source that is not a user-declared record (the twin would then be
// rejected too).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_choice_source_9482,
           with_over_a_user_record_source_still_copies_9_5) {
    const std::string src =
        "module M; import System; "
        "public record Point(X: int, Y: int); "
        "public class Program "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      var p := new Point(1, 2); "
        "      var q := p with(Y := 99); "
        "      total := total + q.Y; "
        "    end; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    // The skip is LOUD, not absorbed (aot_result_asserts.hpp): a green row
    // that ran no sanitizer proves nothing.
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19800\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(!sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
}
