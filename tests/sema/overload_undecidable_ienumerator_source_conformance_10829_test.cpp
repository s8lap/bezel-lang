// Sema — #10829 / §5.1, §14.2 rule 1, §22.6 stage 3, §12.9, stdlib §4.12
// (v0.363).
//
// THE DEFECT (the residual the #10798 commit body named and left open). An
// overload call whose applicability grid is UNDECIDABLE — the FIRST
// argument's own type is a generic instantiation, which the grid's
// `judgeable` predicate does not admit, so the grid judges NOTHING —
// ACCEPTED a non-conforming source at an `IEnumerator<T>` parameter.
//
// §10798's fix (2680bc0f8) taught the SHARED predicate
// `ExprTC::builtinGenericTargetUnreachable` to ask the ASSIGNMENT path's own
// conformance question (`userTypeImplementsBuiltinIface`) for a USER-DECLARED
// source, so that a user class which does not declare the interface is
// refused at an `IEnumerable<Animal>` parameter. But that question refuses to
// DECIDE a head whose conformance set the compiler does not model COMPLETELY
// — it answers "conforms", the conservative direction, for every other head
// (`builtinBorrowingCollectionFullyModeled`, the #1851 rationale). The
// modelled family carried `IEnumerable<T>` and NOT `IEnumerator<T>`, so at an
// `IEnumerator<T>` target the question always answered "conforms", the §5.1
// refusal could never fire, and the call was ACCEPTED.
//
// MEASURED on the base (`r30-c1` @ 2680bc0f8): the program below COMPILED
// with no diagnostic and printed `2` — the generic overload was taken.
//
// THE RULE. §5.1 (v0.363), *Reference conversions*, lists the implicit
// reference conversions, and the row that reaches an interface is "a type to
// an interface it IMPLEMENTS OR CONFORMS TO". §14.2 rule 1 decides the
// conformance: "T is a class that lists I (or any interface extending I) in
// its inheritance clause, that inherits from a class which conforms to I, or
// that conforms implicitly". So a user class reaches an `IEnumerator<T>`
// parameter only by DECLARING that interface.
//
// stdlib §4.12 declares the borrowing enumeration interfaces:
//
//     public interface IEnumerable<out T>
//     public interface IEnumerator<out T>: IDisposable
//
// so `IEnumerator<T>`'s COMPLETE declared interface closure is
// {IEnumerator<T>, IDisposable} — `IDisposable` is its only super-interface,
// and `IDisposable` is a root (stdlib §2.10). The compiler models both
// halves of that closure COMPLETELY, so the conformance question at this head
// is DECIDED rather than deferred.
//
// §22.6 stage 3 (v0.363), *Resolution pipeline*: a candidate is applicable
// iff EVERY argument is implicitly convertible to its (substituted)
// parameter, and "If no candidate is applicable at all … the call is a
// compile error with no candidates cited". So the pair is a §22.6 error.
//
// THE FIX. The modelled family (`builtinBorrowingCollectionFullyModeled`,
// src/sema/ExprTypecheck.cpp) now DERIVES the borrowing ENUMERATION head
// from the standard library's own declarations: a BORROWING iteration head
// whose disposal chain parent is the ROOT `IDisposable` — which, from
// stdlib §4.12, is exactly `IEnumerator`. One predicate, no new family.
//
// ORACLE. `runAot`. The rejection rows assert that the program is REJECTED at
// compile time, with the house's own §22.6 and §5.1 diagnostics at a real
// source location — and that no sanitizer report can name the program, which
// never ran. The boundary control is the ADMITTING side: a user class that
// DOES declare `IEnumerator<T>` and a BUILT-IN enumerator are still admitted,
// run, and are leak-free over a 200x loop with the ASan leg.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The program is REJECTED at compile time — it never runs — with the house's
// own no-applicable-overload diagnostic (§22.6) and the per-argument §5.1
// diagnostic that names the argument the call cannot reach.
void rejectedWithNoApplicableOverload(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no overload of `F` is applicable to these arguments; every "
           "candidate would require a conversion that §5.1 does not admit "
           "as implicit (§22.6)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument `p` to call to `F` has a type that is not "
           "implicitly convertible to the target type (§5.1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The program never ran, so no sanitizer report can name it.
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics())
        all += d.message + "\n";
    BEZEL_EXPECT_TRUE(all.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(all.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The element type the argument carries. §12.9 makes `Array` invariant in
// its element, so `Array<Animal>` reaches no `Array<string>` — which is what
// makes the applicability grid UNDECIDABLE (the grid's `judgeable` predicate
// admits a primitive, a unit and a resolved non-generic named type, and
// `Array<Animal>` is none of them).
const char* kClasses =
    "public class Animal "
    "  public Name: string; "
    "  public constructor(n: string) Name := n; end constructor; "
    "end Animal; ";

// The issue's repro, with the callee's body spelled by the caller. The FIRST
// argument is the undecidable one: `Array<Animal>` is a generic
// instantiation, so the grid judges NOTHING and the ladder is what decides.
std::string programWithCalleeBody(const char* calleeBody = "    return 2; ") {
    return "module M10829; " + std::string(kClasses) +
           "public static class Q "
           "  public static method F(xs: Array<string>, p: IEnumerator<Animal>): int "
           "    return 1; "
           "  end F; "
           "  public static method F<T>(xs: Array<T>, p: IEnumerator<Animal>): int " +
           std::string(calleeBody) +
           "  end F; "
           "end Q; "
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Animal> := [new Animal(\"a\")]; "
           "    var v: Animal := new Animal(\"b\"); "
           "    Console.WriteLine(Q.F(xs, v)); "
           "  end Main; "
           "end Program; ";
}

}  // namespace

// §5.1 / §14.2 rule 1 — a USER CLASS that does NOT declare `IEnumerator<T>`
// reaches no `IEnumerator<Animal>` parameter: §5.1's row that reaches an
// interface is "a type to an interface it implements or conforms to", and
// §14.2 rule 1 reads the class's OWN inheritance clause. The class here
// declares no interface at all.
//
// stdlib §4.12 declares `IEnumerator<out T>: IDisposable` — the head's
// complete declared interface closure is {IEnumerator<T>, IDisposable}, which
// the compiler models completely, so the conformance question at this head is
// DECIDED (not deferred) and the answer is "does not conform".
//
// MEASURED on the base (`r30-c1` @ 2680bc0f8): the program COMPILED with no
// diagnostic and printed `2`.
BEZEL_TEST(overload_undecidable_ienumerator_source_conformance_10829,
           user_class_at_ienumerator_param_rejected_spec_5_1) {
    JitResult r = runAot(programWithCalleeBody());
    rejectedWithNoApplicableOverload(r);
}

// §5.1 / §14.2 rule 1 — the same shape with the callee DRIVING the
// parameter. The object behind the parameter carries no interface table for
// that head, so the callee's `MoveNext()` dispatches on an object that is not
// an enumerator at all.
//
// MEASURED on the base (`r30-c1` @ 2680bc0f8): the program COMPILED and RAN
// (printed `2`, exit 0, no sanitizer report) — this row pins the REFUSAL of
// a conversion §5.1 does not admit, not a crash: whether the callee's
// dispatch faults depends on the callee, and the soundness hole is the
// acceptance itself.
BEZEL_TEST(overload_undecidable_ienumerator_source_conformance_10829,
           non_conforming_class_driven_in_callee_rejected_spec_5_1) {
    JitResult r = runAot(programWithCalleeBody(
        "    if p.MoveNext() then "
        "      Console.WriteLine(p.Current.Name); "
        "    end; "
        "    return 2; "));
    rejectedWithNoApplicableOverload(r);
}

// THE ASSIGNMENT PATH — the same pair, read by §5.1's own assignment
// question. §10798's fix made the assignment path and the overload path
// read ONE model (`ExprTC::builtinGenericTargetUnreachable`); this row pins
// that the `IEnumerator<T>` head is DECIDED by that model too, so the two
// paths cannot drift.
//
// MEASURED on the base (`r30-c1` @ 2680bc0f8): the program COMPILED with no
// diagnostic (and the value bound at the `IEnumerator<Animal>` target was an
// object that carries no enumerator table).
BEZEL_TEST(overload_undecidable_ienumerator_source_conformance_10829,
           assignment_of_non_conforming_class_to_ienumerator_rejected_spec_5_1) {
    JitResult r = runAot(
        "module M10829; " + std::string(kClasses) +
        "public class Program "
        "  public static method Main() "
        "    var v: Animal := new Animal(\"b\"); "
        "    var e: IEnumerator<Animal> := v; "
        "    Console.WriteLine(\"never\"); "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `e` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// THE ADMITTING SIDE — the boundary control.
//
// §14.2 rule 1: "T is a class that lists I (or any interface extending I) in
// its inheritance clause, THAT INHERITS FROM A CLASS WHICH CONFORMS TO I, or
// that conforms implicitly". So a user class that DECLARES `IEnumerator<T>`
// conforms to it and reaches the parameter; and a BUILT-IN enumerator — the
// `owned IEnumerator<T>` that `IEnumerable<T>.GetEnumerator()` returns
// (stdlib §4.12) — is the head itself.
//
// Both are admitted, RUN, and are leak-free over a 200x loop with the ASan
// leg.
//
// This row is GREEN on the base and on the fix; it is the suite's one
// boundary control, and it is the check a corpus case cannot express
// (`assertNoLeak` over a loop, with the ASan leg). It is RED under a
// plausible wrong fix — one that refuses EVERY user-class source (the
// blanket decline #10520 deliberately avoided), one that refuses a BUILT-IN
// enumerator at the head it is typed at, or one that models the head's
// conformance set as EMPTY (so the class that DECLARES it is refused too).
//
// 200 rounds x 2 calls x 2 = 800; 800 mod 251 = 47.
BEZEL_TEST(overload_undecidable_ienumerator_source_conformance_10829,
           conforming_class_and_builtin_enumerator_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module P10829;
public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;
public class MyEnum: IEnumerator<Animal>
  private owned _cur: Animal := new Animal("c");
  private _done: bool := false;
  public constructor() end constructor;
  public method MoveNext(): bool
    _done := true;
    return false;
  end MoveNext;
  public property Current: Animal => _cur;
end MyEnum;
public static class Q
  public static method F(xs: Array<string>, p: IEnumerator<Animal>): int
    return 1;
  end F;
  public static method F<T>(xs: Array<T>, p: IEnumerator<Animal>): int
    return 2;
  end F;
end Q;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      var xs: Array<Animal> := [new Animal("a")];
      var m: MyEnum := new MyEnum();
      using var e: IEnumerator<Animal> := xs.GetEnumerator();
      total := total + Q.F(xs, m);
      total := total + Q.F(xs, e);
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 47);
    BEZEL_EXPECT_EQ(r.stdoutText, "800\n");
    assertNoLeak(r);
}
