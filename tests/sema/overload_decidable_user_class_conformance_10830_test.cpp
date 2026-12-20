// Sema — #10830 / §5.1 "Reference conversions", §12.9, §14.2 rule 1, §22.6
// stage 3 (v0.363).
//
// THE DEFECT. §22.6 (v0.363), *Resolution pipeline* stage 3: "Applicability
// over the (substituted) signatures: parameter types under the implicit
// conversions (§5.1)" — a candidate is applicable iff EVERY argument is
// implicitly convertible to its (substituted) parameter — and §22.6: "If no
// candidate is applicable at all … the call is a compile error with no
// candidates cited".
//
// §5.1 (v0.363), *Reference conversions*, lists the row that reaches an
// interface: "a type to an interface it IMPLEMENTS OR CONFORMS TO" — "classes
// by declaration or inheritance (§11.2)". §14.2 *Interface conformance* rule 1
// decides that conformance: "T is a class that lists I (or any interface
// extending I) in its inheritance clause, that inherits from a class which
// conforms to I, or that conforms implicitly". §12.9 then decides the type
// ARGUMENT: "Reference-typed T admits the full covariant chain —
// `IEnumerable<Dog>` is assignable to `IEnumerable<Animal>`".
//
// The APPLICABILITY GRID decided the pair by its DECLARATIONS alone, so a
// DECIDABLE grid (every argument's own type one the grid's `judgeable`
// predicate admits) REFUSED a conversion the ASSIGNMENT path and the
// single-candidate path both admit. The issue's repro:
//
//     public class Box: IEnumerable<Animal>          // §14.2 rule 1: it DECLARES it
//     ...
//     public static method F(xs: Animal, p: IEnumerable<Animal>): int   // 1
//     public static method F<T>(xs: T, p: IEnumerable<Animal>): int       // 2
//     ...
//     var xs: Animal := new Animal("a");     // a RESOLVED non-generic named
//     var v: Box := new Box();               // type ⇒ the grid is DECIDABLE
//     Console.WriteLine(Q.F(xs, v));         // and it refused
//
// MEASURED on the base (r30-c1 @ 6714958fc): the call was REFUSED with
//
//     no overload of `F` is applicable to these arguments; every candidate
//     would require a conversion that §5.1 does not admit as implicit (§22.6)
//
// while the ASSIGNMENT path (`var a: IEnumerable<Animal> := v;`) and the
// single-candidate path (`G(p: IEnumerable<Animal>)`) admitted and RAN the very
// same conversion.
//
// THE ROOT CAUSE is a DISAGREEMENT between two readers of the same §5.1 row.
// The ASSIGNMENT path (`ExprTC::checkAssignable`, src/sema/ExprTypecheck.cpp)
// asks the house predicates `userTypeImplementsBuiltinIface` (§14.2 rule 1,
// the #1935 walk over the source's transitive declared-base closure) and
// `userTypeBuiltinInstantiationConverts` (§12.9, the #4892 variance check).
// The OVERLOAD path's classifier (`ExprTC::classifyArg` →
// `ExprTC::implicitlyConvertible`, src/sema/ExprTypecheck_Calls.cpp) modelled
// the BUILT-IN source (`string` → `IEnumerable<char>`, fix #10799) but had NO
// arm for a USER-DECLARED source at all.
//
// THE FIX. The two house predicates are now read through the SHARED model
// `ExprTC::userSourceConformsToGenericTarget` — asked by BOTH the assignment
// path and the overload grid — so the two paths read ONE model and cannot
// drift. The grid's admission is scoped to the REFERENCE source population
// (a class or an interface), whose conversion to an interface is the
// reference conversion §5.1's row names.
//
// ORACLE. `runAot` / `runAotChecked`. Each row asserts that the program
// COMPILES, RUNS, prints the right overload's answer and exits 0; the third
// row loops 200 times inside the program under the sanitizer, so a leak
// cannot hide under the noise.
//
// The base-green MUST-STILL-REFUSE twins (a class that does NOT declare the
// interface; a class that declares `IEnumerable<Animal>` at an `IList<Animal>`
// parameter; a class whose `IEnumerable<int>` element is value-typed) are in
// the lane's `corpus-candidates/` directory, because a program that is green
// on both arms is not a gtest row (lane contract §7).
//
// NOTE for a later editor: no row here ITERATES the parameter. Iterating a
// user class whose `GetEnumerator` returns a BUILT-IN collection's enumerator
// was a SEPARATE defect (#10862: the iteration SEGFAULTED on the ASSIGNMENT
// path and on the single-candidate path too, with no overload involved). It
// is fixed in codegen, and its rows — including this grid's admitted call
// with a callee that iterates the parameter — live in
// tests/codegen/user_ienumerable_delegating_enumerator_10862_test.cpp.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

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

// The program compiled, the sanitizer leg really ran (a toolchain SKIP fails
// the row instead of passing it silently), it exited normally with the
// program's own exit code and the exact expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void ranWithAnswer(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The DECIDABLE grid. The FIRST argument is `Animal` — a RESOLVED non-generic
// named type, which the applicability grid's `judgeable` predicate ADMITS —
// so the grid judges every cell and the call is DECIDABLE (the issue's
// distinguishing feature; the undecidable-grid twin has an `Array<Animal>`
// first argument, and is what fix #10798's rows cover).
//
// The SECOND parameter's type and the second argument's type are spelled by
// the caller, so one program shape covers the conforming class, the §12.9
// variance twin and the must-still-refuse shapes.
std::string decidableGridProgram(const char* paramType,
                                 const char* secondArgDecl,
                                 const char* secondArg,
                                 const char* boxElement) {
    return "module M10830; "
           "public class Animal "
           "  public Name: string; "
           "  public constructor(n: string) Name := n; end constructor; "
           "end Animal; "
           "public class Dog: Animal "
           "  public constructor(n: string) base(n); end constructor; "
           "end Dog; "
           "public class Box: IEnumerable<" +
           std::string(boxElement) + "> "
           "  public constructor() end constructor; "
           "  public method GetEnumerator(): owned IEnumerator<" +
           std::string(boxElement) + "> "
           "    return new Array<" + std::string(boxElement) +
           ">(0).GetEnumerator(); "
           "  end GetEnumerator; "
           "end Box; "
           "public static class Q "
           "  public static method F(xs: Animal, p: " +
           std::string(paramType) + "): int "
           "    return 1; "
           "  end F; "
           "  public static method F<T>(xs: T, p: " +
           std::string(paramType) + "): int "
           "    return 2; "
           "  end F; "
           "end Q; "
           "public class Program "
           "  public static method Main() "
           "    var xs: Animal := new Animal(\"a\"); " +
           std::string(secondArgDecl) +
           "    Console.WriteLine(Q.F(xs, " + std::string(secondArg) + ")); "
           "  end Main; "
           "end Program; ";
}

}  // namespace

// ===========================================================================
// THE REGRESSION ROW — the issue's own repro.
// ===========================================================================

// §5.1 "Reference conversions" (v0.363) — "a type to an interface it
// implements or conforms to" — with §14.2 *Interface conformance* rule 1:
// the class `Box` LISTS `IEnumerable<Animal>` in its inheritance clause, so it
// conforms to it, so §5.1 admits the conversion, so the candidate applies and
// the DECIDABLE grid admits the call.
//
// The answer is `1`: §22.6's non-generic tie-break selects
// `F(xs: Animal, p: IEnumerable<Animal>)` over `F<T>(xs: T, p:
// IEnumerable<Animal>)` (both grids are `[Exact, Convert]`).
//
// RED on the base (r30-c1 @ 6714958fc, with this fix reverted): the call was
// REFUSED with §22.6's "no overload of `F` is applicable to these arguments;
// every candidate would require a conversion that §5.1 does not admit as
// implicit (§22.6)" and the program never ran.
BEZEL_TEST(overload_decidable_user_class_conformance_10830,
           conforming_class_at_ienumerable_param_runs_spec_5_1) {
    JitResult r = runAot(decidableGridProgram(
        "IEnumerable<Animal>", "    var v: Box := new Box(); ", "v",
        "Animal"));
    ranWithAnswer(r, "1\n");
}

// ===========================================================================
// THE §12.9 TWIN — the same shape with a COVARIANT element.
// ===========================================================================

// §12.9 (v0.363), *Variance*: "Reference-typed T admits the full covariant
// chain — `IEnumerable<Dog>` is assignable to `IEnumerable<Animal>` and to
// `IEnumerable<Object>` because the underlying references compose without
// conversion". The class `Box` LISTS `IEnumerable<Dog>`, and `Dog` is a
// subclass of `Animal`, so the class reaches the `IEnumerable<Animal>`
// parameter at the covariant instantiation and §5.1 admits the conversion.
//
// The §12.9 twin of the row above: the two differ ONLY in the class's own
// declaration, so the verdict must follow the declaration.
//
// RED on the base: the call was REFUSED with §22.6's "no overload of `F` is
// applicable …" and the program never ran.
BEZEL_TEST(overload_decidable_user_class_conformance_10830,
           variance_twin_class_at_ienumerable_param_runs_spec_12_9) {
    JitResult r = runAot(decidableGridProgram(
        "IEnumerable<Animal>", "    var v: Box := new Box(); ", "v",
        "Dog"));
    ranWithAnswer(r, "1\n");
}

// ===========================================================================
// THE CONFORMING-THROUGH-A-USER-INTERFACE ROW — §14.2 rule 1's other clause.
// ===========================================================================

// §14.2 (v0.363), *Interface conformance* rule 1 admits a class that "lists I
// (or any interface EXTENDING I) in its inheritance clause". The class `Box`
// lists the USER interface `IBox`, and `IBox` extends the built-in
// `IEnumerable<Animal>` — so the conformance walk reaches the built-in head
// through the user interface, and §5.1's "a type to an interface it implements
// or conforms to" row admits the conversion.
//
// This is the OTHER half of the walk: the row above reaches the built-in head
// directly from the class's own declaration, this one reaches it through a
// user interface in the middle of the declared-base closure.
//
// RED on the base: the call was REFUSED with §22.6's "no overload of `F` is
// applicable …" and the program never ran.
BEZEL_TEST(overload_decidable_user_class_conformance_10830,
           conforming_through_user_interface_at_ienumerable_param_runs_spec_14_2) {
    const std::string source =
        "module M10830; "
        "public class Animal "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "end Animal; "
        // A USER interface extending the built-in generic head.
        "public interface IBox: IEnumerable<Animal> "
        "end IBox; "
        "public class Box: IBox "
        "  public constructor() end constructor; "
        "  public method GetEnumerator(): owned IEnumerator<Animal> "
        "    return new Array<Animal>(0).GetEnumerator(); "
        "  end GetEnumerator; "
        "end Box; "
        "public static class Q "
        "  public static method F(xs: Animal, p: IEnumerable<Animal>): int "
        "    return 1; "
        "  end F; "
        "  public static method F<T>(xs: T, p: IEnumerable<Animal>): int "
        "    return 2; "
        "  end F; "
        "end Q; "
        "public class Program "
        "  public static method Main() "
        "    var xs: Animal := new Animal(\"a\"); "
        "    var v: Box := new Box(); "
        "    Console.WriteLine(Q.F(xs, v)); "
        "  end Main; "
        "end Program; ";
    JitResult r = runAot(source);
    ranWithAnswer(r, "1\n");
}

// ===========================================================================
// THE ASAN / LEAK BOUNDARY CONTROL — the same shape, 200 times.
// ===========================================================================

// The newly ADMITTED call, run 200 times inside the program under
// `runAotChecked` (AddressSanitizer over the GENERATED module, LeakSanitizer
// at exit), so a per-call leak cannot hide under the sanitizer's noise.
//
// A gtest boundary control: a corpus case cannot express `assertNoLeak` over
// 200 iterations. It is RED under a plausible WRONG fix — one that admits the
// conversion but materializes the `IEnumerable<Animal>` view at the call site
// without discharging it (§28.9: a runtime-managed value is released exactly
// once) — and it is RED on the base for the same reason the rows above are:
// the call was refused and the program never ran.
//
// 200 rounds x 1 call = 200; 200 mod 251 = 200.
BEZEL_TEST(overload_decidable_user_class_conformance_10830,
           conforming_class_at_ienumerable_param_no_leak_spec_28_9) {
    const std::string source =
        "module M10830; "
        "public class Animal "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "end Animal; "
        "public class Box: IEnumerable<Animal> "
        "  public constructor() end constructor; "
        "  public method GetEnumerator(): owned IEnumerator<Animal> "
        "    return new Array<Animal>(0).GetEnumerator(); "
        "  end GetEnumerator; "
        "end Box; "
        "public static class Q "
        "  public static method F(xs: Animal, p: IEnumerable<Animal>): int "
        "    return 1; "
        "  end F; "
        "  public static method F<T>(xs: T, p: IEnumerable<Animal>): int "
        "    return 2; "
        "  end F; "
        "end Q; "
        "public class Program "
        "  public static method Main() "
        "    var xs: Animal := new Animal(\"a\"); "
        "    var total: int := 0; "
        "    for var i in 0..<200 do "
        "      var v: Box := new Box(); "
        "      total := total + Q.F(xs, v); "
        "    end for; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(source);
    ranWithAnswer(r, "200\n");
    assertNoLeak(r);
}
