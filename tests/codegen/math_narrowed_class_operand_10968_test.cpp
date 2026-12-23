// fix #10968 -- `Math.Min` / `Max` / `Clamp` over an operand NARROWED from a
// nullable CLASS or RECORD type was REFUSED at sema:
//
//     nullable type `K?` does not satisfy the `where T: IComparable<T>`
//     constraint — nullable types do not implement interface constraints
//     (§14.2)
//
// while the same shape over a narrowed PRIMITIVE or `string` was admitted and
// correct.
//
// ─── THE NORMATIVE SENTENCES (docs/, v0.376) ─────────────────────────────────
//
// spec §22.6 "Overloading" (the sentence this fix is about):
//   "The argument's static type is its type at the call: a read of a binding
//   §7.4 has narrowed non-null is of its non-nullable type, as §7.11 reads it
//   (a `ref` or `out` argument names the binding's declared location instead,
//   §22.3), so a narrowed `d: Dog?` is exact at a `Dog` parameter and converts
//   to an `Animal` or a `Dog?` one".
//
// spec §7.4 "Member access on nullable values" — *How narrowing is
// established*:
//   "Narrowing is flow-sensitive: at each program point the compiler tracks,
//   per local variable and per parameter other than a `ref` parameter … whether
//   its value is known non-null", established by "an early exit: after
//   `if x = null then return; end;` or `if x is null then return; end;` … the
//   surviving path is narrowed", and by "a declaration whose initializer is
//   such an `expr` — `var x: T? := expr;`".
//   *Narrowing applies to locals — and `readonly` fields — only*: "The compiler
//   narrows local variables, parameters other than `ref` parameters, and
//   `readonly` fields … It never narrows mutable fields, properties, or `ref`
//   parameters."
//
// spec §14.2 "Constraints": "nullable types do not themselves implement the
//   interfaces of their non-nullable counterparts: a null value satisfies no
//   interface contract" — so the bound is judged at the NON-NULLABLE type the
//   narrowed operand has at the call, and an operand that is NOT narrowed
//   keeps its nullable type and is still refused.
//
// spec §14.5 "Type-argument inference for generic methods" — *Explicit lists
//   are all-or-nothing*: "An explicit type-argument list … binds the declared
//   type parameters in declaration order"; each argument then converts to the
//   written `T` at its argument conversion site (§22.6), so a narrowed
//   operand converts to the written `T` and is no longer refused.
//
// stdlib §2.2 "Math":
//     public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//     public static method Max<T>(a: T, b: T): T where T: IComparable<T>;
//     public static method Clamp<T>(value: T, low: T, high: T): T
//         where T: IComparable<T>;
//   "Ordering throughout is `T`'s `CompareTo` (§2.8). `Min(a, b)` returns `a`
//   when `a.CompareTo(b) <= 0` and `b` otherwise; `Max(a, b)` returns `a` when
//   `a.CompareTo(b) >= 0` and `b` otherwise — so a tie returns `a` in both."
//
// ─── THE DEFECT (MEASURED on the base, 5e13d693a) ───────────────────────────
//
// The `Math` builtin's call is typed by a bespoke sema arm
// (src/sema/ExprTypecheck_Calls.cpp). Its `mathArgType` helper peeled the
// nullable flag from an operand only for a PRIMITIVE (`operandStaticTypeAt` is
// primitive-only) and for the four builtin time values, so a narrowed `K?` (a
// class) or `R?` (a record) reached the CLASS / RECORD / ENUM / INTERFACE arm
// as `K?` / `R?` and §14.2's bound was judged at the NULLABLE type. Codegen
// had the same gap: the comparator lookup read the operand's PUBLISHED type,
// which stays the declared `K?` (§7.4 is a FLOW fact and does not rewrite the
// carrier's published type), so no comparator was found.
//
// ─── THE ORACLE ─────────────────────────────────────────────────────────────
//
// `runAot` (the strict AOT oracle). Each accept row asserts the PRINTED
// value, so a degraded result (the base's `0`) cannot satisfy a row. Each
// refuse row asserts a COMPILE-TIME refusal at a REAL location and that the
// compiler did not crash.
//
// THE TWO CONTROLS are the boundary the fix must NOT cross: an operand that is
// NOT narrowed (a parameter with no null test) and a MUTABLE field (which
// §7.4 never narrows) are still REFUSED — a fix that peeled EVERY nullable
// operand, rather than only a §7.4-narrowed read, would admit both.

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

// A user class that implements `IComparable<K>` (stdlib §2.2 / §2.8).
const char* kClass = R"(public class K: IComparable<K>
  public A: int;
  public constructor(a: int) this.A := a; end constructor;
  public method CompareTo(other: K): int => this.A - other.A;
end K;
)";

// A user record that implements `IComparable<R>`.
const char* kRecord = R"(public record R(cents: int): IComparable<R>
  public method CompareTo(other: R): int => this.cents - other.cents;
end R;
)";

// A user enum that implements `IComparable<E>`.
const char* kEnum = R"(public enum E: IComparable<E>
  Low, Medium, High;
  public method CompareTo(other: E): int =>
    (if int(this) < int(other) then -1
     elif int(this) > int(other) then 1
     else 0);
end E;
)";

// A class with a MUTABLE nullable field — §7.4 never narrows it — and one
// with a `readonly` nullable field — §7.4 DOES narrow it.
const char* kHolder = R"(public class Box
  public V: K?;
end Box;
public class RBox
  public readonly V: K?;
  public constructor(v: K?) this.V := v; end constructor;
end RBox;
)";

// A helper whose PARAMETERS are narrowed by an early exit (§7.4): each
// parameter is tested against null and the early exit narrows the surviving
// path.
std::string helper(const std::string& params, const std::string& expr) {
    std::string p = "public class G\n  public static method L(" + params +
                    "): int\n";
    std::string names = params;
    for (const auto& name : {std::string("x"), std::string("y"),
                             std::string("v"), std::string("lo"),
                             std::string("hi")}) {
        if (names.find(name) == std::string::npos) continue;
        p += "    if " + name + " is null then return 0; end;\n";
    }
    p += "    return " + expr + ";\n  end L;\nend G;\n";
    return p;
}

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
// #10968 — a §7.4-NARROWED CLASS operand.
// ===========================================================================

// The issue's own repro, verbatim: a PARAMETER narrowed by an early exit
// (`if x is null then return 0; end;`), and `Math.Min(x, x)`.
BEZEL_TEST(math_narrowed_class_operand_10968,
           min_narrowed_class_parameter_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kClass) +
                           helper("x: K?", "Math.Min(x, x).A"),
                       "    using var x := new K(1);\n"
                       "    Console.WriteLine(G.L(x));\n")),
        "1");
}

// Two narrowed parameters: `Max` returns the greater operand (§2.2).
BEZEL_TEST(math_narrowed_class_operand_10968,
           max_narrowed_class_parameters_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kClass) +
                           helper("x: K?, y: K?", "Math.Max(x, y).A"),
                       "    using var x := new K(3); using var y := new K(1);\n"
                       "    Console.WriteLine(G.L(x, y));\n")),
        "3");
}

// Three narrowed parameters: `Clamp` returns the value in range (§2.2).
BEZEL_TEST(math_narrowed_class_operand_10968,
           clamp_narrowed_class_parameters_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kClass) +
                           helper("v: K?, lo: K?, hi: K?",
                                  "Math.Clamp(v, lo, hi).A"),
                       "    using var v := new K(2); using var lo := new K(1);\n"
                       "    using var hi := new K(3);\n"
                       "    Console.WriteLine(G.L(v, lo, hi));\n")),
        "2");
}

// A narrowed LOCAL (§7.4: a local, narrowed by a null test).
BEZEL_TEST(math_narrowed_class_operand_10968,
           min_narrowed_class_local_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(kClass,
                       "    var x: K? := new K(3);\n"
                       "    var y: K? := new K(1);\n"
                       "    if x <> null then\n"
                       "      if y <> null then\n"
                       "        Console.WriteLine(Math.Min(x, y).A);\n"
                       "      end;\n"
                       "    end;\n")),
        "1");
}

// A narrowed `readonly` FIELD (§7.4: "`readonly` fields narrow").
BEZEL_TEST(math_narrowed_class_operand_10968,
           min_narrowed_class_readonly_field_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kClass) + kHolder,
                       "    using var b := new RBox(new K(3));\n"
                       "    using var c := new RBox(new K(1));\n"
                       "    if b.V <> null then\n"
                       "      if c.V <> null then\n"
                       "        Console.WriteLine(Math.Min(b.V, c.V).A);\n"
                       "      end;\n"
                       "    end;\n")),
        "1");
}

// The EXPLICIT type argument (§14.5): the written `T` binds, and the narrowed
// operand converts to it at its argument conversion site (§22.6).
BEZEL_TEST(math_narrowed_class_operand_10968,
           min_explicit_type_argument_narrowed_class_14_5) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kClass) +
                           helper("x: K?, y: K?", "Math.Min<K>(x, y).A"),
                       "    using var x := new K(3); using var y := new K(1);\n"
                       "    Console.WriteLine(G.L(x, y));\n")),
        "1");
}

BEZEL_TEST(math_narrowed_class_operand_10968,
           max_explicit_type_argument_narrowed_class_14_5) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kClass) +
                           helper("x: K?, y: K?", "Math.Max<K>(x, y).A"),
                       "    using var x := new K(3); using var y := new K(1);\n"
                       "    Console.WriteLine(G.L(x, y));\n")),
        "3");
}

// A narrowed RECORD operand — the same arm, the other value kind.
BEZEL_TEST(math_narrowed_class_operand_10968,
           min_narrowed_record_parameter_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kRecord) +
                           helper("x: R?, y: R?", "Math.Min(x, y).cents"),
                       "    using var x := new R(5); using var y := new R(1);\n"
                       "    Console.WriteLine(G.L(x, y));\n")),
        "1");
}

BEZEL_TEST(math_narrowed_class_operand_10968,
           max_narrowed_record_parameter_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(std::string(kRecord) +
                           helper("x: R?, y: R?", "Math.Max(x, y).cents"),
                       "    using var x := new R(5); using var y := new R(1);\n"
                       "    Console.WriteLine(G.L(x, y));\n")),
        "5");
}

// A narrowed ENUM operand — the third kind the arm names.
BEZEL_TEST(math_narrowed_class_operand_10968,
           min_narrowed_enum_local_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(kEnum,
                       "    var p: E? := E.Medium;\n"
                       "    if p <> null then\n"
                       "      Console.WriteLine(int(Math.Min(p, E.Low)));\n"
                       "    end;\n")),
        "0");
}

BEZEL_TEST(math_narrowed_class_operand_10968,
           max_narrowed_enum_local_7_4_22_6) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog(kEnum,
                       "    var p: E? := E.Medium;\n"
                       "    if p <> null then\n"
                       "      Console.WriteLine(int(Math.Max(p, E.High)));\n"
                       "    end;\n")),
        "2");
}

// CONTROL (the boundary the fix must not cross): a PARAMETER with NO null
// test is NOT narrowed, so it keeps its nullable type and §14.2's bound is
// still unsatisfied — still refused.
BEZEL_TEST(math_narrowed_class_operand_10968,
           unnarrowed_nullable_class_parameter_stays_refused_14_2) {
    expectRefusedCleanly(runAot(prog(
        std::string(kClass) +
            "public class G\n"
            "  public static method L(x: K?): int => Math.Min(x, x).A;\n"
            "end G;\n",
        "    using var x := new K(1);\n"
        "    Console.WriteLine(G.L(x));\n")));
}

// CONTROL: a MUTABLE field never narrows (§7.4: "It never narrows mutable
// fields") — still refused.
BEZEL_TEST(math_narrowed_class_operand_10968,
           mutable_field_never_narrows_stays_refused_7_4) {
    expectRefusedCleanly(runAot(prog(
        std::string(kClass) + kHolder,
        "    using var b := new Box();\n"
        "    b.V := new K(3);\n"
        "    using var c := new Box();\n"
        "    c.V := new K(1);\n"
        "    Console.WriteLine(Math.Min(b.V, c.V).A);\n")));
}
