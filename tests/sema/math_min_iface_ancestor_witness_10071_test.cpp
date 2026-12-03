// fix #10071 -- sema: `Math.Min/Max<T>(a: T, b: T): T where T: IComparable<T>`
// (stdlib §2.2 / §2.8, v0.361) ADMITTED a class whose only `IComparable` witness is
// declared at an INTERFACE it implements, while the collection's
// `Array<T>.Min()` (stdlib §5.1, the same `where T: IComparable<T>`) refused
// the very same element type. One type, two verdicts.
//
// The spec decides it. §14.5 (v0.361): with no explicit list `T` binds to the
// argument's static type, "constraint satisfaction is checked after inference
// completes, on the full substitution", and "Constraints do not act as
// inference sources". So `Math.Min(x, y)` over `x, y: Node` is `T = Node`.
// §14.2 *Interface conformance* rule 1: a class conforms to `I` when it lists
// `I` "(or any interface extending I)"; `class Node: IFoo` with `interface
// IFoo: IComparable<IFoo>` reaches `IComparable<IFoo>`, and stdlib §2.8 says
// "both interfaces are invariant", so `Node` does not conform to
// `IComparable<Node>`: the call is a compile error — the collection's verdict.
// With an explicit list, `Math.Min<IFoo>(x, y)`, `T = IFoo` conforms by rule 3
// and each `Node` operand converts to `IFoo` at its conversion site (§5.1), so
// that spelling stays admitted (the boundary control below).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {
const char* kNeedle = "reaches `IComparable` only at other type arguments";

bool rejectedWith(const bezel::test::JitResult& r, const std::string& needle) {
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return true;
    return false;
}

std::string prog(const std::string& body) {
    return "module M; "
           "public interface IFoo: IComparable<IFoo> "
           "  method Rank(): int; "
           "end IFoo; "
           "public class Node: IFoo "
           "  private _r: int; "
           "  public constructor(r: int) _r := r; end constructor; "
           "  public method Rank(): int => _r; "
           "  public method CompareTo(other: IFoo): int => _r - other.Rank(); "
           "end Node; "
           "public class Program "
           "  public static method Main(): int "
           "    using var x := new Node(7); "
           "    using var y := new Node(3); " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program; ";
}
}  // namespace

// The issue's repro: inferred `T = Node` (was admitted, printed 37).
BEZEL_TEST(sema_math_min_iface_ancestor_witness_10071, inferred_class_with_iface_ancestor_witness_rejected_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(prog("    using var lo := Math.Min(x, y); "
                    "    using var hi := Math.Max(x, y); "
                    "    Console.WriteLine((lo.Rank() * 10 + hi.Rank()).ToString()); ")),
        kNeedle));
}

// BOUNDARY CONTROL (green on the base): the explicit list `T = IFoo` conforms
// by §14.2 rule 3. Red under the wrong fix that judges the FIRST OPERAND's
// type even when an explicit list binds T.
BEZEL_TEST(sema_math_min_iface_ancestor_witness_10071, control_explicit_iface_type_argument_admitted_14_2) {
    auto r = runAot(prog("    Console.WriteLine(Math.Min<IFoo>(x, y).Rank().ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
}

// The same rule at a BASE-CLASS witness: `Dog` inherits `IComparable<Animal>`,
// not `IComparable<Dog>`, so the inferred `T = Dog` fails the bound (§14.2
// rule 1, stdlib §2.8 invariance) — the collection's `Array<Dog>.Min()`
// refuses it too. A fix that refused only an INTERFACE-ancestor witness leaves
// this admitted, as the base did (it printed 1).
BEZEL_TEST(sema_math_min_iface_ancestor_witness_10071, inferred_class_with_base_class_witness_rejected_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot("module M; "
               "public class Animal: IComparable<Animal> "
               "  public K: int; "
               "  public constructor(k: int) this.K := k; end constructor; "
               "  public method CompareTo(other: Animal): int => this.K - other.K; "
               "end Animal; "
               "public class Dog: Animal "
               "  public constructor(k: int) base(k); end constructor; "
               "end Dog; "
               "public class Program "
               "  public static method Main(): int "
               "    using var d := new Dog(3); "
               "    using var e := new Dog(1); "
               "    Console.WriteLine(Math.Min(d, e).K.ToString()); "
               "    return 0; "
               "  end Main; "
               "end Program; "),
        kNeedle));
}
