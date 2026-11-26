// Spec-derived regression tests for issue #9398 — an ENUM that lists an
// interface in its inheritance clause must provide a MATCHING PUBLIC member
// for every interface member (spec §10.5 / §14.2 rule 4 / §11.2, v0.360).
//
// THE RULE. Spec §10.5 *Restrictions* (v0.360): "An enum
// may implement one or more interfaces. The interface names appear after the
// underlying type (if any) following a colon. The enum must provide matching
// public members for every interface member". Spec §14.2 *Interface
// conformance* rule 4 (v0.360): "**T is an enum** that lists I (or any
// interface extending I) in its inheritance clause and declares the matching
// public members (§10.5)". Spec §11.2 *Interface declaration* (v0.360): "A
// member **matches** an interface member when it is declared `public`, has the
// same name, the same arity (parameter count), the same number of type
// parameters of its own, the same parameter modifiers …, parameter types that
// are exactly equal under the interface's substitution, and a return type that
// is exactly equal under the interface's substitution", with one narrow
// widening admitted — the parameter `T` -> `T?` nullability widening
// (§11.2 rule 1); "No widening elsewhere" (rule 2).
//
// WHAT WAS BROKEN. The §11.2 instance-member conformance check lives in
// `Resolver::checkAbstractImplementations` (src/sema/TypeResolution_Checks.cpp),
// and its per-type loop filtered to `TypeDeclKind::Class` and
// `TypeDeclKind::Record` only. An ENUM reached NONE of it, so an enum that
// listed `IComparable<E>` and declared a `CompareTo` whose parameter type did
// NOT match the interface's member was admitted SILENTLY, where the RECORD
// twin of the same shape is rejected:
//
//   MEASURED on r30-c1 (140c1b8c0), the issue's repro verbatim:
//     (no diagnostic — the program compiled and ran, exit 0)
//   MEASURED on the record twin, the same declaration with `record R`:
//     m9_record_wrong_param.bzl:3:3: method `CompareTo` does not match
//     interface `IComparable`'s member `CompareTo` on parameter 1 — parameter
//     types must match exactly under the interface's substitution, with only
//     the T -> T? nullability widening admitted (§11.2)
//
// WHY IT MATTERS. The enum does not conform to `IComparable<Prio>`, yet
// `Array<Prio>.Sort()` (stdlib §4.4's `where T: IComparable<T>`) is admitted
// and runs — the type argument's conformance was taken on trust. With an
// `int`-backed enum the mis-declared member even has the SAME lowered
// signature as the conforming one (`(i32, i32) -> i32`), so a comparator that
// dispatches the member cannot tell the two apart by its ABI.
//
// THE FIX. The enum is admitted to the §11.2 conformance check, so the enum's
// obligation is judged under the SAME rule the record twin runs: the parameter
// types, the return type, the arity and the publicity of the member are read
// against the interface member under the interface's own substitution. The
// enum's own diagnostic for an absent witness cites §10.5 / §14.2 rule 4 (the
// enum's own rule) instead of the class/record path's §12.5 wording.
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

// THE ISSUE'S REPRO, VERBATIM. An enum that lists `IComparable<Prio>` and
// declares `CompareTo(other: int)` — the parameter type does NOT match the
// interface's member (`IComparable<T>.CompareTo(other: T)` under the
// interface's substitution, T := Prio) — is REJECTED at the declaration, with
// the same diagnostic the record twin produces.
//
// RED WITHOUT THE FIX: on the base compiler the program compiled and ran
// (exit 0, no diagnostic), so `r.ran` was true and this row failed.
BEZEL_TEST(sema_enum_interface_conformance_9398,
           enum_icomparable_nonmatching_compare_to_is_rejected_spec_11_2) {
    auto r = runAot(R"bzl(module M;
enum Prio: IComparable<Prio>
  Low, Medium, High;

  public method CompareTo(other: int): int => 0;   // NOT Prio
end Prio;
public class Program
  public static method Main(): int
    using var a := new Array<Prio>(3, Prio.Low);
    a.Sort();
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "method `CompareTo` does not match interface `IComparable`'s member "
        "`CompareTo` on parameter 1"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§11.2"));
}

// THE ADMITTING TWIN — the enum's obligation, discharged. The SAME
// declaration with `CompareTo(other: Prio)`: the parameter type is exactly
// equal to the interface member's under the interface's substitution
// (§11.2), so the enum conforms and the program compiles and runs.
//
// This row is the suite's boundary control (lane contract §7): the corpus
// cannot express the 200-iteration leak check, and the row is RED under a
// plausible wrong fix — a predicate broad enough to reject the CONFORMING
// enum (an over-broad §11.2 match, e.g. one that compared the parameter type
// without applying the interface's substitution) would reject this program
// and this row would fail.
//
// It loops 200 times and runs under the checked AOT path (ASan over the
// generated module plus LeakSanitizer at exit): the `Array<Prio>` allocated
// per iteration is 200 heap blocks, and a per-iteration leak would show up as
// 200 leaked allocations rather than hiding under the sanitizer's noise.
BEZEL_TEST(sema_enum_interface_conformance_9398,
           enum_icomparable_matching_compare_to_is_admitted_spec_10_5) {
    auto r = runAotChecked(R"bzl(module M;
enum Prio: IComparable<Prio>
  Low, Medium, High;

  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then -1
     elif int(this) > int(other) then 1
     else 0);
end Prio;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var a := new Array<Prio>(3, Prio.Medium);
      a.Sort();
      total := total + int(a[0]);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
