// fix #10991 -- `Math.Min<Own>(a, b)` in a body whose type parameter `Q` is
// bounded by the class `Own` PRINTED `0` (a #2491 "return-value expression
// failed to lower" warning, not an error): the call was never typed, so it
// never reached the comparison.
//
// ─── THE NORMATIVE SENTENCES (docs/, v0.376) ─────────────────────────────────
//
// spec §14.5 "Type-argument inference for generic methods" — *Explicit lists
//   are all-or-nothing*: "An explicit type-argument list (`obj.Method<int>
//   (args)`) binds the declared type parameters in declaration order … When a
//   full explicit list is supplied, no inference runs." — so `Math.Min<Own>`
//   BINDS `T = Own`, and the call's type is `Own` (stdlib §2.2).
//
// spec §14.5 — *Constraints*: "§14.2 constraint satisfaction is checked after
//   inference completes, on the full substitution, exactly as for a written
//   type-argument list" — so `where T: IComparable<T>` is judged at the
//   WRITTEN `T`, i.e. at `Own`.
//
// spec §14.2 "Constraints" — *Interface conformance*, rule 6: a type
//   parameter's own constraints guarantee the conformance of the type
//   argument; and "A type parameter as the type argument": "`P` satisfies the
//   constraint through its own `where` clause".
//
// spec §5.1 "Implicit conversions": a TYPE PARAMETER converts to a class or
//   interface its constraints guarantee conformance to — so the operand `a: Q`
//   (where `Q: Own`) converts to the written `T = Own` at its argument
//   conversion site (§22.6), and `Own` implements `IComparable<Own>`
//   (stdlib §2.8), so the bound is satisfied.
//
// stdlib §2.2 "Math":
//     public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//   "Ordering throughout is `T`'s `CompareTo` (§2.8). `Min(a, b)` returns `a`
//   when `a.CompareTo(b) <= 0` and `b` otherwise."
//
// ─── THE DEFECT (MEASURED on the base, 5e13d693a) ───────────────────────────
//
// The `Math` builtin's CLASS / RECORD / ENUM / INTERFACE arm was entered by
// the OPERAND's kind, and a type-parameter operand (`Q`) has no declaration —
// so the arm was never entered: the constraint was never judged at the written
// `T`, the call was never typed, and the lowering had nothing to dispatch on.
// The result was a degraded `0` behind the #2491 warning.
//
// The fix enters the arm by the RESOLVED `T` — the written type argument when
// there is one (§14.5), else the operand's own type — so a type-parameter
// operand is admitted at the class the written `T` names.
//
// ─── THE ORACLE ─────────────────────────────────────────────────────────────
//
// `runAot` (the strict AOT oracle). Each accept row asserts the PRINTED
// value, so the base's degraded `0` cannot satisfy a row.
//
// THE TWO CONTROLS are the boundaries the fix must NOT cross: the INFERRED
// form (`Math.Min(a, b)`, where `Q: Own` does not guarantee
// `IComparable<Q>`) is still REFUSED at §14.2, and the written class `T` at a
// method whose RESULT is the bare type parameter `Q` is still REFUSED at
// §5.1 (a concrete type is not implicitly convertible to a bare type
// parameter).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotOut;

namespace {

// The user class the written type argument names — it implements
// `IComparable<Own>` (stdlib §2.2 / §2.8).
const char* kOwn = R"(public class Own: IComparable<Own>
  public A: int;
  public constructor(a: int) this.A := a; end constructor;
  public method CompareTo(other: Own): int => this.A - other.A;
end Own;
)";

std::string prog(const std::string& decls, const std::string& body) {
    return "module M;\nimport System;\n" + std::string(decls) +
           "public class Program\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// A refusal: the driver rejected the program at a REAL location and the
// compiler did not crash (no verifier abort, no signal).
void expectRefusedCleanly(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
}

}  // namespace

// ===========================================================================
// #10991 — a type-parameter operand at a WRITTEN class type argument.
// ===========================================================================

// The issue's own repro, verbatim: `Math.Min<Own>(a, b)` where the operands
// are of the enclosing body's own type parameter `Q`, bounded by `Own`.
BEZEL_TEST(math_typeparam_class_bound_10991,
           min_own_typeparam_written_class_type_argument_14_5) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kOwn) +
                           "public class G\n"
                           "  public static method Lo<Q>(a: Q, b: Q): int\n"
                           "      where Q: Own => Math.Min<Own>(a, b).A;\n"
                           "end G;\n",
                       "    using var x := new Own(3); using var y := new Own(1);\n"
                       "    Console.WriteLine(G.Lo(x, y));\n")),
        "1");
}

// The `Max` twin (§2.2: "`Max(a, b)` returns `a` when `a.CompareTo(b) >= 0`").
BEZEL_TEST(math_typeparam_class_bound_10991,
           max_own_typeparam_written_class_type_argument_14_5) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kOwn) +
                           "public class G\n"
                           "  public static method Lo<Q>(a: Q, b: Q): int\n"
                           "      where Q: Own => Math.Max<Own>(a, b).A;\n"
                           "end G;\n",
                       "    using var x := new Own(3); using var y := new Own(1);\n"
                       "    Console.WriteLine(G.Lo(x, y));\n")),
        "3");
}

// The `Clamp` twin (§2.2: "`Clamp(value, low, high)` returns `low` when `value`
// compares less than `low`, `high` when it compares greater than `high`, and
// `value` otherwise").
BEZEL_TEST(math_typeparam_class_bound_10991,
           clamp_own_typeparam_written_class_type_argument_14_5) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kOwn) +
                           "public class G\n"
                           "  public static method Lo<Q>(v: Q, lo: Q, hi: Q): int\n"
                           "      where Q: Own => Math.Clamp<Own>(v, lo, hi).A;\n"
                           "end G;\n",
                       "    using var v := new Own(2); using var lo := new Own(1);\n"
                       "    using var hi := new Own(3);\n"
                       "    Console.WriteLine(G.Lo(v, lo, hi));\n")),
        "2");
}

// A BLOCK body: the call is a local's initializer there, not a return
// expression.
BEZEL_TEST(math_typeparam_class_bound_10991,
           min_own_typeparam_block_body_14_5) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kOwn) +
                           "public class G\n"
                           "  public static method Lo<Q>(a: Q, b: Q): int\n"
                           "      where Q: Own\n"
                           "    var r := Math.Min<Own>(a, b);\n"
                           "    return r.A;\n"
                           "  end Lo;\n"
                           "end G;\n",
                       "    using var x := new Own(3); using var y := new Own(1);\n"
                       "    Console.WriteLine(G.Lo(x, y));\n")),
        "1");
}

// The result as a STRING: the member call on the result resolves against the
// written `T` (§14.2's "A type parameter as the type argument", case 1).
BEZEL_TEST(math_typeparam_class_bound_10991,
           min_own_typeparam_string_result_14_5) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kOwn) +
                           "public class G\n"
                           "  public static method Lo<Q>(a: Q, b: Q): string\n"
                           "      where Q: Own =>\n"
                           "    Math.Min<Own>(a, b).A.ToString();\n"
                           "end G;\n",
                       "    using var x := new Own(3); using var y := new Own(1);\n"
                       "    Console.WriteLine(G.Lo(x, y));\n")),
        "1");
}

// CONTROL (the boundary the fix must not cross): the INFERRED form binds `T`
// to the type parameter `Q` itself, and `Q: Own` does not guarantee
// `IComparable<Q>` (§14.2) — still refused.
BEZEL_TEST(math_typeparam_class_bound_10991,
           inferred_type_argument_stays_refused_14_2) {
    expectRefusedCleanly(runAot(prog(std::string(kOwn) +
        "public class G\n"
        "  public static method Lo<Q>(a: Q, b: Q): int\n"
        "      where Q: Own => Math.Min(a, b).A;\n"
        "end G;\n",
        "    using var x := new Own(3); using var y := new Own(1);\n"
        "    Console.WriteLine(G.Lo(x, y));\n")));
}

// CONTROL: the written class `T` is the call's RESULT type (stdlib §2.2), and
// a concrete type is not implicitly convertible to a bare type parameter
// (§5.1) — still refused.
BEZEL_TEST(math_typeparam_class_bound_10991,
           written_class_type_argument_at_a_bare_type_parameter_stays_refused_5_1) {
    expectRefusedCleanly(runAot(prog(std::string(kOwn) +
        "public class G\n"
        "  public static method Lo<Q>(a: Q, b: Q): Q\n"
        "      where Q: Own => Math.Min<Own>(a, b);\n"
        "end G;\n",
        "    using var x := new Own(3); using var y := new Own(1);\n"
        "    using var r := G.Lo(x, y);\n"
        "    Console.WriteLine(r.A);\n")));
}
