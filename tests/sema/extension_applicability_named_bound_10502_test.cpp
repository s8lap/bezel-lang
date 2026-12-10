// fix #10502 (spec §26.5.1 / §14.2 clause 5, stdlib §2.8 / §2.9, v0.361): an
// extension block bounded by a BUILTIN comparison interface at a NAMED
// argument (`where T: IComparable<TimeSpan>`) was ADMITTED against a receiver
// whose element type does NOT satisfy the bound.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.8 (v0.361, line 556): "The stdlib's primitives and `string`
//     conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//     (`Int32: IComparable<int>`, ...); both interfaces are invariant".
//     §2.9 (line 567) says the same of the equality pair. So `int` does NOT
//     satisfy `IComparable<TimeSpan>` — the interfaces are invariant, and no
//     primitive's stdlib declaration (§9) lists another type's instantiation.
//   * spec §26.5.1 (v0.361): "extension members of the called name that match
//     the call's arity and argument types, from blocks whose head matches R
//     (step 2 of §26.5), with block-level `where` clauses SATISFIED by the
//     arguments inferred from the receiver. A `where` clause is an
//     *applicability* filter, never a ranking signal." A block whose `where`
//     clause the receiver does not satisfy is not a CANDIDATE at all, so the
//     member is not there to be found.
//   * spec §14.2 clause 5 (v0.361): a PRIMITIVE conforms to the interfaces its
//     standard-library declaration lists, and to those alone.
//
// THE DEFECT (issue #10502, MEASURED on r30-c1 = 7015bada8).
//
// `extPrimitiveBuiltinBoundViolated` (src/sema/ExprTypecheck.cpp) — the
// §26.5.1 APPLICABILITY FILTER's type-bound item test — read #1867's
// historical table (`TypeRef::primitiveConformsToBuiltinInstanceIface`), which
// answers the primitive-argument case outright and DEFERS when the bound's
// generic argument is not ITSELF a primitive. A NAMED argument
// (`IComparable<TimeSpan>`) therefore left the question undecided, the
// candidate KEPT, and the program COMPILED.
//
// The CONTROL in the issue's own text is the SAME program with
// `where T: IComparable<long>`: there the filter DOES drop the candidate
// ("no member `F` on `Array` (stdlib §4.4)"), because `int` does not conform
// to `IComparable<long>` either. So the pair (control rejected, sibling
// admitted) was the defect.
//
// THE FIX. #10486 (already on the base) introduced the SHARED three-valued
// predicate `primitiveConformsToComparisonIface`
// (src/sema/TypeBoundConformance.hpp, defined in
// src/sema/TypeResolution_Checks.cpp) and pointed the type-NAMING site and the
// type-argument CALL site at it; the §26.5.1 extension filter was a READER OF
// THE OLD TABLE that #10486 did not update. This fix points that filter at the
// same predicate, so the three sites cannot drift apart: a Named spelling of a
// PRIMITIVE (§3.4's PascalCase alias — `Int32` for `int`) is decided as that
// primitive, an OPEN type-parameter marker DEFERS (the candidate KEEPS), and
// any other CONCRETE named type REJECTS.
//
// ORACLE NOTE. Rows 1 and 2 are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10486's and
// #8755's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green row
// here is a row whose program was REJECTED.
//
// Rows 3 and 4 are the named BOUNDARY CONTROL — the admitting twin of row 1
// (the block at the bound the element type DOES satisfy, `IComparable<int>`),
// over 200 iterations, so a per-call leak cannot hide under the sanitizer's
// noise. They are green on the BASE and on this tip: a spec sentence decides
// their verdict (stdlib §2.8's own-type rule), and the check they express —
// `assertNoLeak` over a loop and the ASan leg — is one a corpus case cannot.
// They are red under the plausible wrong fix this commit body names: a filter
// that dropped EVERY builtin-interface-bounded block against a primitive
// receiver, without asking which instantiation the bound names.
//
// Spec revision v0.361.

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's repro, VERBATIM: a block bounded at a NAMED argument, called on
// an `Array<int>` receiver. `int` conforms to `IComparable<int>` only
// (stdlib §9), so the block does NOT apply and the member is not there.
//
// The diagnostic lands at the receiver (line 10, column 23).
constexpr const char* kIssueRepro = R"(module P;
public extension IEnumerable<T> where T: IComparable<TimeSpan>
  public method F(): int
    return 1;
  end F;
end extension;
public class Program
  public static method Main()
    var x: Array<int> := [1, 2, 3];
    Console.WriteLine(x.F());
  end Main;
end Program;
)";

// The equality pair (stdlib §2.9, line 567): the primitives and `string`
// conform to `IEquatable<T>` at their OWN type only, and the interface is
// invariant — so `int` does not satisfy `IEquatable<DateTime>` either. The
// SAME question the other interface asks, and the SAME filter answers it.
constexpr const char* kEquatableRepro = R"(module P;
public extension IEnumerable<T> where T: IEquatable<DateTime>
  public method F(): int
    return 1;
  end F;
end extension;
public class Program
  public static method Main()
    var x: Array<int> := [1, 2, 3];
    Console.WriteLine(x.F());
  end Main;
end Program;
)";

// The ADMITTING TWIN of row 1: the same block, the same call, the same
// receiver — bounded at the instantiation the element type DOES satisfy.
// stdlib §2.8 / §9: `Int32: IComparable<int>`, so `int` satisfies
// `IComparable<int>` and the block applies.
//
// 200 iterations, so a per-call leak cannot hide under the sanitizer's noise;
// the stdout and the exit code are asserted (the control's whole point: the
// fix narrows APPLICABILITY, it does not stop a satisfied bound from
// applying).
constexpr const char* kAdmittingTwin = R"(module P;
public extension IEnumerable<T> where T: IComparable<int>
  public method F(): int
    return 1;
  end F;
end extension;
public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var x: Array<int> := [1, 2, 3];
      total := total + x.F();
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)";

// The §26.5.1 filter's diagnostic — the member is not on the receiver's
// surface, and the candidate block that would have supplied it does not
// apply.
constexpr const char* kNoMember = "no member `F` on `Array`";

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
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

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — the issue's repro: a block bounded at a NAMED argument does not
// apply to a receiver whose element type does not satisfy the bound.
//
// Before the fix: the program COMPILED (the filter deferred the named
// argument) and printed "1".
//
// The diagnostic lands at the receiver (line 10, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(extension_applicability_named_bound_10502,
           issue_repro_refuses_a_block_bounded_at_a_named_argument) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kNoMember));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kNoMember), 1);
}

// ---------------------------------------------------------------------------
// Row 2 — the equality pair (stdlib §2.9): the SAME question the other
// comparison interface asks, and the SAME filter answers it.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the receiver (line 10, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(extension_applicability_named_bound_10502,
           the_equality_pair_is_refused_the_same_way) {
    const JitResult r = runAot(kEquatableRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kNoMember));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kNoMember), 1);
}

// ---------------------------------------------------------------------------
// Row 3 — the named BOUNDARY CONTROL (the admitting twin of row 1): a block
// bounded at the instantiation the element type DOES satisfy still applies,
// over 200 iterations.
//
// Green on the BASE and on this tip: stdlib §2.8 / §9 decide its verdict
// ("`Int32: IComparable<int>`"), and the leak check it expresses is one a
// corpus case cannot.
// ---------------------------------------------------------------------------
BEZEL_TEST(extension_applicability_named_bound_10502,
           a_block_bounded_at_the_satisfied_instantiation_still_applies) {
    const JitResult r = runAot(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// ---------------------------------------------------------------------------
// Row 4 — the same control under the ASan leg: the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer.
// ---------------------------------------------------------------------------
BEZEL_TEST(extension_applicability_named_bound_10502,
           the_admitting_twin_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}
