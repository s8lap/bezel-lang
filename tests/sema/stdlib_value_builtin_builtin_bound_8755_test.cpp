// fix #8755 (spec §14.2 *Interface conformance* rules 2 and 5, stdlib §2.5 /
// §2.6, v0.361): a STDLIB VALUE BUILTIN as a type argument against a
// BUILT-IN interface bound is judged by NOTHING — it is ADMITTED silently.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.5 (v0.361) declares the temporal value records
//       public record DateTime: IComparable<DateTime>, IEquatable<DateTime>
//       public record TimeSpan: IComparable<TimeSpan>, IEquatable<TimeSpan>
//       public record DateOnly: IComparable<DateOnly>, IEquatable<DateOnly>
//       public record TimeOnly: IComparable<TimeOnly>, IEquatable<TimeOnly>
//     and stdlib §2.6 (v0.361) declares
//       public record Guid: IComparable<Guid>, IEquatable<Guid>
//     ⇒ each of the five CONFORMS to `IComparable<Self>` / `IEquatable<Self>`
//     BY DECLARATION — and to nothing else. stdlib §2.8 (line 556): "The
//     stdlib's primitives and `string` conform to `IComparable<T>`/
//     `IEquatable<T>` at their own type only ... both interfaces are
//     invariant"; §2.9 (line 567) the same for the equality pair.
//
//   * spec §14.2 (v0.361) *Interface conformance* — "For an interface I and a
//     candidate type T, T conforms to I exactly when one of the following
//     holds": rule 2 admits "T is a record that lists I (or any interface
//     extending I) in its inheritance clause and declares matching members",
//     and rule 5 reads the SAME standard-library declaration for a primitive
//     ("stdlib §9 declares that type in record syntax, so `int` conforms to
//     `IComparable<int>` ... exactly as clause 2 reads for records"). The
//     stdlib value builtins are RECORDS in that same sense, so rule 2 is
//     their conformance source.
//
//   * spec §14.1 (v0.361) *Instantiation and its site*: "Wherever a rule of
//     this specification fires at the instantiation site ... this section's
//     constraint checks (§14.2) ... it fires at every such site" — so the
//     constraint is checked at the type NAMING and at the type-argument CALL.
//
// THE DEFECT (issue #8755, MEASURED on r30-c1 = 6c537eb2b).
//
// Two sites DEFER a DECLARATION-LESS type argument at a BUILT-IN bound: the
// type NAMING site (`Resolver::checkOneConstraint`'s `!arg->declaration` arm,
// src/sema/TypeResolution_Checks.cpp) and the type-argument CALL site
// (`ExprTC::checkMethodGenericConstraints`'s `!argDecl` arm,
// src/sema/ExprTypecheck_Calls.cpp). A stdlib value builtin reaches both in
// that shape, and #8578's arm inside the §14.2 walk (`argSatisfiesTypeBound`)
// — which answers exactly this question — needs the candidate's DECLARATION
// to run. So the question was never asked.
//
// The INFERRED call site already answers it (the argument's static type
// carries the compiler-intrinsic symbol), which is why the INFERRED shape of
// the issue's repro is refused and the EXPLICIT one is not.
//
// MEASURED on the base (r30-c1, 6c537eb2b) — every program below COMPILED
// with NO diagnostic:
//
//   * `new C<DateTime>().Z<TimeSpan>(TimeSpan.FromTicks(1))` at
//     `method Z<S>(a: S): int where S: IComparable<Y>` (the issue's repro);
//   * `Repo<TimeSpan>` at `where T: IComparable<DateTime>` (the naming site);
//   * `Helpers.Repo<TimeSpan>()` at `where T: IComparable<DateTime>` (the
//     call site);
//   * `Repo<Guid>` at `where T: IEquatable<DateTime>`;
//   * `Repo<CancellationToken>` at `where T: IComparable<CancellationToken>`
//     — `CancellationToken` (stdlib §6.1) declares NO interface at all.
//
// ROWS (each RED on the base: the base ADMITS the program):
//   Row 1 — the issue's repro, at the type-argument CALL site.
//   Row 2 — the TYPE-NAMING site.
//   Row 3 — the type-argument CALL site, read through a static method.
//   Row 4 — the OTHER of the two declared conformances (`IEquatable`), and a
//           second stdlib value builtin (`Guid`).
//   Row 5 — a stdlib value builtin that DECLARES NO interface
//           (`CancellationToken`, stdlib §6.1).
//   Row 6 — the issue's repro at an OPEN receiver (`C<T>` with `T` in
//           scope), the shape #8741 settled.
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10156's and
// #8578's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green
// row here is a row whose program was REJECTED.
//
// The ADMITTING shapes — a stdlib value builtin at the instantiation its own
// standard-library declaration names (`IComparable<TimeSpan>` for a
// `TimeSpan`), and the SELF bound (`where T: IComparable<T>`, where the
// constraint's own parameter is substituted by the candidate) — are
// base-green, so they are conformance-corpus CANDIDATES, not gtest rows
// (lane contract §7).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The house §14.2 constraint diagnostic, spelled once.
constexpr const char* kConstraintViolation =
    "does not satisfy the constraint `where T: IComparable<DateTime>` (\xC2\xA7" "14.2)";

// The same diagnostic for the issue's repro, whose constrained parameter is
// named `S` (the method's own type parameter).
constexpr const char* kConstraintViolationS =
    "does not satisfy the constraint `where S: IComparable<DateTime>` (\xC2\xA7" "14.2)";

// The same diagnostic at an OPEN receiver: the receiver's class argument
// is a type parameter in scope, so the bound's instantiation is
// `IComparable<T>` (fix #10454).
constexpr const char* kConstraintViolationSOpen =
    "does not satisfy the constraint `where S: IComparable<T>` (\xC2\xA7" "14.2)";

// The same diagnostic for the stdlib value builtin that DECLARES NO
// interface: the bound names `IComparable<CancellationToken>` (fix #10454).
constexpr const char* kConstraintViolationCancellation =
    "does not satisfy the constraint `where T: IComparable<CancellationToken>` (\xC2\xA7" "14.2)";

constexpr const char* kEquatableViolation =
    "does not satisfy the constraint `where T: IEquatable<DateTime>` (\xC2\xA7" "14.2)";

// The issue's repro, verbatim in shape (the class-parameter bound `where S:
// IComparable<Y>` and the EXPLICIT type argument `TimeSpan` at a
// `C<DateTime>` receiver). The class-parameter bound is the point: the
// receiver's class argument is what the bound reads, so `TimeSpan` is asked
// to conform to `IComparable<DateTime>` — and it does not (stdlib §2.5).
constexpr const char* kIssueRepro = R"(module M;
public class C<Y>
  public method Z<S>(a: S): int where S: IComparable<Y>
    return 1;
  end Z;
end C;
public class Program
  public static method Main()
    var c := new C<DateTime>();
    var r := c.Z<TimeSpan>(TimeSpan.FromTicks(1));
    Console.WriteLine("ok");
  end Main;
end Program;
)";

// The same question at the TYPE-NAMING site: `Repo<TimeSpan>` at
// `where T: IComparable<DateTime>`.
constexpr const char* kNamingSite = R"(module M;
public class Repo<T> where T: IComparable<DateTime>
end Repo;
public class Use
  private _r: Repo<TimeSpan>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)";

// The same question at the type-argument CALL site of a STATIC method.
constexpr const char* kCallSite = R"(module M;
public class Helpers
  public static method Repo<T>(): int where T: IComparable<DateTime>
    return 1;
  end Repo;
end Helpers;
public class Program
  public static method Main()
    var a := Helpers.Repo<TimeSpan>();
    Console.WriteLine("ok");
  end Main;
end Program;
)";

// The OTHER of the two declared conformances (`IEquatable`), and the second
// stdlib value builtin (`Guid`, stdlib §2.6): `Guid` conforms to
// `IEquatable<Guid>`, not to `IEquatable<DateTime>`.
constexpr const char* kEquatableSite = R"(module M;
public class Repo<T> where T: IEquatable<DateTime>
end Repo;
public class Use
  private _r: Repo<Guid>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)";

// A stdlib value builtin that DECLARES NO interface at all:
// stdlib §6.1 declares `public record CancellationToken` with an empty
// inheritance clause, so §14.2 rule 2 does not hold for it and it conforms
// to no interface — `IComparable<CancellationToken>` included.
constexpr const char* kUndeclaredBuiltin = R"(module M;
public class Repo<T> where T: IComparable<CancellationToken>
end Repo;
public class Use
  private _r: Repo<CancellationToken>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)";

// The issue's repro at an OPEN receiver: the receiver's class argument is a
// TYPE PARAMETER IN SCOPE, so the bound's instantiation (`IComparable<T>`) is
// not a decided type. #8741 (v0.359) settled that the constraint is checked at
// THAT instantiation, so the candidate is judged against `IComparable<T>` — and
// `TimeSpan` conforms to `IComparable<TimeSpan>` only (stdlib §2.5). The
// PRIMITIVE argument at the same shape is refused by the compiler's own arm
// (`openClassArgMarked`), so the two kinds must agree.
constexpr const char* kOpenReceiver = R"(module M;
public class C<Y>
  public method Z<S>(a: S): int where S: IComparable<Y>
    return 1;
  end Z;
end C;
public class Helper
  public static method Run<T>(v: T): int
    var c := new C<T>();
    var r := c.Z<TimeSpan>(TimeSpan.FromTicks(1));
    return r;
  end Run;
end Helper;
public class Program
  public static method Main()
    var r := Helper.Run<int>(1);
    Console.WriteLine("ok");
  end Main;
end Program;
)";

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — the issue's repro, at the type-argument CALL site.
//
// Before the fix: the program COMPILED (the call site deferred the
// declaration-less argument).
//
// The diagnostic lands at the call (line 10, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(stdlib_value_builtin_builtin_bound_8755,
           issue_repro_refuses_a_stdlib_value_builtin_at_a_builtin_bound) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `TimeSpan` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolationS));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 2 — the TYPE-NAMING site: `Repo<TimeSpan>` at
// `where T: IComparable<DateTime>`.
//
// Before the fix: the program COMPILED (the naming site deferred the
// declaration-less argument).
//
// The diagnostic lands at the naming (line 5, column 15).
// ---------------------------------------------------------------------------
BEZEL_TEST(stdlib_value_builtin_builtin_bound_8755,
           type_naming_site_refuses_a_stdlib_value_builtin) {
    auto r = runAot(kNamingSite);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `TimeSpan` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 3 — the type-argument CALL site read through a static method:
// `Helpers.Repo<TimeSpan>()` at `where T: IComparable<DateTime>`.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the call (line 9, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(stdlib_value_builtin_builtin_bound_8755,
           call_site_refuses_a_stdlib_value_builtin) {
    auto r = runAot(kCallSite);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `TimeSpan` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 4 — the OTHER of the two declared conformances (`IEquatable`) and the
// second stdlib value builtin (`Guid`, stdlib §2.6): `Guid` conforms to
// `IEquatable<Guid>`, not to `IEquatable<DateTime>`.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the naming (line 5, column 15).
// ---------------------------------------------------------------------------
BEZEL_TEST(stdlib_value_builtin_builtin_bound_8755,
           a_value_builtin_is_refused_at_the_equality_pair_it_does_not_declare) {
    auto r = runAot(kEquatableSite);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Guid` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kEquatableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 5 — a stdlib value builtin that DECLARES NO interface: stdlib §6.1
// declares `public record CancellationToken` with an empty inheritance
// clause, so §14.2 rule 2 does not hold for it and it conforms to no
// interface — `IComparable<CancellationToken>` included.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the naming (line 5, column 15).
// ---------------------------------------------------------------------------
BEZEL_TEST(stdlib_value_builtin_builtin_bound_8755,
           a_value_builtin_that_declares_no_interface_is_refused) {
    auto r = runAot(kUndeclaredBuiltin);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `CancellationToken` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolationCancellation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 6 — the issue's repro at an OPEN receiver: the receiver's class argument
// is a TYPE PARAMETER IN SCOPE, so the bound's instantiation (`IComparable<T>`)
// is not a decided type.
//
// #8741 (v0.359) settled that the constraint is checked at THAT
// instantiation — the substituted leaf is marked concrete and compared by what
// it names — so the candidate is judged against `IComparable<T>`, and
// `TimeSpan` conforms to `IComparable<TimeSpan>` only (stdlib §2.5). The
// PRIMITIVE argument at the same shape is refused by the compiler's own arm
// (`openClassArgMarked`), so the two kinds must agree.
//
// Before the fix: the program COMPILED (the stdlib value builtin bypassed
// #8741's rule, because #8578's arm read the marked leaf with the looser
// "any open marker" test).
//
// The diagnostic lands at the call (line 10, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(stdlib_value_builtin_builtin_bound_8755,
           open_receiver_refuses_a_stdlib_value_builtin) {
    auto r = runAot(kOpenReceiver);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `TimeSpan` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolationSOpen));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
