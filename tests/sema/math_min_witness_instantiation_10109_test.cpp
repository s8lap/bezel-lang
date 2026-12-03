// fix #10109 -- sema: `Math.Min/Max/Clamp<T>(a: T, b: T): T where T:
// IComparable<T>` (stdlib §2.2 / §2.8, v0.361) admitted a class whose `IComparable`
// names a DIFFERENT instantiation of the class than the one the call is at.
//
// Spec §14.2 *Interface conformance* rule 1 (v0.361) and stdlib §2.8 ("both
// interfaces are invariant"): `C<int>` over `class C<U>: IComparable<C<string>>`
// implements `IComparable<C<string>>`, not `IComparable<C<int>>`, so the
// inferred `T = C<int>` (§14.5: "constraint satisfaction is checked after
// inference completes, on the full substitution") does not satisfy the bound
// and the call is a compile error. Before the fix the gate asked only whether
// the closure reached `IComparable` by NAME, and codegen called
// `CompareTo(other: C<string>)` with a `C<int>` operand: the issue's p08 read
// an int as a string and died with SIGSEGV; p10 (the witness on a generic
// BASE) ran and printed a value computed from a wrongly-typed operand.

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

std::string mainWith(const std::string& call) {
    return "public class Program "
           "  public static method Main(): int "
           "    using var x := new C<int>(3, 123456789); "
           "    using var y := new C<int>(1, 987654321); "
           "    Console.WriteLine(" + call + ".K.ToString()); "
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

// The issue's p08: the class's OWN member is the witness.
const char* kOwn =
    "module P; "
    "public class C<U>: IComparable<C<string>> "
    "  public K: int; "
    "  public V: U; "
    "  public constructor(k: int, v: U) this.K := k; this.V := v; end constructor; "
    "  public method CompareTo(other: C<string>): int => this.K - other.V.Length; "
    "end C; ";

// The issue's p10: the witness is declared on a GENERIC BASE.
const char* kBase =
    "module P; "
    "public class Base<W>: IComparable<Base<string>> "
    "  public K: int; "
    "  public Last: Base<string>?; "
    "  public method CompareTo(other: Base<string>): int "
    "    this.Last := other; "
    "    return this.K; "
    "  end CompareTo; "
    "end Base; "
    "public class C<U>: Base<U> "
    "  public V: U; "
    "  public constructor(k: int, v: U) this.K := k; this.V := v; end constructor; "
    "end C; ";
}  // namespace

BEZEL_TEST(sema_math_min_witness_instantiation_10109, own_member_other_instantiation_rejected_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(std::string(kOwn) + mainWith("Math.Min(x, y)")), kNeedle));
}

BEZEL_TEST(sema_math_min_witness_instantiation_10109, generic_base_other_instantiation_rejected_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(std::string(kBase) + mainWith("Math.Min(x, y)")), kNeedle));
}

BEZEL_TEST(sema_math_min_witness_instantiation_10109, max_and_clamp_other_instantiation_rejected_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(std::string(kOwn) + mainWith("Math.Max(x, y)")), kNeedle));
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(std::string(kBase) + mainWith("Math.Clamp(x, y, y)")), kNeedle));
}
