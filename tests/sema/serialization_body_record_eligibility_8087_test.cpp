// fix #8087 — a body record's serialization eligibility is §9.2's auto-equality
// membership rule, so an explicit field declaration that is not marked
// `equality skip` disqualifies it (§9.8, v0.376).
//
// THE RULE. §9.8 (v0.376) *Synthesis-eligibility*:
//
//   "Body records (§9.2) are serialization-eligible under exactly the
//   auto-equality membership conditions of §9.2 — the §9.2 member list and
//   admissible-component rule are the single normative statement, applied
//   here unchanged, evaluated with both packages' skips applied (§9.2's
//   skip-model table — this eligibility gate reads both clauses, so a member
//   marked `serialized skip` or `equality skip` is structurally absent from
//   the membership conditions for this check), with the equality package's
//   operator clause read out in both of its statements: §9.2's homogeneous-`=`/
//   `<>` disqualifier and the matching exclusion in §9.2's membership list
//   belong to the equality package and are not read here — for this check a
//   homogeneous `=`/`<>` overload is an admitted member exactly as any other
//   operator overload is, an overloaded `=` saying how two values compare and
//   nothing about which components serialize. The `override Equals`/`GetHashCode`
//   disqualifier is read out for the same reason — and additionally every
//   auto-property's type is admissible as a serialized component."
//
// and §9.2 (v0.376) lists, among a body record's disqualifiers, "An explicit
// field declaration (storage that is not an auto-property) — unless the field
// is marked `equality skip`".
//
// So the §9.2 member list is ONE list read two ways. `sema::
// isAutoEqualityBearingBodyRecord` now takes a `BodyRecordMembership` mode
// that selects the reading: the EQUALITY package's own reading (unchanged),
// and §9.8's reading — the same list with the operator clause and the
// `Equals`/`GetHashCode` disqualifier read OUT, and with BOTH packages'
// skips applied.
//
// VERIFY-FIRST (scripts/agent_check.sh --probe, pre-fix `bezelc`): the program
// below compiled with rc=0 and printed no diagnostic at all.
//
// All types/methods verified against Bezel_Language_Spec.md. No invented
// APIs.

#include <string>
#include <string_view>

#include "sema/ExprTypecheck.hpp"
#include "sema/SemaContext.hpp"
#include "sema/TypeResolution.hpp"
#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// A driver-level (AOT) rejection row: the whole pipeline must refuse the
// program, naming the given diagnostic substring, and must never crash /
// signal / IR-verifier-fail — distinguishing "rejected correctly" from
// "died" (the same discipline as fix #4500's `expectDriverRejectsBoolArithmetic`).
void expectDriverRejectsWithText(const std::string& src, const char* needle) {
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "Assertion"));
}

}  // namespace

// ===========================================================================
// #8087 — a body record with an explicit field declaration is not
// serialization-eligible.
// ===========================================================================

// The corpus repro (s9_8_0041), verbatim: `_cachedLen` is an explicit field
// declaration (storage that is not an auto-property) and is not marked
// `equality skip`, so §9.2's membership list disqualifies the record — and
// §9.8 makes that a compile error at the conformance declaration.
BEZEL_TEST(sema_serialization_body_record_eligibility_8087,
           explicit_field_disqualifies_body_record_spec_9_8_9_2) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public record Interval: ISerializable, IDeserializable "
        "  public readonly property Lo: int; "
        "  public readonly property Hi: int; "
        "  private _cachedLen: int; "
        "  public constructor(lo: int, hi: int) "
        "    Lo := lo; "
        "    Hi := hi; "
        "    _cachedLen := hi - lo; "
        "  end constructor; "
        "end Interval;",
        "eligible");
}

// The same rule when the explicit field is the record's ONLY member — the
// disqualifier is the field, not its position among the auto-properties.
// The constructor takes no parameter, so the §9.8 constructor selection
// finds its candidate: on the pre-fix compiler this program was ACCEPTED
// (the explicit field was never disqualifying), and it is the field alone
// that now refuses it.
BEZEL_TEST(sema_serialization_body_record_eligibility_8087,
           only_explicit_field_disqualifies_body_record_spec_9_8_9_2) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public record Box: ISerializable, IDeserializable "
        "  private _v: int; "
        "  public constructor() end constructor; "
        "end Box;",
        "eligible");
}
