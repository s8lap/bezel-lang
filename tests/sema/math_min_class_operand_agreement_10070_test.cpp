// fix #10070 -- sema: `Math.Min/Max/Clamp<T>(a: T, b: T): T` (stdlib §2.2,
// v0.361) over a CLASS operand beside an operand of another type was ADMITTED.
//
// Spec §14.5 *Agreement* (v0.361): "All bindings a type parameter receives —
// across arguments, lambda returns, and the target — must be the **same
// type**. Two different bindings are an inference failure ... The compiler
// computes no common supertype and no widened join — `Util.Pick<T>(a: T, b:
// T)` called as `Pick(1, 2L)` or as `Pick(dog, animal)` is an error", and
// "Constant expressions contribute their static types". The primitive family
// has had this refusal since #6909 and the `Guid` / time-value families since
// #7935 / #7947; the class / record / enum / interface family read the FIRST
// operand only. Before the fix `Math.Min(x, 3)` aborted the compiler inside
// the LLVM verifier (`CompareTo(ptr, i32)`), and the mirror `Math.Min(3, x)`
// compiled and printed NOTHING (a silent wrong answer).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {
const char* kAgree = "inconsistent type-argument inference: type parameter `T` of `Math.";

bool rejectedWith(const bezel::test::JitResult& r, const std::string& needle) {
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return true;
    return false;
}

// The issue's repro, with the call spliced in.
std::string nodeProg(const std::string& call) {
    return "module M; "
           "public class Node: IComparable<Node> "
           "  public K: int; "
           "  public constructor(k: int) this.K := k; end constructor; "
           "  public method CompareTo(other: Node): int => this.K - other.K; "
           "end Node; "
           "public class Program "
           "  public static method Main(): int "
           "    using var x := new Node(3); "
           "    Console.WriteLine(" + call + ".K.ToString()); "
           "    return 0; "
           "  end Main; "
           "end Program; ";
}
}  // namespace

// REPRO A: the class operand first (was an IR-verifier abort).
BEZEL_TEST(sema_math_min_class_operand_agreement_10070, class_then_int_rejected_14_5) {
    auto r = runAot(nodeProg("Math.Min(x, 3)"));
    BEZEL_EXPECT_TRUE(rejectedWith(r, kAgree));
    BEZEL_EXPECT_TRUE(rejectedWith(r, "both `Node` and `int`"));
}

// REPRO B: the int operand first (compiled and printed nothing).
BEZEL_TEST(sema_math_min_class_operand_agreement_10070, int_then_class_rejected_14_5) {
    auto r = runAot(nodeProg("Math.Min(3, x)"));
    BEZEL_EXPECT_TRUE(rejectedWith(r, kAgree));
    BEZEL_EXPECT_TRUE(rejectedWith(r, "both `int` and `Node`"));
}

// The issue's NOTES: `Math.Max` and the three-operand `Math.Clamp`, the
// disagreeing operand in the LAST position.
BEZEL_TEST(sema_math_min_class_operand_agreement_10070, max_and_clamp_mixed_rejected_14_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(runAot(nodeProg("Math.Max(3, x)")),
                                   "type parameter `T` of `Math.Max`"));
    BEZEL_EXPECT_TRUE(rejectedWith(runAot(nodeProg("Math.Clamp(x, x, 3)")),
                                   "type parameter `T` of `Math.Clamp`"));
}

// §14.5's own example: `Pick(dog, animal)` is an error, not `Animal`. Both
// operands are of the user family, so the scan must compare TYPES, not merely
// families (a fix that refused only a primitive beside a class leaves this
// one admitted, as the base did: it printed 1).
BEZEL_TEST(sema_math_min_class_operand_agreement_10070, derived_beside_base_rejected_14_5) {
    auto r = runAot(
        "module M; "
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
        "    using var a := new Animal(1); "
        "    Console.WriteLine(Math.Min(d, a).K.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(rejectedWith(r, "both `Dog` and `Animal`"));
}
