// fix #10595 (spec §14.2 *Interface conformance* rules 1 and 5, §8.1, stdlib
// §9, v0.361): `Object` is ADMITTED as the type argument of a USER generic
// bounded by a DECLARATION-LESS built-in interface (`IEnumerable<int>`,
// `IFormattable`, `IList<int>`, …) although it conforms to NOTHING.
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
//     It lists NO interface in its inheritance clause.
//   * spec §14.2 (v0.361) *Interface conformance* — "For an interface I and a
//     candidate type T, T conforms to I exactly when one of the following
//     holds":
//       * rule 1 — "T is a class that lists I (or any interface extending I) in
//         its inheritance clause …" — `Object` lists none, and it inherits from
//         no class that conforms to one;
//       * rule 5 — "T is a primitive. A primitive conforms to the interfaces
//         its standard-library declaration lists" — `Object` is modelled as a
//         PRIMITIVE lookup key (`PrimitiveType::Object`, sema/TypeRef.hpp), and
//         stdlib §9 declares NO `Object` record, so its standard-library
//         declaration lists NO interface.
//     So `Object` conforms to NOTHING and fails `where T: IEnumerable<int>`.
//
// THE DEFECT (issue #10595, MEASURED on r30-c1 = aa5c5e614).
//
// The DECLARATION-LESS family — the built-in interfaces that carry NO
// synthesized declaration (`IEnumerable<T>`, `IFormattable`, `IDisposable`,
// `IList<T>`, `ISerializable`, …) — is answered by the ONE shared §14.2
// bound-adherence predicate (`candidateConformsToDeclLessBuiltinIface`,
// sema/TypeBoundConformance.hpp; defined in sema/TypeResolution_Checks.cpp),
// which the type NAMING site (`Resolver::checkOneConstraint`) and the
// type-argument CALL site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) both read. That predicate DEFERS a
// PRIMITIVE candidate — rule 5 is the primitives' own standard-library
// declarations' question — and `Object` is a primitive KIND, so it was
// DEFERRED and ADMITTED. The sibling reader of the iteration family
// (`primitiveRejectedByDeclLessIterationIface`, sema/TypeRef.hpp) keeps its
// own `Object` deferral, so neither reader answered.
//
// MEASURED on the base: the issue's own program COMPILED with no diagnostic
// at all — while the SYNTHESIZED comparison family already REFUSED `Object`
// (#10472: "type argument `Object` does not satisfy the constraint `where T:
// IEquatable<T>` (§14.2)"). That pair — the comparison family refused, the
// declaration-less family admitted — was the defect.
//
// THE FIX.
//
// The ONE shared predicate now answers for the `Object` candidate: §14.2 rules
// 1 and 5 — `Object` lists no interface and its standard-library declaration
// lists none — so it conforms to nothing, and every declaration-less built-in
// interface bound refuses it. The DISPOSAL FAMILY is the one exception, and
// it is not this issue's: rule 1's implicit clause admits every CLASS to
// `IDisposable` (§28.2; stdlib §2.10), so `Object` CONFORMS there (#10596).
//
// ORACLE NOTE. Rows 1-5 and 8-10 are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows — #10472's,
// #10486's, #10467's, #8796's — assert the same way). What each row pins is
// the ONE diagnostic, its line:column and its text, and that the program did
// NOT run: a green row here is a row whose program was REJECTED.
//
// Rows 8-10 pin the SERIALIZATION vocabulary — the two CAPABILITY interfaces
// of stdlib §2.14 (`ISerializable` / `IDeserializable`) — at the three §14.2
// sites: the type NAMING site, the type-argument CALL site and the §14.2
// *Type-parameter bounds* form. `Object` conforms to neither: rule 1 reads
// its inheritance clause (§8.1 lists no interface, and the only implicit
// conformance rule 1 grants is the `IDisposable` one, §28.2), rule 5 reads
// its standard-library declaration (stdlib §9 declares no `Object` record),
// and stdlib §2.14 says the same from the other side — the two capability
// interfaces are "the capability interfaces a serializable type DECLARES",
// so a type opts in by LISTING them (§9.8).
//
// Rows 6 and 7 are the named BOUNDARY CONTROL — the admitting twin of row 1
// (the SAME bound, an argument that DOES conform: `Array<int>`, whose
// standard-library declaration of `Array<T>` (stdlib §4.4) lists
// `IList<int>` (stdlib §4.1), and `IList<T>` extends
// `IEnumerable<T>` (stdlib §4.12)),
// over 200 iterations, so a per-iteration leak cannot hide under the
// sanitizer's noise. They are green on the BASE and on this tip: a spec
// sentence decides their verdict (stdlib §4.4's own declaration, §14.2 rule
// 1), and the leak check they express is one a corpus case cannot. They are
// red under the plausible wrong fix this commit body names: a reader that
// refused EVERY declaration-less built-in interface bound against an argument
// that lists no interface, without asking what the standard library's own
// declarations list.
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
// is bounded by the DECLARATION-LESS built-in interface `IEnumerable<int>`.
//
// `Object` conforms to no interface (§14.2 rules 1 and 5; §8.1; stdlib §9), so
// the type argument is REFUSED.
//
// The diagnostic lands at the type annotation (line 6, column 12).
constexpr const char* kIssueRepro = R"(module M;
public class C<T> where T: IEnumerable<int>
end C;
public class Program
  public static method Main(): int
    var c: C<Object>? := null;
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)";

// The type-argument CALL site alone: the issue's repro with the class naming
// removed, so the row pins the reader that judges a type ARGUMENT at a CALL.
//
// The diagnostic lands at the call (line 10, column 23).
constexpr const char* kCallSiteRepro = R"(module M;
public class W
  public static method Id<T>(a: T): T where T: IEnumerable<int>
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

// The OTHER heads of the declaration-less family: `IFormattable` (stdlib
// §2.18) and `IList<int>` (stdlib §4.1). The answer must not depend on which
// head the bound names — §14.2's rule asks the CANDIDATE, and `Object` is a
// candidate that conforms to nothing.
//
// The diagnostic lands at the type annotation (line 8, column 12) and at the
// second one (line 9, column 12).
constexpr const char* kOtherHeadsRepro = R"(module M;
public class A<T> where T: IFormattable
end A;
public class B<T> where T: IList<int>
end B;
public class Program
  public static method Main(): int
    var a: A<Object>? := null;
    var b: B<Object>? := null;
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)";

// The SERIALIZATION vocabulary — the two CAPABILITY interfaces of stdlib
// §2.14 (`ISerializable` / `IDeserializable`) — is part of the same
// declaration-less family, and `Object` conforms to neither.
//
// §14.2 *Interface conformance* rule 1 (v0.361) reads the CANDIDATE's own
// inheritance clause, and §8.1's `public class Object` lists NO interface —
// the only implicit conformance rule 1 grants is the `IDisposable` one (§28.2),
// and this is not that head. Rule 5 reads a primitive's standard-library
// declaration, and stdlib §9 declares NO `Object` record, so that declaration
// lists no interface either. stdlib §2.14 says the same from the other side:
// `ISerializable` / `IDeserializable` are "the capability interfaces a
// serializable type DECLARES" — a type opts in by LISTING them (§9.8), and
// `Object` lists neither.
//
// So the answer is the same one every other candidate gets at the same bound:
// a user class that lists nothing is REFUSED there, and so is `Object`.
//
// The diagnostic lands at the type annotation (line 8, column 12) and at the
// second one (line 9, column 12).
constexpr const char* kSerializationHeadsRepro = R"(module M;
public class S<T> where T: ISerializable
end S;
public class D<T> where T: IDeserializable
end D;
public class Program
  public static method Main(): int
    var s: S<Object>? := null;
    var d: D<Object>? := null;
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)";

// The type-argument CALL site at the same head: `W.Ser<Object>(x)` at
// `where T: ISerializable` does not satisfy the constraint either — §14.1
// (*Instantiation and its site*) requires the two §14.2 sites to agree.
//
// The diagnostic lands at the call (line 10, column 23).
constexpr const char* kSerializationCallSiteRepro = R"(module M;
public class W
  public static method Ser<T>(a: T): T where T: ISerializable
    return a;
  end Ser;
end W;
public class Program
  public static method Main(): int
    var x: Object := 1;
    Console.WriteLine(W.Ser<Object>(x));
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Type-parameter bounds* form at the same head: the bound names
// another type PARAMETER (`where T: U`) and `U` is substituted by
// `ISerializable` at the call.
//
// The diagnostic lands at the call (line 10, column 23).
constexpr const char* kSerializationTypeParamBoundRepro = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main(): int
    var x: Object := 1;
    Console.WriteLine(H.F<Object, ISerializable>(x));
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Type-parameter bounds* form — the bound names another type
// PARAMETER (`where T: U`) and `U` is substituted by a declaration-less
// built-in interface at the call. §14.2: "a substitution S ... satisfies
// `where T: U` exactly when S is non-nullable and is a subtype of the
// substitution for U — identical, a subclass, or an interface conformance" —
// `Object` is none of them, so the call is REFUSED.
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
    Console.WriteLine(H.F<Object, IEnumerable<int>>(x));
    return 0;
  end Main;
end Program;
)";

// The ADMITTING TWIN of row 1: the SAME bound, an argument that DOES conform
// — `Array<int>`, whose standard-library declaration is `public class
// Array<T>: IList<T>, ICollectionLiteralTarget<Array<T>, T>` (stdlib §4.4),
// and `IList<T>` extends `IEnumerable<T>` (stdlib §4.1) — so §14.2 rule 1
// admits it.
//
// 200 iterations, so a per-iteration leak cannot hide under the sanitizer's
// noise; the stdout and the exit code are asserted (the control's whole point:
// the fix narrows the §14.2 reader, it does not stop a satisfied bound from
// admitting its argument).
constexpr const char* kAdmittingTwin = R"(module M;
public class C<T> where T: IEnumerable<int>
end C;
public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var a: Array<int> := [1, 2, 3];
      var c: C<Array<int>>? := null;
      total := total + 1;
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

constexpr const char* kEnumerableViolation =
    "type argument `Object` does not satisfy the constraint `where T: "
    "IEnumerable<int>` (§14.2)";

constexpr const char* kSerializableViolation =
    "type argument `Object` does not satisfy the constraint `where T: "
    "ISerializable` (§14.2)";

constexpr const char* kDeserializableViolation =
    "type argument `Object` does not satisfy the constraint `where T: "
    "IDeserializable` (§14.2)";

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
// Row 1 — the issue's repro, VERBATIM: `C<Object>` does not satisfy
// `where T: IEnumerable<int>`.
//
// Before the fix: the program COMPILED with no diagnostic at all.
//
// The diagnostic lands at the type annotation (line 6, column 12).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           issue_repro_refuses_object_at_the_type_naming_site) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kEnumerableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":6:12: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 2 — the type-argument CALL site alone: `W.Id<Object>(x)` does not
// satisfy `where T: IEnumerable<int>`.
//
// Before the fix: the program COMPILED with no diagnostic at all.
//
// The diagnostic lands at the call (line 10, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           issue_repro_refuses_object_at_the_type_argument_call_site) {
    const JitResult r = runAot(kCallSiteRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kEnumerableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 3 — the OTHER heads of the declaration-less family: `IFormattable` and
// `IList<int>` refuse `Object` as well. The answer must not depend on which
// head the bound names.
//
// Before the fix: the program COMPILED with no diagnostic at all.
//
// The diagnostics land at the two type annotations (lines 6 and 7, column 12).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           the_other_declaration_less_heads_refuse_object_too) {
    const JitResult r = runAot(kOtherHeadsRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r,
            "type argument `Object` does not satisfy the constraint `where T: "
            "IFormattable` (§14.2)"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r,
            "type argument `Object` does not satisfy the constraint `where T: "
            "IList<int>` (§14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 2);
}

// ---------------------------------------------------------------------------
// Row 4 — the §14.2 *Type-parameter bounds* form: the bound names another
// type parameter and `U` is substituted by a declaration-less built-in
// interface at the call. `Object` is neither a subtype of the substitution nor
// a type conforming to it, so the call is REFUSED.
//
// Before the fix: the program COMPILED with no diagnostic at all.
//
// The diagnostic lands at the call (line 10, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           the_type_parameter_bound_form_is_refused_the_same_way) {
    const JitResult r = runAot(kTypeParamBoundRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kEnumerableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 5 — the DISPOSAL FAMILY is the one place `Object` still CONFORMS: §14.2
// rule 1's implicit clause admits every CLASS to `IDisposable` (§28.2; stdlib
// §2.10), and `Object` is a class (§8.1). This is #10596's question, and this
// row is its admitting twin here — the fix must not over-refuse.
//
// Green on the BASE and on this tip (a spec sentence decides its verdict), so
// it is a CORPUS case, not a gtest row (lane contract §7); it is harvested
// into the conformance corpus from this lane's probe directory
// (`corpus-candidates/`).
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Row 6 — the named BOUNDARY CONTROL (the admitting twin of rows 1 and 2):
// `C<Array<int>>` at the SAME bound is still admitted, over 200 iterations.
//
// Green on the BASE and on this tip: stdlib §4.4's own declaration decides
// its verdict ("`public class Array<T>: IList<T>, …`", and stdlib §4.1's
// `IList<T>` extends `IEnumerable<T>`), and the leak check it expresses is
// one a corpus case cannot.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           a_conforming_argument_at_the_same_bound_is_admitted) {
    const JitResult r = runAot(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// ---------------------------------------------------------------------------
// Row 7 — the same control under the ASan leg: the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           the_admitting_twin_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Row 8 — the SERIALIZATION vocabulary is part of the same declaration-less
// family, and `Object` conforms to neither capability interface.
//
// §14.2 *Interface conformance* rule 1 (v0.361) reads the CANDIDATE's own
// inheritance clause — §8.1's `public class Object` lists NO interface, and
// the only implicit conformance rule 1 grants is the `IDisposable` one (§28.2).
// Rule 5 reads a primitive's standard-library declaration, and stdlib §9
// declares NO `Object` record, so that declaration lists no interface either.
// stdlib §2.14 says the same from the other side: `ISerializable` /
// `IDeserializable` are "the capability interfaces a serializable type
// DECLARES", so a type opts in by LISTING them (§9.8) — and `Object` lists
// neither.
//
// Before the fix: the program COMPILED with no diagnostic at all.
//
// The diagnostics land at the two type annotations (lines 8 and 9, column 12).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           the_serialization_heads_refuse_object_too) {
    const JitResult r = runAot(kSerializationHeadsRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kSerializableViolation));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kDeserializableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:12: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:12: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 2);
}

// ---------------------------------------------------------------------------
// Row 9 — the type-argument CALL site at the same head: §14.1
// (*Instantiation and its site*) requires the two §14.2 sites to AGREE about a
// candidate, so `W.Ser<Object>(x)` at `where T: ISerializable` is REFUSED
// exactly as the naming site refuses it.
//
// Before the fix: the program COMPILED with no diagnostic at all.
//
// The diagnostic lands at the call (line 10, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           the_serialization_head_refuses_object_at_the_call_site_too) {
    const JitResult r = runAot(kSerializationCallSiteRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kSerializableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 10 — the §14.2 *Type-parameter bounds* form at the same head: the bound
// names another type PARAMETER (`where T: U`) and `U` is substituted by
// `ISerializable` at the call. §14.2: "a substitution S ... satisfies
// `where T: U` exactly when S is non-nullable and is a subtype of the
// substitution for U — identical, a subclass, or an interface conformance" —
// `Object` is none of them (it conforms to no interface at all), so the call
// is REFUSED.
//
// Before the fix: the program COMPILED with no diagnostic at all.
//
// The diagnostic lands at the call (line 10, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_decless_builtin_bound_10595,
           the_serialization_head_refuses_object_in_the_type_parameter_bound_form) {
    const JitResult r = runAot(kSerializationTypeParamBoundRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kSerializableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}
