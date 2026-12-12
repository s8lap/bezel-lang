// fix #10596 (spec §14.2 *Interface conformance* rule 1, §8.1, §28.2, stdlib
// §2.10, v0.361): `Object` is REFUSED as the type argument of a USER generic
// bounded by `IDisposable` — a FALSE REJECTION of a legal program.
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
//     `Object` IS A CLASS.
//   * spec §14.2 (v0.361) *Interface conformance* rule 1: "T is a class that
//     lists I (or any interface extending I) in its inheritance clause, that
//     inherits from a class which conforms to I, or that conforms **implicitly**
//     — every class conforms to `IDisposable` without listing it" (§28.2).
//   * spec §14.2 (v0.361) *Worked example: `where T: IDisposable`*: "Every
//     class implicitly implements `IDisposable` (§28.2) and no record can
//     (§9.7), so under the conformance rule every non-nullable class type
//     conforms (rule 1) … `where T: IDisposable` therefore admits the same
//     *class* substitutions as `where T: class`."
//   * stdlib §2.10 (v0.361) states the bound as one: "The constraint `where T:
//     IDisposable` admits every class …, no records …, and the interfaces that
//     extend `IDisposable` directly or transitively — including
//     `IAsyncDisposable`, `IEnumerator<T>`, `IAsyncEnumerator<T>`."
//
// So `Object` — a class, and a non-nullable one — CONFORMS.
//
// THE DEFECT (issue #10596, MEASURED on r30-c1 = aa5c5e614).
//
// The compiler models `Object` as a PRIMITIVE lookup key (`PrimitiveType::Object`,
// sema/TypeRef.hpp — "§4 Object class — treated as a primitive lookup key"),
// and the §14.2 reader judged it BY THAT KIND: the arm that refuses "a
// PRIMITIVE argument against `IDisposable`/`IAsyncDisposable` — which only
// classes implement — can never conform" (§9.7) fired for `Object` too, at the
// type-NAMING site (`Resolver::checkOneConstraint`,
// src/sema/TypeResolution_Checks.cpp), at the type-argument CALL site
// (`ExprTC::checkMethodGenericConstraints`, src/sema/ExprTypecheck_Calls.cpp)
// and in the §14.2 *type-parameter bounds* reader
// (`bareBoundSubstitutionRejects`, same file).
//
// MEASURED on the base: `C<Object>` at `where T: IDisposable` was REFUSED —
// "type argument `Object` does not satisfy the constraint `where T:
// IDisposable` (§14.2)" — while a USER-DECLARED CLASS at the same bound was
// ADMITTED. The pair (class admitted, `Object` refused) was the defect: both
// are classes.
//
// THE FIX.
//
// The ONE shared declaration-less bound-adherence predicate
// (`candidateConformsToDeclLessBuiltinIface`, sema/TypeBoundConformance.hpp;
// defined in src/sema/TypeResolution_Checks.cpp) — the predicate the type
// NAMING site and the type-argument CALL site both read, so the two cannot
// drift — now answers for the `Object` candidate: §14.2 rule 1 admits it to
// `IDisposable` — that head ALONE. The arms that had judged `Object` as a
// primitive stop judging it AT THE `IDisposable` HEAD, and the §14.2
// *type-parameter bounds* reader reads the same answer.
//
// THE NARROWING (review rev-m156, REJECT of the first form of this fix). The
// first form admitted `Object` at the WHOLE built-in disposal family. Rule 1's
// implicit clause names `IDisposable` ALONE ("every class conforms to
// `IDisposable` without listing it", §28.2): nothing in the spec gives a class
// implicit conformance to `IAsyncDisposable`, `IEnumerator<T>`,
// `IAsyncEnumerator<T>` or the `IOwning*` heads — rule 1 requires the class to
// LIST such an interface, and `Object` (§8.1) lists none. The stdlib §2.10
// sentence about those heads says which INTERFACES a `where T: IDisposable`
// bound admits (rule 3), not which classes conform to `where T: IAsyncDisposable`.
// The base REFUSED `Object` at those nine heads and that refusal is correct, so
// the first form's flip to ADMITTED was a silent acceptance; row 3 pins the
// refusal.
//
// A NULLABLE `Object?` is still refused: a nullable type argument satisfies
// NO type bound (§14.2 case 2). The rows below pin that too.
//
// ORACLE NOTE. The program is COMPILED and RUN by every row here — the point
// of the issue is that a legal program is refused, so the rows assert that it
// RUNS, with its stdout and its exit code asserted. Row 5 is the ASan leg:
// the generated code is instrumented and run under AddressSanitizer /
// LeakSanitizer over 200 iterations, so a per-call leak cannot hide under the
// sanitizer's noise.
//
// The rows that pin the SURROUNDING verdicts — a RECORD and a PRIMITIVE are
// still refused at `where T: IDisposable` (§9.7), a USER CLASS is still
// admitted — are GREEN on the base and on this tip, so they are NOT gtest rows
// (lane contract §7): they are harvested into the conformance corpus from this
// lane's probe directory (`corpus-candidates/`).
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
// is bounded by `IDisposable`.
//
// `Object` is a class (§8.1), so rule 1 admits it to the built-in DISPOSAL
// FAMILY implicitly (§28.2; stdlib §2.10) and the type argument is ADMITTED.
constexpr const char* kIssueRepro = R"(module M;
public class C<T> where T: IDisposable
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
constexpr const char* kCallSiteRepro = R"(module M;
public class W
  public static method Id<T>(a: T): T where T: IDisposable
    return a;
  end Id;
end W;
public class Program
  public static method Main(): int
    var x: Object := 1;
    Console.WriteLine(W.Id<Object>(x));
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)";

// The REST of the built-in disposal family (see row 3): nine heads at the
// type-NAMING site, two at the CALL site, one in the *type-parameter bounds*
// form. Each must stay REFUSED for `Object`.
constexpr const char* kRestOfFamilyRepro = R"(module M;
public class K
end K;
public class A1<T> where T: IAsyncDisposable
end A1;
public class A2<T> where T: IEnumerator<int>
end A2;
public class A3<T> where T: IAsyncEnumerator<int>
end A3;
public class A4<T> where T: IOwningEnumerator<K>
end A4;
public class A5<T> where T: IOwningList<K>
end A5;
public class A6<T> where T: IOwningCollection<K>
end A6;
public class A7<T> where T: IOwningEnumerable<K>
end A7;
public class A8<T> where T: IOwningAsyncEnumerable<K>
end A8;
public class A9<T> where T: IOwningAsyncEnumerator<K>
end A9;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
  public static method G1<T>(a: T): int where T: IAsyncDisposable
    return 1;
  end G1;
  public static method G2<T>(a: T): int where T: IEnumerator<int>
    return 1;
  end G2;
end H;
public class Program
  public static method Main(): int
    var a1: A1<Object>? := null;
    var a2: A2<Object>? := null;
    var a3: A3<Object>? := null;
    var a4: A4<Object>? := null;
    var a5: A5<Object>? := null;
    var a6: A6<Object>? := null;
    var a7: A7<Object>? := null;
    var a8: A8<Object>? := null;
    var a9: A9<Object>? := null;
    var x: Object := 1;
    Console.WriteLine(H.G1<Object>(x));
    Console.WriteLine(H.G2<Object>(x));
    Console.WriteLine(H.F<Object, IAsyncDisposable>(x));
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Type-parameter bounds* form — the bound names another type
// PARAMETER (`where T: U`) and `U` is substituted by `IDisposable` at the
// call. §14.2: "a substitution S ... satisfies `where T: U` exactly when S is
// non-nullable and is a subtype of the substitution for U — identical, a
// subclass, or an interface conformance" — `Object` IS an interface
// conformance of `IDisposable`, so the call is ADMITTED.
constexpr const char* kTypeParamBoundRepro = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main(): int
    var x: Object := 1;
    Console.WriteLine(H.F<Object, IDisposable>(x));
    return 0;
  end Main;
end Program;
)";

// The ASan leg's program: the admitted generic, exercised 200 times, so a
// per-iteration leak cannot hide under the sanitizer's noise. The stdout and
// the exit code are asserted. Each iteration really INSTANTIATES the generic at
// `Object` (`new C<Object>()`): a bare `var c: C<Object>? := null;` names the
// type but constructs nothing, so it would exercise no instantiation.
constexpr const char* kLoopRepro = R"(module M;
public class C<T> where T: IDisposable
  public method Use(t: T): int
    return 1;
  end Use;
end C;
public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var c := new C<Object>();
      var o: Object := i;
      total := total + c.Use(o);
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Constraints* diagnostic.
constexpr const char* kConstraint = "does not satisfy the constraint";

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
// Row 1 — the issue's repro, VERBATIM: `C<Object>` at `where T: IDisposable`
// is ADMITTED.
//
// Before the fix: the program was REFUSED at compile time — "type argument
// `Object` does not satisfy the constraint `where T: IDisposable` (§14.2)" —
// so it never ran.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_disposal_family_bound_10596,
           issue_repro_admits_object_at_the_type_naming_site) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// ---------------------------------------------------------------------------
// Row 2 — the type-argument CALL site alone: `W.Id<Object>(o)` at
// `where T: IDisposable` is ADMITTED.
//
// Before the fix: the call was REFUSED — "type argument `Object` does not
// satisfy the constraint `where T: IDisposable` (§14.2)".
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_disposal_family_bound_10596,
           issue_repro_admits_object_at_the_type_argument_call_site) {
    const JitResult r = runAot(kCallSiteRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\nok\n");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// ---------------------------------------------------------------------------
// Row 3 — the REST of the built-in disposal family stays REFUSED for `Object`:
// §14.2 rule 1's implicit clause names `IDisposable` ALONE, and `Object` (§8.1)
// lists no interface, so it conforms to none of `IAsyncDisposable`,
// `IEnumerator<T>`, `IAsyncEnumerator<T>` nor the six `IOwning*` heads. One
// program reads all three §14.2 arms that exempt `Object` at `IDisposable`:
// the type-NAMING site (all nine heads), the type-argument CALL site and the
// §14.2 *type-parameter bounds* form.
//
// GREEN on the BASE r30-c1 (which refuses `Object` there, correctly) and RED on
// the first form of #10596 (c880c23ed), which admitted all of them: this is
// the boundary control of the narrowing (lane contract §7: one of at most two
// in this suite), red under that plausible wrong fix.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_disposal_family_bound_10596,
           the_rest_of_the_disposal_family_refuses_object) {
    const JitResult r = runAot(kRestOfFamilyRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // 9 naming-site + 2 call-site + 1 type-parameter-bound diagnostics.
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 12);
    for (const char* head :
         {"IAsyncDisposable", "IEnumerator<int>", "IAsyncEnumerator<int>",
          "IOwningEnumerator<K>", "IOwningList<K>", "IOwningCollection<K>",
          "IOwningEnumerable<K>", "IOwningAsyncEnumerable<K>",
          "IOwningAsyncEnumerator<K>"}) {
        const std::string want = std::string("type argument `Object` does not "
                                             "satisfy the constraint `where T: ") +
                                 head + "` (§14.2)";
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, want.c_str()));
    }
    // the call site and the type-parameter-bound form
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":45:23: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":46:23: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":47:23: "));
}

// ---------------------------------------------------------------------------
// Row 4 — the §14.2 *Type-parameter bounds* form: `H.F<Object, IDisposable>(x)`
// against `where T: U` is ADMITTED — `Object` is an interface conformance of
// the substitution, and §14.2 admits "a type conforming to an interface
// substitution".
//
// Before the fix: the call was REFUSED — "type argument `Object` does not
// satisfy the constraint `where T: U` (§14.2)".
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_disposal_family_bound_10596,
           the_type_parameter_bound_form_admits_object) {
    const JitResult r = runAot(kTypeParamBoundRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// ---------------------------------------------------------------------------
// Row 5 — the ASan leg: the admitted generic, 200 iterations, under
// AddressSanitizer / LeakSanitizer.
//
// Green on the base and on this tip for the LEAK check itself; what the row
// pins is that the program COMPILES AND RUNS (on the base it is refused, so
// the row is RED there) and that the admitted instantiation leaks nothing.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_arg_object_disposal_family_bound_10596,
           the_admitted_program_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kLoopRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Row 6 — a NULLABLE `Object?` at the same bound is still REFUSED: a
// nullable type argument satisfies NO type bound (§14.2 case 2, #10107). The
// fix admits the CLASS, not a nullable form of it.
//
// This row is GREEN on the base and on this tip (the base refuses it for a
// different — also correct — reason: a primitive can never conform to the
// disposal family), so it is a CORPUS case, not a gtest row (lane contract
// §7); it is harvested into the conformance corpus from this lane's probe
// directory (`corpus-candidates/`).
// ---------------------------------------------------------------------------
