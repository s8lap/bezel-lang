// fix #11125 (stdlib §4.14 / §4.15 / §5, v0.370) — `Count` is NOT a member
// of the span family, and a bare `sp.Count` was ACCEPTED.
//
// THE DEFECT. The refusal for a member a built-in does not declare
// (`ExprTC::builtinUnknownBuiltinMemberReason`, `src/sema/ExprTypecheck_Exprs.cpp`)
// stood down for EVERY stdlib §5 LINQ operator name, unconditionally:
//
//     if (stdlibLinqLookup(mbr, -1) != nullptr) return {};
//
// The stand-down exists because stdlib §5's operators are supplied by an
// `extension IEnumerable<T>` block, and a refusal must never claim an
// applicable block absent. But the operator names are §5's names — `Count`,
// `Any`, `Where`, `ToArray`, `First` — and they are members of a receiver
// only if that receiver REACHES `IEnumerable<T>`.
//
// The span family does NOT: stdlib §4.14's *Iteration* paragraph — "spans do
// not implement `IEnumerable<T?>` … so the standard enumerator path does not
// apply" — and stdlib §4.15's array-backed spans are "purely user-level
// Bezel" records with no conformance either. So `sp.Count` was admitted on a
// `Span<T>` (stdlib §4.14), an `ArraySpan<T>` (§4.15), a `ReadOnlySpan<T>`
// (§4.14) and a `ReadOnlyStringSpan` (§3.3); the read compiled, produced no
// value, and the statement emitted NOTHING (the "failed to lower to a value"
// warning) — a silent wrong answer.
//
// THE FIX. The stand-down is now conditional on the receiver REACHING
// `IEnumerable<T>`, read from the stdlib's own declaration: the built-in
// surface table's `inherits` column (fix #10592) carries it, and `Range<T>`
// (stdlib §9.8), `IGrouping<TKey, T>` (stdlib §5) and `OwningSlotMap<T>`
// (stdlib §4.21) are the heads that declare the conformance. Every other head
// — the span family, the value records (stdlib §2.5 / §2.6 / §2.7 / §6.1) —
// declares none, and a head with no row never reaches it.
//
// The §5 OPERATOR CALL form (`sp.Count()`) was already refused on the
// pre-fix compiler, so it is not here: a gtest row that is green on the
// pre-fix compiler pins nothing. The ADMITTING TWINS (`Range<int>.Count`,
// `Array<int>.Count` — the heads that DO reach `IEnumerable<T>`, and the
// collection family, which carries its own gate) are in this lane's
// `corpus-candidates/` directory for the harvest lane.
//
// ORACLE. `runAot` — the strict AOT path. Every row asserts the SPECIFIC
// diagnostic (the §26.5 rule-1 refusal, with its "closed member surface"
// reason), never merely "the program did not run", and
// `failedAtCompileTimeWithRealLocation` adds that the diagnostic carries a
// real `<path>:<line>:<col>` prefix — so a crash or a timeout cannot stand in
// for the refusal.
#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains,
                                            // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The refusal's stable part — §26.5 rule 1 (spec §27.6, v0.361): a name
// outside the built-in's declared surface is not a member of it.
const char* kNoMemberCount = "no member `Count`";

// The refusal's REASON, as the diagnostic states it: the stdlib declares the
// head with a closed member surface and this name is not on it.
const char* kClosedSurface = "closed member surface";

std::string prog(const std::string& body) {
    return "module M;\nimport System;\nimport System.Collections.Generic;\n"
           "public class Program\n"
           "  public static method Main(): int\n" + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The shared shape of a refusal row: the program is refused, the refusal is
// at a real location, and it is THIS refusal.
void expectNoCountMember(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoMemberCount));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kClosedSurface));
}

}  // namespace

// ===========================================================================
// THE REFUSAL ROWS — one per span head, plus the value-record sibling of the
// same defect. Every one is RED on the pre-fix compiler (the program
// compiled) and GREEN with the fix.
// ===========================================================================

// stdlib §4.14 — `Span<T>`.
BEZEL_TEST(span_count_member_surface_4_14,
           count_is_not_a_member_of_a_span) {
    JitResult r = runAot(prog(
        "    using var buf := new OwningBuffer<int>(4);\n"
        "    var sp := buf.AsSpan();\n"
        "    Console.WriteLine(sp.Count);\n"));
    expectNoCountMember(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "built-in type `Span`"));
}

// stdlib §4.15 — `ArraySpan<T>`.
BEZEL_TEST(span_count_member_surface_4_14,
           count_is_not_a_member_of_an_array_span) {
    JitResult r = runAot(prog(
        "    var arr := new Array<int>(4);\n"
        "    var sp := arr.AsSpan();\n"
        "    Console.WriteLine(sp.Count);\n"));
    expectNoCountMember(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "built-in type `ArraySpan`"));
}

// stdlib §4.14 — `ReadOnlySpan<T>`.
BEZEL_TEST(span_count_member_surface_4_14,
           count_is_not_a_member_of_a_read_only_span) {
    JitResult r = runAot(prog(
        "    using var buf := new OwningBuffer<int>(4);\n"
        "    var sp := buf.AsReadOnlySpan();\n"
        "    Console.WriteLine(sp.Count);\n"));
    expectNoCountMember(r);
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "built-in type `ReadOnlySpan`"));
}

// stdlib §3.3 — `ReadOnlyStringSpan`.
BEZEL_TEST(span_count_member_surface_4_14,
           count_is_not_a_member_of_a_read_only_string_span) {
    JitResult r = runAot(prog(
        "    var sp := \"hello\".AsSpan();\n"
        "    Console.WriteLine(sp.Count);\n"));
    expectNoCountMember(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "built-in type `ReadOnlyStringSpan`"));
}

// THE SAME DEFECT, one head over: `CancellationToken` (stdlib §6.1) is a
// VALUE RECORD with no `IEnumerable` conformance, so §5's operator names are
// not its members either. The defect admitted EVERY §5 operator name on EVERY
// built-in receiver the closed-surface table does not already close — the span
// family and this one.
//
// (The OTHER value records — `DateTime`, `TimeSpan`, `Guid`, `Random` — are
// already closed by their own table in `ExprTypecheck_Calls.cpp`
// (`builtinRecordSurfaceReason`), so they were never affected and are not
// rows here.)
BEZEL_TEST(span_count_member_surface_4_14,
           a_section_five_operator_is_not_a_member_of_a_cancellation_token) {
    JitResult r = runAot(
        "module M;\nimport System;\nimport System.Threading;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var ct := CancellationToken.None;\n"
        "    Console.WriteLine(ct.Count);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoMemberCount));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kClosedSurface));
}
