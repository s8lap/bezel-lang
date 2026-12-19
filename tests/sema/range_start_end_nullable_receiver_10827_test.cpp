// Spec-derived regression test for issue #10827 — the `Range<T>.Start` /
// `.End` member read over an UN-NARROWED nullable `Range<T>?` receiver must be
// REFUSED by §7.4's member-access gate (it used to bypass the gate and
// SIGSEGV the compiler).
//
// ─── THE NORMATIVE SENTENCES (docs/, v0.363) ────────────────────────────────
//
// spec §7.4 "Member access on nullable values": "Member access, method calls,
//   and indexing on a nullable value are compile errors unless the compiler
//   has narrowed it to non-null" — the rule is the receiver's, not the
//   member's: EVERY member of a nullable receiver is gated the same way, and
//   the gate's own remedies are the null test, the force-unwrap and the
//   null-conditional.
// spec §16.3 / stdlib §9.8: `Range<T>` declares the arity-0 properties
//   `Start` and `End`, typed `T?` ("a null endpoint indicates the range is
//   open-ended on that side") — the read exists, and it is a MEMBER ACCESS,
//   so §7.4 governs its receiver.
// spec §7.5: "`x?.M` returns null if `x` is null; otherwise it performs the
//   access" — the null-conditional spelling is the third §7.4 remedy, so it
//   is the twin that must keep working.
// spec §7.8: `x!` asserts non-nullness — the second §7.4 remedy.
//
// ─── THE DEFECT (MEASURED on the base r30-c1 @ c857a8615) ──────────────────
//
// `ExprTC::resolveMemberAccess` types the `Start` / `End` read in an arm that
// sits ABOVE §7.4's member-access gate and RETURNS EARLY, so the gate never
// ran for those two members:
//
//     var r: Range<int>? := null;
//     var s := r.Start;        // SIGSEGV (exit 139) — the COMPILER crashed
//
// A nullable `Range<T>?` is a nullable VALUE type (§17.4) and lowers to the
// tagged `{i8 hasValue; {i64,i64,i64,i8}}` CARRIER, so the read reached
// codegen with the carrier as its receiver, and the Range member lowering
// read the CARRIER's fields as the Range's four — the carrier's field 2 is out
// of range for the payload's four fields, and `llvm::ExtractValueInst::Create`
// SIGSEGVs (the same signature #8211 recorded for the span family).
//
// The GATE ITSELF was present and correct: `r.Step` over the SAME receiver —
// the same Range, another of its six §9.8 properties — was REFUSED with
// §7.4's own diagnostic, because `Step` has no sema arm and falls through to
// the gate. Only `Start` and `End` (the two members #6798's arm types) escaped
// it.
//
// The fix MOVES that arm BELOW the gate (the placement the `JsonOptions` arm
// one block further down already documents), so the gate decides the receiver
// FIRST: an un-narrowed nullable receiver is refused with §7.4's own message,
// and only a §7.4-NARROWED read reaches the typing.
//
// The oracle is the DIAGNOSTIC: a located, real rejection — never a crash.
// `failedAtCompileTimeWithRealLocation` is the discriminator that excludes a
// compiler crash (it rejects any result whose text names "compiler CRASHED"),
// so every row below is RED on the base (the compiler died) and GREEN here.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

// The §7.4 gate's own message for a SIMPLE VARIABLE (a local or a
// parameter) receiver — the message `r.Step` over the same receiver has
// always produced, and the one `r.Start` now produces too.
const char* kNullableValueMsg =
    "member access `.%s` on a nullable value requires narrowing it to "
    "non-null first (\xC2\xA7""7.4)";

// The §7.4 gate's own message for a FIELD / PROPERTY receiver.
const char* kNullableFieldMsg =
    "member access `.%s` on a nullable field or property requires narrowing "
    "to non-null first (\xC2\xA7""7.4)";

// The §7.4 gate's own message for an INDEX RESULT receiver.
const char* kNullableIndexMsg =
    "member access `.%s` on a nullable index result requires narrowing to "
    "non-null first (\xC2\xA7""7.4)";

// The §7.4 gate's own message for a CALL RESULT receiver.
const char* kNullableExprMsg =
    "member access `.%s` on a nullable expression result requires narrowing "
    "to non-null first (\xC2\xA7""7.4)";

// The diagnostic text of `msg` with the member name filled in.
std::string msg(const char* tmpl, const char* member) {
    std::string out;
    for (const char* p = tmpl; *p; ++p) {
        if (p[0] == '%' && p[1] == 's') {
            out += member;
            ++p;
            continue;
        }
        out += *p;
    }
    return out;
}

// The program under test: a `Main` whose body is `body`.
std::string prog(const std::string& body) {
    return "module M; "
           "class C "
           "  public static method Main(): int "
           "    " + body +
           "    return 0; "
           "  end Main; "
           "end C;";
}

// The refusal: the program did NOT compile, the diagnostic is a REAL
// located rejection (not a compiler crash, not a runtime signal, not a
// timeout), it is §7.4's own message for this receiver shape, and the
// compiler did not crash.
void expectSection74Refusal(const JitResult& r, const std::string& text) {
    BEZEL_EXPECT_FALSE(r.ran);
    // The discriminator that separates a rejection from a CRASH.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, text.c_str()));
    // And the crash this issue is about, named explicitly.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}

}  // namespace

// ===========================================================================
// REFUSE: §7.4's gate over a NULLABLE `Range<T>?` receiver. Every row was a
// COMPILER SIGSEGV (exit 139) on the base r30-c1.
// ===========================================================================

// The ISSUE'S OWN REPRO: an un-narrowed nullable local, and the `Start`
// read. Pre-fix: bezelc died with SIGSEGV while compiling this program.
BEZEL_TEST(sema_range_start_end_nullable_receiver_10827,
           issue_10827_nullable_local_start_refused) {
    expectSection74Refusal(
        runAot(prog("var r: Range<int>? := null; "
                    "var s := r.Start; ")),
        msg(kNullableValueMsg, "Start"));
}

// The second member of the arm (`End`): the same shape, the same gate.
BEZEL_TEST(sema_range_start_end_nullable_receiver_10827,
           issue_10827_nullable_local_end_refused) {
    expectSection74Refusal(
        runAot(prog("var r: Range<int>? := null; "
                    "var s := r.End; ")),
        msg(kNullableValueMsg, "End"));
}

// A PARAMETER receiver: the same §7.4 branch as the local (a simple
// variable), and the same crash on the base.
BEZEL_TEST(sema_range_start_end_nullable_receiver_10827,
           issue_10827_nullable_parameter_start_refused) {
    expectSection74Refusal(
        runAot("module M; "
               "class C "
               "  public static method Take(r: Range<int>?): int "
               "    var s := r.Start; "
               "    return 0; "
               "  end Take; "
               "  public static method Main(): int "
               "    var r: Range<int>? := null; "
               "    return C.Take(r); "
               "  end Main; "
               "end C;"),
        msg(kNullableValueMsg, "Start"));
}

// A FIELD receiver. §7.4 narrows LOCALS and `readonly` FIELDS only, so a
// MUTABLE field is never narrowable — the guard `if b.r <> null then` does
// not admit the read, and the copy-to-a-local remedy is the one that
// applies. The base SIGSEGVed here too.
BEZEL_TEST(sema_range_start_end_nullable_receiver_10827,
           issue_10827_nullable_field_start_refused) {
    expectSection74Refusal(
        runAot("module M; "
               "class Box "
               "  public r: Range<int>? := 1..4; "
               "  public constructor() "
               "  end constructor; "
               "end Box; "
               "class C "
               "  public static method Main(): int "
               "    var b := new Box(); "
               "    if b.r <> null then "
               "      var s := b.r.Start; "
               "    end; "
               "    return 0; "
               "  end Main; "
               "end C;"),
        msg(kNullableFieldMsg, "Start"));
}

// An INDEX RESULT receiver (`coll[i].Member`): an index result is never a
// narrowable binding, so §7.4 refuses the read. The base SIGSEGVed here too.
BEZEL_TEST(sema_range_start_end_nullable_receiver_10827,
           issue_10827_nullable_index_result_start_refused) {
    expectSection74Refusal(
        runAot(prog("var a: Array<Range<int>?> := [1..4, null]; "
                    "var s := a[0].Start; ")),
        msg(kNullableIndexMsg, "Start"));
}

// A CALL RESULT receiver (`C.Get().Start`): §7.4's fourth shape — a result
// that is not a binding at all, so the force-unwrap / null-conditional /
// copy-to-a-local remedies apply. The base SIGSEGVed here too.
BEZEL_TEST(sema_range_start_end_nullable_receiver_10827,
           issue_10827_nullable_call_result_start_refused) {
    expectSection74Refusal(
        runAot("module M; "
               "class C "
               "  public static method Get(): Range<int>? "
               "    return 1..4; "
               "  end Get; "
               "  public static method Main(): int "
               "    var s := C.Get().Start; "
               "    return 0; "
               "  end Main; "
               "end C;"),
        msg(kNullableExprMsg, "Start"));
}
