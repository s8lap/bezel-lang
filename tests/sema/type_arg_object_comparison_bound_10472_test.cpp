// fix #10472 (spec §14.2 *Interface conformance* rules 1 and 5, §8.1, stdlib
// §2.8 / §2.9 / §9, v0.361): `Object` is ADMITTED as the type argument of a
// USER generic bounded by the stdlib `IComparable<T>` (or a sibling comparison
// interface) — at the generic CLASS and at the generic METHOD alike.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §8.1 (v0.361) — the declaration of the root class:
//         public class Object
//           public method GetType(): Type;
//           public virtual method Equals(other: Object?): bool;
//           public virtual method GetHashCode(): int;
//           public virtual method ToString(): string;
//           public static method ReferenceEquals(a: Object?, b: Object?): bool;
//         end Object;
//     It lists NO interface in its inheritance clause and declares NO
//     `CompareTo`.
//   * spec §14.2 (v0.361) *Interface conformance* — "For an interface I and a
//     candidate type T, T conforms to I exactly when one of the following
//     holds":
//       * rule 1 — "T is a class that lists I (or any interface extending I) in
//         its inheritance clause …" — `Object` lists none;
//       * rule 5 — "T is a primitive. A primitive conforms to the interfaces
//         its standard-library declaration lists" — `Object` is modelled as a
//         PRIMITIVE lookup key (`PrimitiveType::Object`, TypeRef.hpp) and
//         stdlib §9 declares NO `Object` record, so its standard-library
//         declaration lists no interface.
//     So `Object` conforms to NOTHING and fails `where T: IComparable<T>`.
//   * stdlib §2.8 (v0.361, line 556) closes the other door: "The stdlib's
//     primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at
//     their own type only … both interfaces are invariant … so no
//     `IComparable<Object>`/`IEquatable<Object>` view of them exists".
//     stdlib §2.9 (line 567) says the same of the equality pair.
//
// THE DEFECT (issue #10472, MEASURED on r30-c1 = 7818b116a).
//
// The ONE shared §14.2 bound-adherence predicate (`primitiveConformsToStdlibIface`,
// sema/TypeBoundConformance.hpp; defined in sema/TypeResolution_Checks.cpp)
// read #1867's historical table (`TypeRef::primitiveConformsToBuiltinInstanceIface`,
// TypeRef.hpp), which decides the COMPARISON family by an OWN-TYPE rule — "the
// single generic argument must be exactly the primitive itself". That rule is
// right for every primitive the standard library declares (stdlib §9),
// and WRONG for `Object`, whose standard-library declaration lists no
// interface at all:
//
//   * at the type-argument CALL site the bound is read SUBSTITUTED, so the
//     table saw `IComparable<Object>` and answered CONFORMS;
//   * at the type-NAMING site the bound's argument is the constraint's own
//     parameter marker (`T`), so the table DEFERRED.
//
// Either way the argument was ADMITTED: the issue's own program COMPILED on
// r30-c1 (rc=0), printed "1" and exited 0.
//
// The CONTROL in the issue's own text is the SAME program with a primitive
// that does not conform (`bool`, stdlib §9.4: `Boolean` declares
// `IEquatable<bool>` only): there the compiler DOES refuse it ("type argument
// `bool` does not satisfy the constraint `where T: IComparable` (§14.2)"), so
// the pair (control rejected, sibling admitted) was the defect.
//
// THE FIX. The ONE shared predicate answers REJECTS for `Object` — the
// candidate conforms to no interface of either family, so the answer does not
// depend on the bound's instantiation. The four sites that read it (the §14.2
// type-NAMING site, the §14.2 type-argument CALL site, the §14.2
// *type-parameter bounds* reader and the §26.5.1 applicability filter) cannot
// drift apart.
//
// ORACLE NOTE. Rows 1-5 are REJECTION-only: the program is refused at compile
// time, so it never runs — there is no stdout, no exit code and no allocation
// to leak (the neighbouring §14.2 rejection rows, #10486's, #8755's,
// #10549's and #10564's, assert the same way). What each row pins is the ONE
// diagnostic, its line:column and its text, and that the program did NOT run:
// a green row here is a row whose program was REJECTED.
//
// Rows 6 and 7 are the named BOUNDARY CONTROL — the admitting twin of rows 1
// and 2 (the same bounds at the instantiation the primitive DOES satisfy,
// `IComparable<int>`), over 200 iterations, so a per-call leak cannot hide
// under the sanitizer's noise. They are green on the BASE and on this tip: a
// spec sentence decides their verdict (stdlib §9.1's `Int32: IComparable<int>`,
// §2.8's own-type rule), and the check they express — `assertNoLeak` over a
// loop and the ASan leg — is one a corpus case cannot. They are red under the
// plausible wrong fix this commit body names: a reader that refused EVERY
// comparison-interface bound against a primitive argument, without asking
// which instantiation the bound names.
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

// The issue's repro, VERBATIM: `C<Object>` where the generic class's parameter
// is bounded by the stdlib `IComparable<T>`, and `W.Id<Object>(x)` where the
// generic METHOD's parameter is bounded by the same interface.
//
// `Object` conforms to no interface (§14.2 rules 1 and 5; §8.1; stdlib §2.8),
// so BOTH type-argument lists are REFUSED.
//
// The naming-site diagnostic lands at the type annotation (line 11, column 12);
// the call-site diagnostic lands at the call (line 13, column 23).
constexpr const char* kIssueRepro = R"(module M;
public class C<T> where T: IComparable<T>
end C;
public class W
  public static method Id<T>(a: T): T where T: IComparable<T>
    return a;
  end Id;
end W;
public class Program
  public static method Main(): int
    var c: C<Object>? := null;
    var x: Object := 1;
    Console.WriteLine(W.Id<Object>(x));
    return 0;
  end Main;
end Program;
)";

// The type-NAMING site alone: the issue's repro with the method call removed,
// so the row pins the §14.2 reader that judges a type ARGUMENT LIST.
//
// The diagnostic lands at the type annotation (line 6, column 12).
constexpr const char* kClassSiteRepro = R"(module M;
public class C<T> where T: IComparable<T>
end C;
public class Program
  public static method Main(): int
    var c: C<Object>? := null;
    return 0;
  end Main;
end Program;
)";

// The type-argument CALL site alone: the issue's repro with the class naming
// removed.
//
// The diagnostic lands at the call (line 10, column 23).
constexpr const char* kMethodSiteRepro = R"(module M;
public class W
  public static method Id<T>(a: T): T where T: IComparable<T>
    return a;
  end Id;
end W;
public class Program
  public static method Main(): int
    var x: Object := 1;
    Console.WriteLine(W.Id<Object>(x));
    return 0;
  end Main;
end Program;
)";

// The EQUALITY pair (stdlib §2.9, line 567): the same question the other
// comparison interface asks — `Object` conforms to `IEquatable<Object>` no
// more than to `IComparable<Object>` — and the SAME reader answers it.
//
// The diagnostic lands at the type annotation (line 6, column 12).
constexpr const char* kEquatableRepro = R"(module M;
public class C<T> where T: IEquatable<T>
end C;
public class Program
  public static method Main(): int
    var c: C<Object>? := null;
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Type-parameter bounds* form — the bound names another type
// PARAMETER (`where T: U`) and `U` is substituted by a comparison interface at
// the call. §14.2: "a substitution S ... satisfies `where T: U` exactly when S
// is non-nullable and is a subtype of the substitution for U ... a type
// conforming to an interface substitution" — `Object` is neither (it conforms
// to no interface), so the call is REFUSED.
//
// The diagnostic lands at the call (line 10, column 23).
constexpr const char* kTypeParamBoundRepro = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main(): int
    var x: Object := 1;
    Console.WriteLine(H.F<Object, IComparable<int>>(x));
    return 0;
  end Main;
end Program;
)";

// The ADMITTING TWIN of rows 1 and 2: the same two bounds, at the
// instantiation the primitive DOES satisfy — stdlib §9.1: `public record
// Int32: IComparable<int>, IEquatable<int>`, so `int` conforms to
// `IComparable<int>` (stdlib §2.8's own-type rule).
//
// 200 iterations, so a per-call leak cannot hide under the sanitizer's noise;
// the stdout and the exit code are asserted (the control's whole point: the
// fix narrows the §14.2 reader, it does not stop a satisfied bound from
// admitting its argument).
constexpr const char* kAdmittingTwin = R"(module M;
public class C<T> where T: IComparable<T>
end C;
public class W
  public static method Id<T>(a: T): T where T: IComparable<T>
    return a;
  end Id;
end W;
public class Program
  public static method Main(): int
    var c: C<int>? := null;
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + W.Id<int>(i);
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Constraints* diagnostic — the type argument does not satisfy the
// constraint the bound names.
constexpr const char* kConstraint = "does not satisfy the constraint";

constexpr const char* kComparableViolation =
    "type argument `Object` does not satisfy the constraint `where T: "
    "IComparable<T>` (§14.2)";

constexpr const char* kComparableIntViolation =
    "type argument `Object` does not satisfy the constraint `where T: "
    "IComparable<int>` (§14.2)";

constexpr const char* kEquatableViolation =
    "type argument `Object` does not satisfy the constraint `where T: "
    "IEquatable<T>` (§14.2)";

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
// Row 1 — the issue's repro, VERBATIM: `Object` is refused at BOTH type
// argument lists — the generic CLASS's naming and the generic METHOD's call.
//
// Before the fix: the program COMPILED (the shared predicate deferred the
// naming site and answered CONFORMS at the call site), printed "1" and
// exited 0.
//
// The naming-site diagnostic lands at the type annotation (line 11, column
// 12); the call-site diagnostic lands at the call (line 13, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_comparison_bound_10472,
           issue_repro_refuses_object_at_both_type_argument_lists) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kComparableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":11:12: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":13:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 2);
}

// ---------------------------------------------------------------------------
// Row 2 — the type-NAMING site alone: `C<Object>` does not satisfy
// `where T: IComparable<T>`.
//
// Before the fix: the program COMPILED (the §14.2 reader deferred the bound's
// own-parameter argument).
//
// The diagnostic lands at the type annotation (line 6, column 12).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_comparison_bound_10472,
           issue_repro_refuses_object_at_the_type_naming_site) {
    const JitResult r = runAot(kClassSiteRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kComparableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":6:12: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 3 — the type-argument CALL site alone: `W.Id<Object>(x)` does not
// satisfy `where T: IComparable<T>`.
//
// Before the fix: the program COMPILED (the shared predicate answered
// CONFORMS — the bound's own-type rule read `Object` as an ordinary
// primitive), printed "1" and exited 0.
//
// The diagnostic lands at the call (line 10, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_comparison_bound_10472,
           issue_repro_refuses_object_at_the_type_argument_call_site) {
    const JitResult r = runAot(kMethodSiteRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kComparableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 4 — the EQUALITY pair (stdlib §2.9): `Object` conforms to
// `IEquatable<Object>` no more than to `IComparable<Object>`, and the SAME
// reader answers it.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the type annotation (line 6, column 12).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_comparison_bound_10472,
           the_equality_pair_is_refused_the_same_way) {
    const JitResult r = runAot(kEquatableRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kEquatableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":6:12: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 5 — the §14.2 *Type-parameter bounds* form: the bound names another
// type parameter and `U` is substituted by a comparison interface at the call.
// `Object` is neither a subtype of `IComparable<int>` nor a type conforming to
// it, so the call is REFUSED.
//
// Before the fix: the program COMPILED (the §14.2 `where T: U` reader
// deferred `Object` as an undecided shape).
//
// The diagnostic lands at the call (line 10, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_comparison_bound_10472,
           the_type_parameter_bound_form_is_refused_the_same_way) {
    const JitResult r = runAot(kTypeParamBoundRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kComparableIntViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 6 — the named BOUNDARY CONTROL (the admitting twin of rows 1 and 2): a
// primitive against the comparison instantiation it DOES satisfy is still
// admitted, over 200 iterations.
//
// Green on the BASE and on this tip: stdlib §9.1 / §2.8 decide its verdict
// ("`Int32: IComparable<int>`" — the primitives conform at their own type
// only), and the leak check it expresses is one a corpus case cannot.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_comparison_bound_10472,
           a_primitive_at_its_own_comparison_instantiation_is_admitted) {
    const JitResult r = runAot(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19900\n");
}

// ---------------------------------------------------------------------------
// Row 7 — the same control under the ASan leg: the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_comparison_bound_10472,
           the_admitting_twin_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19900\n");
    assertNoLeak(r);
}
