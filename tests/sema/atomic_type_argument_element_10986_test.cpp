// Regression test for issue #10986 — stdlib §6.4's `Atomic<T>` ELEMENT
// restriction was read at exactly ONE site (the `new Atomic<T>(…)`
// expression), so every OTHER instantiation site of the type was silent.
//
// STDLIB §6.4 (v0.376), verbatim:
//
//   /// Compiler-intrinsic; T restricted to cell-sized primitive types.
//   public class Atomic<T> where T: value
//     public constructor(initial: T);
//     …
//
//   "`T` is restricted by the compiler to the primitive types `bool`, `char`,
//   `byte`, `sbyte`, `short`, `ushort`, `int`, `uint`, `long`, `ulong`,
//   `IntPtr`, and `UIntPtr`. This restriction is stricter than the `where T:
//   value` constraint expressed in the declaration and is enforced as a
//   compiler-intrinsic rule. Instantiating `Atomic<T>` with any type outside
//   that list — a user-defined record, an enum, a floating-point type, or any
//   other value type … — is a compile error"
//
// and `AtomicInteger<T>`'s set is the INTEGER subset of it: "`bool`, `char`,
// `IntPtr`, and `UIntPtr` are not eligible".
//
// SPEC §14.1 "Instantiation and its site" (v0.376), verbatim:
//
//   A generic type is instantiated by being NAMED, not only by being
//   constructed: a constructed type in a field, local, parameter, or return
//   type annotation, in a base clause or interface list, in a `where` bound,
//   in a choice payload or inline-array element type, in a type alias
//   (§27.8), or as a type argument of another constructed type is an
//   instantiation site, as are a `new` expression, …
//
// SPEC §3.6 rule 2 (v0.376), verbatim:
//
//   For a generic type or member, the property is evaluated at each
//   instantiation, after substituting the type arguments.
//
// THE DEFECT (measured on the base, the issue's own repro):
//
//   `Console.WriteLine(Chk<Atomic<Box<Klass>>>.Ok());` COMPILED and printed
//   `7`; `Atomic<Box<int>>` and `Atomic<double>` were accepted in the same
//   position; and `Atomic<double>` named as a FIELD or a PARAMETER type was
//   accepted as well. Only `new Atomic<Box<Klass>>(…)` and a `Channel` of it
//   were refused.
//
// Severity is low (no value of such a type can be made), but the rule is a
// rule: the restriction now fires at EVERY instantiation site, in ONE place
// (`Resolver::checkAtomicElementSites`, the §32.12 `Ptr<T>` gate's shape),
// and the open sites — an `Atomic<T>` whose `T` is a type parameter of the
// enclosing generic — are decided at each instantiation that binds it.
//
// THE ROWS. Rows 1-4 are RED on the base: the program compiled there and is
// REFUSED now.
//
// Rows 5-6 are BOUNDARY CONTROLS: the base REFUSES them too (the #647
// `new Atomic<T>(…)` check read the still-generic `T` as an ineligible
// element), so they are green on the base — but they are RED under a plausible
// wrong fix (the first version of this fix, which DELETED that check and
// admitted the program), and they are the only two boundary controls this
// suite carries.
//
// The admitting twins — `Atomic<bool>`, `Atomic<int>`, `Atomic<IntPtr>` and
// the rest of §6.4's set — are NOT here: a row that is green on the base
// pins nothing, so they went to the conformance corpus as corpus-candidates
// (named in the lane's handback).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAotChecked;

namespace {

// Compile under the checked (ASan) oracle and expect §6.4's refusal. The
// refusal must be a COMPILE-TIME one at a real source location — never a
// runtime crash, a timeout or a sanitizer report.
void expectRefused(const std::string& prog, const char* needle) {
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_FALSE(r.ran);
}

}  // namespace

// ---------------------------------------------------------------------------
// ROW 1 — the issue's own repro, verbatim.
//
// `Atomic<Box<Klass>>` named as a TYPE ARGUMENT of another constructed type
// is an instantiation site (§14.1), so §6.4's restriction fires there.
//
// MEASURED on the base: COMPILES, and the program prints `7`.
// NOW: refused, with §6.4's verbatim diagnostic.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_atomic_type_argument_element_10986,
           issue_repro_atomic_type_argument_is_refused_spec_6_4_14_1) {
    expectRefused(
        "module M; "
        "import System; "
        "import System.Threading; "
        "public class Klass "
        "end Klass; "
        "public record Box<T>(Value: T); "
        "public class Chk<T> where T: sendable "
        "  public static method Ok(): int => 7; "
        "end Chk; "
        "public class Program "
        "  public static method Main(): int "
        "    Console.WriteLine(Chk<Atomic<Box<Klass>>>.Ok()); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "Atomic<Box<Klass>> requires a cell-sized primitive type; Box<Klass> "
        "is not eligible");
}

// ---------------------------------------------------------------------------
// ROW 2 — the other half of the issue's measurement: `Atomic<double>` in the
// same position.
//
// `double` is a VALUE type, so the `where T: value` constraint admits it —
// only §6.4's stricter cell-sized set refuses it.
//
// MEASURED on the base: COMPILES, and the program prints `7`.
// NOW: refused, with §6.4's verbatim diagnostic.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_atomic_type_argument_element_10986,
           atomic_double_type_argument_is_refused_spec_6_4_14_1) {
    expectRefused(
        "module M; "
        "import System; "
        "import System.Threading; "
        "public class Chk<T> where T: sendable "
        "  public static method Ok(): int => 7; "
        "end Chk; "
        "public class Program "
        "  public static method Main(): int "
        "    Console.WriteLine(Chk<Atomic<double>>.Ok()); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "Atomic<double> requires a cell-sized primitive type; double is not "
        "eligible");
}

// ---------------------------------------------------------------------------
// ROW 3 — the OPEN site: `Atomic<T>` inside `class Box<T>`, with `Box` bound
// to a type outside §6.4's set.
//
// §3.6 rule 2: "the property is evaluated at each instantiation, after
// substituting the type arguments" — so the verdict belongs to the
// instantiation that binds `T`, and the diagnostic belongs at that
// instantiation site.
//
// MEASURED on the base: COMPILES.
// NOW: refused at the `Box<double>` instantiation site.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_atomic_type_argument_element_10986,
           atomic_over_an_open_type_parameter_is_refused_at_the_instantiation_spec_6_4_3_6) {
    expectRefused(
        "module M; "
        "import System; "
        "import System.Threading; "
        "public class Box<T> "
        "  public A: Atomic<T>; "
        "  public constructor(a: Atomic<T>) this.A := a; end constructor; "
        "end Box; "
        "public class Holder "
        "  public B: Box<double>; "
        "  public constructor(b: Box<double>) this.B := b; end constructor; "
        "end Holder; "
        "public class Program "
        "  public static method Main(): int "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "Atomic<double> requires a cell-sized primitive type; double is not "
        "eligible");
}

// ---------------------------------------------------------------------------
// ROW 4 — the `AtomicInteger<T>` family: its set is the INTEGER subset of
// §6.4's, so `bool` is not eligible for it either.
//
// MEASURED on the base: COMPILES, and the program prints `7`.
// NOW: refused, with §6.4's `AtomicInteger` wording.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_atomic_type_argument_element_10986,
           atomic_integer_bool_type_argument_is_refused_spec_6_4_14_1) {
    expectRefused(
        "module M; "
        "import System; "
        "import System.Threading; "
        "public class Chk<T> where T: sendable "
        "  public static method Ok(): int => 7; "
        "end Chk; "
        "public class Program "
        "  public static method Main(): int "
        "    Console.WriteLine(Chk<AtomicInteger<bool>>.Ok()); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "AtomicInteger<bool> requires a primitive integer type");
}

// ---------------------------------------------------------------------------
// ROW 5 — BOUNDARY CONTROL: the `new` site whose element is still a TYPE
// PARAMETER.
//
// `class Box<T>` builds its `Atomic<T>` in its constructor, and a METHOD's
// type parameter (`U.MakeB<V>`) binds `Box<V>`. The deferred pass decides an
// open site only at the DIRECT instantiations of the enclosing TYPE, and a
// method's instantiations are not tracked — so the site reaches the lowering
// undecided, and there `Atomic<Rec>` is a write past an 8-byte cell.
//
// MEASURED: the base REFUSES it (the #647 `new Atomic<T>(…)` check read the
// still-generic `T` as an ineligible element), and under the first version of
// this fix — which DELETED that check — the program COMPILED and overflowed the
// stack at run time (ASan: `stack-buffer-overflow`).
// NOW: refused, at the `new`.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_atomic_type_argument_element_10986,
           new_atomic_of_a_method_type_parameter_is_refused_spec_6_4) {
    expectRefused(
        "module M; "
        "import System; "
        "import System.Threading; "
        "public record Two(A: long, B: long); "
        "public class Box<T> where T: value "
        "  public owned A: Atomic<T>; "
        "  public constructor(v: T) this.A := new Atomic<T>(v); end constructor; "
        "end Box; "
        "public static class U "
        "  public static method MakeB<V>(v: V): owned Box<V> where V: value "
        "    => new Box<V>(v); "
        "end U; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := U.MakeB<Two>(new Two(1L, 2L)); "
        "    Console.WriteLine(\"x\"); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "Atomic<T> requires a cell-sized primitive type; T is not eligible");
}

// ---------------------------------------------------------------------------
// ROW 6 — BOUNDARY CONTROL: the same `new` site, in an EXTENSION BLOCK.
//
// An extension block's type parameter is not a TYPE's, so the deferred pass
// has no instantiation to decide the open site at.
//
// MEASURED: the base REFUSES it, and under the first version of this fix —
// which DELETED the #647 check — the program COMPILED and overflowed the stack
// at run time.
// NOW: refused, at the `new`.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_atomic_type_argument_element_10986,
           new_atomic_in_an_extension_block_is_refused_spec_6_4) {
    expectRefused(
        "module M; "
        "import System; "
        "import System.Threading; "
        "public record Two(A: long, B: long); "
        "public extension Array<T> where T: value "
        "  public method FirstAtomic(): owned Atomic<T> => new Atomic<T>(this[0]); "
        "end extension; "
        "public class Program "
        "  public static method Main(): int "
        "    var xs: Array<Two> := [new Two(1L, 2L)]; "
        "    using var a := xs.FirstAtomic(); "
        "    Console.WriteLine(\"x\"); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "Atomic<T> requires a cell-sized primitive type; T is not eligible");
}
