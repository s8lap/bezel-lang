// Sema — #10798 / §5.1, §14.2 rule 1, §22.6 stage 3, §12.9 (v0.363).
//
// THE DEFECT (the residual of #10520). An overload call whose applicability
// grid is UNDECIDABLE (the FIRST argument's own type is a generic
// instantiation, which the grid's `judgeable` predicate does not admit, so the
// grid judges NOTHING) silently ACCEPTED an argument at a
// GENERIC-INSTANTIATION INTERFACE parameter that reaches NO candidate's
// signature. #10520's fix (f3f7e1802, `narrow #10520`) closed the PRIMITIVE
// half of that hole — a `string`, an `int`, a `double` … at an
// `IEnumerable<int>` parameter — and DELIBERATELY declined the USER-TYPE
// sources, because "a user type MAY implement the interface".
//
// That left three source shapes accepted where the compiler's own ASSIGNMENT
// path refuses them:
//
//   * a USER CLASS that does NOT declare the interface (`Animal` at an
//     `IEnumerable<Animal>` parameter),
//   * the `Object` ROOT (at an `IEnumerable<int>` parameter),
//   * a FUNCTION value (at an `IEnumerable<int>` parameter).
//
// The first is a MEMORY-SAFETY HOLE: the callee may ITERATE the parameter,
// and the object behind it carries no interface table for that head —
// MEASURED on the base this lane started from (`r30-c1` @ f3f7e1802): the
// program COMPILED and then SEGFAULTED (exit 139; under ASan, "SEGV on
// unknown address … in `Q$F$spec$Animal`").
//
// THE RULE. §5.1 (v0.363), *Reference conversions*, lists the implicit
// reference conversions, and the row that reaches an interface is "a type to
// an interface it IMPLEMENTS OR CONFORMS TO". §14.2 rule 1 decides the
// conformance: "T is a class that lists I (or any interface extending I) in
// its inheritance clause, that inherits from a class which conforms to I, or
// that conforms implicitly". So:
//
//   * a user class reaches a built-in generic interface head only by
//     DECLARING it (directly, or through a base that declares it) — and the
//     ASSIGNMENT path's OWN conformance check (`userTypeImplementsBuiltin-
//     Iface`, the #1935 arm — the walk over the source's transitive
//     declared-base closure) decides it;
//   * the `Object` root conforms to NOTHING but `IDisposable` (§8.1:
//     `public class Object` lists no interface; §28.2's implicit grant names
//     `IDisposable` alone);
//   * a function value is not a class and implements no interface at all
//     (§27.6: "A Function value is not implicitly convertible to a
//     non-Function type"; §5.1's reference conversions have no row whose
//     source is a function type).
//
// §22.6 stage 3 (v0.363), *Resolution pipeline*: a candidate is applicable
// iff EVERY argument is implicitly convertible to its (substituted)
// parameter, and "If no candidate is applicable at all … the call is a
// compile error with no candidates cited". So all three pairs are §22.6
// errors.
//
// THE FIX. The prior fix extracted §5.1's own refusal of a BUILT-IN GENERIC
// target into the SHARED predicate `ExprTC::builtinGenericTargetUnreachable`
// (src/sema/ExprTypecheck.cpp) and asked it from BOTH the assignment path
// and the overload path's applicability ladder. This fix EXTENDS that one
// predicate with the SOURCE shapes it did not decide — the user-declared
// source (by asking the assignment path's own conformance check), the
// `Object` root and the function value — so the two paths read ONE model and
// cannot drift. A pair the table refuses is a candidate CERTAINLY
// inapplicable, so the call with no applicable candidate is §22.6's error.
//
// ORACLE. `runAot`. The rejection rows assert that the program is REJECTED
// at compile time, with the house's own §22.6 and §5.1 diagnostics at a real
// source location — and that no sanitizer report can name the program, which
// never ran. The boundary control is the ADMITTING side: a user class that
// DOES declare the interface (directly, and through a base) and the §12.9
// twin (`Array<Animal>` at an `IEnumerable<Animal>` parameter) are still
// admitted, run, and are leak-free over a 200x loop with the ASan leg.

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

// The issue's repro, with the SECOND parameter's type and the second
// argument's type spelled by the caller. The FIRST argument is the
// undecidable one: `Array<Animal>` is a generic instantiation, so the grid
// judges NOTHING and the ladder is what decides.
std::string programWithSecondParam(const char* paramType,
                                    const char* secondArgDecl,
                                    const char* secondArg,
                                    const char* calleeBody = "    return 2; ") {
    return "module M10798; " + std::string(kClasses) +
           "public static class Q "
           "  public static method F(xs: Array<string>, p: " +
           std::string(paramType) + "): int "
           "    return 1; "
           "  end F; "
           "  public static method F<T>(xs: Array<T>, p: " +
           std::string(paramType) + "): int " +
           std::string(calleeBody) +
           "  end F; "
           "end Q; "
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Animal> := [new Animal(\"a\")]; " +
           std::string(secondArgDecl) +
           "    Console.WriteLine(Q.F(xs, " + std::string(secondArg) + ")); "
           "  end Main; "
           "end Program; ";
}

}  // namespace

// §5.1 / §14.2 rule 1 — a USER CLASS that does NOT declare the interface
// reaches no `IEnumerable<Animal>` parameter: §5.1's row that reaches an
// interface is "a type to an interface it implements or conforms to", and
// §14.2 rule 1 reads the class's OWN inheritance clause. The class here
// declares no interface at all.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2` — and ITERATING the parameter in the callee SEGFAULTED (exit
// 139; ASan: "SEGV on unknown address … in `Q$F$spec$Animal`"), because the
// object behind the parameter carries no interface table for that head.
BEZEL_TEST(overload_undecidable_user_source_conformance_10798,
           user_class_at_ienumerable_param_rejected_spec_5_1) {
    JitResult r = runAot(programWithSecondParam(
        "IEnumerable<Animal>", "    var v: Animal := new Animal(\"b\"); ",
        "v"));
    rejectedWithNoApplicableOverload(r);
}

// §5.1 / §14.2 rule 1 — the same shape with the callee ITERATING the
// parameter. This is the memory-safety shape: on the base the program
// compiled and the program then SEGFAULTED (exit 139) inside the callee.
//
// MEASURED on the base this lane started from: the program COMPILED (and
// crashed at run time).
BEZEL_TEST(overload_undecidable_user_source_conformance_10798,
           non_conforming_class_iterated_in_callee_rejected_spec_5_1) {
    JitResult r = runAot(programWithSecondParam(
        "IEnumerable<Animal>", "    var v: Animal := new Animal(\"b\"); ",
        "v",
        "    for var a in p do "
        "      Console.WriteLine(a.Name); "
        "    end; "));
    rejectedWithNoApplicableOverload(r);
}

// §5.1 / §8.1 — the `Object` ROOT at an `IEnumerable<int>` parameter.
// `Object` lists no interface (§8.1: `public class Object`), so it conforms
// to no collection interface, and §28.2's implicit grant names `IDisposable`
// alone.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2`.
BEZEL_TEST(overload_undecidable_user_source_conformance_10798,
           object_root_at_ienumerable_param_rejected_spec_5_1) {
    JitResult r = runAot(programWithSecondParam(
        "IEnumerable<int>", "    var v: Object := \"s\"; ", "v"));
    rejectedWithNoApplicableOverload(r);
}

// §5.1 / §27.6 — a FUNCTION value at an `IEnumerable<int>` parameter. A
// function value is not a class and implements no interface at all, and §5.1's
// reference conversions list no row whose source is a function type.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2`.
BEZEL_TEST(overload_undecidable_user_source_conformance_10798,
           lambda_at_ienumerable_param_rejected_spec_5_1) {
    JitResult r = runAot(programWithSecondParam(
        "IEnumerable<int>",
        "    var v: (int) -> int := lambda(x: int) => x; ", "v"));
    rejectedWithNoApplicableOverload(r);
}

// THE ADMITTING SIDE — the boundary control.
//
// §14.2 rule 1: "T is a class that lists I (or any interface extending I) in
// its inheritance clause, THAT INHERITS FROM A CLASS WHICH CONFORMS TO I, or
// that conforms implicitly". So a user class that DECLARES the built-in
// interface — directly (`Box`), or through a base that declares it
// (`DerivedBox: MidBox`) — conforms to it and reaches the parameter; and
// §12.9's variance makes the §12.9 twin — `Array<Animal>` at an
// `IEnumerable<Animal>` parameter — convert as well (§12.9: "Reference-typed
// T admits the full covariant chain").
//
// All three are admitted, RUN, and are leak-free over a 200x loop with the
// ASan leg.
//
// NOTE for a later editor: this control deliberately does NOT ITERATE the
// conforming class. Iterating a user class that returns a BUILT-IN
// collection's enumerator hits a SEPARATE, PRE-EXISTING defect (measured on
// this lane's tree: the iteration SEGFAULTS; ASan: "global-buffer-overflow"
// reading `itmap$Conf.Box` — reproducible on the ASSIGNMENT path with no
// overload involved). Adding a `for`-in over `b` here would fail on THAT
// defect, not on this one.
//
// This row is GREEN on the base and on the fix; it is the suite's one
// boundary control, and it is the check a corpus case cannot express
// (`assertNoLeak` over a loop, with the ASan leg). It is RED under a
// plausible wrong fix — one that refuses EVERY user-class source (the
// blanket decline #10520 deliberately avoided), one that reads only the
// class's OWN declaration and not its transitive base closure (`DerivedBox`),
// or one that refuses a built-in collection source at a built-in collection
// interface (the §12.9 twin).
//
// 200 rounds x 3 calls x 2 = 1200; 1200 mod 251 = 196.
BEZEL_TEST(overload_undecidable_user_source_conformance_10798,
           conforming_class_and_array_twin_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module P10798;
public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;
public class Box: IEnumerable<Animal>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<Animal>
    return new Array<Animal>(0).GetEnumerator();
  end GetEnumerator;
end Box;
public class MidBox: IEnumerable<Animal>
  public method GetEnumerator(): owned IEnumerator<Animal>
    return new Array<Animal>(0).GetEnumerator();
  end GetEnumerator;
end MidBox;
public class DerivedBox: MidBox
  public constructor() end constructor;
end DerivedBox;
public static class Q
  public static method F(xs: Array<string>, p: IEnumerable<Animal>): int
    return 1;
  end F;
  public static method F<T>(xs: Array<T>, p: IEnumerable<Animal>): int
    return 2;
  end F;
end Q;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      var xs: Array<Animal> := [new Animal("a")];
      var b: Box := new Box();
      var d: DerivedBox := new DerivedBox();
      var arr: Array<Animal> := [new Animal("b")];
      total := total + Q.F(xs, b);
      total := total + Q.F(xs, d);
      total := total + Q.F(xs, arr);
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 196);
    BEZEL_EXPECT_EQ(r.stdoutText, "1200\n");
    assertNoLeak(r);
}
