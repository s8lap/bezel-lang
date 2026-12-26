// fix #11470 (§25.2 *Type-parameter operands*, §11.8, §22.6, v0.377): a
// binary operator whose LEFT operand is a TYPE PARAMETER and whose right
// operand is an ordinary value reaches the constraint's STATIC operator.
//
//   §25.2 (v0.377) *Type-parameter operands*: "for an operand whose static
//   type is a type parameter `T`, the candidate set is drawn from the
//   static-interface constraints on `T` (§11.8): the `static operator`
//   members those interfaces declare, MATCHED IN ORDER AS ABOVE and bound at
//   instantiation to the conforming type's own declarations."
//   §11.8 (v0.377): a generic type's static interface members are the
//   constraint's own members, so `where T: IEqa<T>` names exactly the
//   operator the call must reach.
//   §22.6 (v0.377): "Parameters match operands in order" — the operator's
//   parameter at the type-parameter operand's position is the interface's own
//   recurrence parameter, and the parameter at the OTHER position matches the
//   other operand.
//
// BEFORE the fix the constraint dispatch required BOTH operands to be the
// SAME type parameter, so the whole class was refused: the call fell through
// to the built-in equality rule and codegen emitted an intrinsic comparison
// between a RECORD and a POINTER — malformed IR ("Both operands to ICmp
// instruction are not of the same type!"), a compiler abort.
//
// The cure is where the operator path differs from the method path: the
// constraint dispatch's shape rule (sema) and the conforming type's own
// declaration of the operator (codegen). The argument conversion is NOT
// re-written — the operator's arguments are converted by the ONE helper every
// operator call site uses (`fitUserOperatorArgs`).
//
// Each row asserts the exact stdout: the operator's body READS both operands
// (`a.X = b.Count`), so an operand that never reached the operator cannot
// hide behind a constant.

#include <string>

#include "support/aot_support.hpp"   // runAot, runAotChecked
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own declarations: the constraint interface declares a STATIC
// `=` / `<>` whose FIRST parameter is the interface's recurrence parameter
// and whose SECOND is an `Array<int>`.
const std::string kConstraint =
    "public interface IEqa<TSelf>\n"
    "  static operator =(a: TSelf, b: Array<int>): bool;\n"
    "  static operator <>(a: TSelf, b: Array<int>): bool;\n"
    "end IEqa;\n";

// The conforming type's own declaration of the operator (§25.2: "bound at
// instantiation to the conforming type's own declarations").
const std::string kConforming =
    "public record V(X: int): IEqa<V>\n"
    "  public static method operator =(a: V, b: Array<int>): bool => a.X = b.Count;\n"
    "  public static method operator <>(a: V, b: Array<int>): bool => a.X <> b.Count;\n"
    "end V;\n";

// The same shape with the type parameter on the RIGHT of the operator's
// parameter list — §25.2's "matched in order" is positional, so the
// constraint may name the type parameter on either side.
const std::string kConstraintRight =
    "public interface IEqb<TSelf>\n"
    "  static operator =(a: Array<int>, b: TSelf): bool;\n"
    "  static operator <>(a: Array<int>, b: TSelf): bool;\n"
    "end IEqb;\n";

const std::string kConformingRight =
    "public record W(X: int): IEqb<W>\n"
    "  public static method operator =(a: Array<int>, b: W): bool => b.X = a.Count;\n"
    "  public static method operator <>(a: Array<int>, b: W): bool => b.X <> a.Count;\n"
    "end W;\n";

// The PRE-#11470 shape: the constraint's operator takes the recurrence
// parameter at BOTH positions (§2.19's `static operator +(a: T, b: T): R`).
// The control says the shape that worked before still works.
const std::string kSameConstraint =
    "public interface ISame<TSelf>\n"
    "  static operator =(a: TSelf, b: TSelf): bool;\n"
    "  static operator <>(a: TSelf, b: TSelf): bool;\n"
    "end ISame;\n";

const std::string kSameConforming =
    "public record U(X: int): ISame<U>\n"
    "  public static method operator =(a: U, b: U): bool => a.X = b.X;\n"
    "  public static method operator <>(a: U, b: U): bool => a.X <> b.X;\n"
    "  public method Equals(o: U): bool => X = o.X;\n"
    "  public override method GetHashCode(): int => X;\n"
    "end U;\n";

std::string program(const std::string& decls, const std::string& mainBody) {
    return std::string("module M;\n") + "import System;\n" +
           "import System.Collections.Generic;\n" + decls +
           "public class Program\n"
           "  public static method Main(): int\n" + mainBody +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string runOut(const std::string& src) {
    auto r = runAotChecked(src);
    if (!r.ran) {
        std::string s = "DID NOT RUN:";
        for (const auto& d : r.diagnostics.diagnostics())
            if (d.severity == bezel::Severity::Error) s += " | " + d.message;
        return s;
    }
    return r.stdoutText + "exit=" + std::to_string(r.exitCode);
}

}  // namespace

// ---- the issue's own repro, verbatim ---------------------------------------

// The type-parameter operand is on the LEFT and the collection operand on the
// RIGHT. Before the fix the compiler aborted with malformed IR; the operator's
// body answers `a.X = b.Count` — `2 = 2` — so `True`.
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, issue_repro_verbatim) {
    BEZEL_EXPECT_EQ(runOut(program(
        kConstraint + kConforming +
        "public class G\n"
        "  public static method OpT<T>(t: T, xs: Array<int>): bool where T: IEqa<T> => t = xs;\n"
        "end G;\n",
        "    using var xs: Array<int> := [1, 2];\n"
        "    Console.WriteLine(G.OpT<V>(new V(2), xs).ToString());\n")),
        std::string("True\nexit=0"));
}

// The same call with a COLLECTION LITERAL in place of the local: the literal
// is typed against the operator's parameter (§15.4), so the operator reads
// `b.Count` = 2 and the answers are `True` (2 = 2) and `False` (3 = 2).
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, collection_literal_operand) {
    BEZEL_EXPECT_EQ(runOut(program(
        kConstraint + kConforming +
        "public class G\n"
        "  public static method OpL<T>(t: T): bool where T: IEqa<T> => t = [1, 2];\n"
        "end G;\n",
        "    Console.WriteLine(G.OpL<V>(new V(2)).ToString() + G.OpL<V>(new V(3)).ToString());\n")),
        std::string("TrueFalse\nexit=0"));
}

// The `<>` member of the same constraint: `2 <> 2` is false.
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, neq_through_the_constraint) {
    BEZEL_EXPECT_EQ(runOut(program(
        kConstraint + kConforming +
        "public class G\n"
        "  public static method OpN<T>(t: T, xs: Array<int>): bool where T: IEqa<T> => t <> xs;\n"
        "end G;\n",
        "    using var xs: Array<int> := [1, 2];\n"
        "    Console.WriteLine(G.OpN<V>(new V(2), xs).ToString());\n")),
        std::string("False\nexit=0"));
}

// The type parameter on the RIGHT of the OPERATOR's parameter list: §25.2's
// "matched in order" is positional, so the constraint may name the type
// parameter on either side — and the call's operands are matched the same
// way.
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, type_parameter_on_the_right) {
    BEZEL_EXPECT_EQ(runOut(program(
        kConstraintRight + kConformingRight +
        "public class G\n"
        "  public static method OpR<T>(xs: Array<int>, t: T): bool where T: IEqb<T> => xs = t;\n"
        "end G;\n",
        "    using var xs: Array<int> := [1, 2];\n"
        "    Console.WriteLine(G.OpR<W>(xs, new W(2)).ToString());\n")),
        std::string("True\nexit=0"));
}

// ---- which declaration the call binds to -----------------------------------

// The conforming type declares SEVERAL overloads of the token (§25.2: "the
// candidate set is the union of the `operator <op>` overloads"), and the
// constraint names ONE of them: `static operator =(a: TSelf, b: long)`. The
// call binds to the declaration that IMPLEMENTS the constraint's operator —
// the one whose parameters are the interface member's own — and not to the
// first declaration of the token. The decoy overload's body is written so
// that the two answers DIFFER, so a call that reached the decoy would print
// another answer. The static METHOD twin reads the same operand and answers
// the same, so the row also says the two paths agree.
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, binds_the_interface_declaration) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public interface IEq<TSelf>\n"
        "  static operator =(a: TSelf, b: long): bool;\n"
        "  static operator <>(a: TSelf, b: long): bool;\n"
        "  static method Twin(a: TSelf, b: long): bool;\n"
        "end IEq;\n"
        "public record W(X: int): IEq<W>\n"
        "  public static method operator =(a: W, b: uint): bool => a.X = 9;\n"
        "  public static method operator <>(a: W, b: uint): bool => a.X <> 9;\n"
        "  public static method operator =(a: W, b: long): bool => a.X = b.ToString().Length;\n"
        "  public static method operator <>(a: W, b: long): bool => a.X <> b.ToString().Length;\n"
        "  public static method Twin(a: W, b: long): bool => a.X = b.ToString().Length;\n"
        "end W;\n"
        "public class G\n"
        "  public static method Op<T>(t: T, n: int): bool where T: IEq<T> => t = n;\n"
        "  public static method OpTwin<T>(t: T, n: int): bool where T: IEq<T> => T.Twin(t, n);\n"
        "end G;\n",
        "    var n := 42;\n"
        "    Console.WriteLine($\"op={G.Op<W>(new W(2), n).ToString()}\");\n"
        "    Console.WriteLine($\"twin={G.OpTwin<W>(new W(2), n).ToString()}\");\n")),
        std::string("op=True\ntwin=True\nexit=0"));
}

// The conforming type declares a `=` overload for a type the operand does NOT
// have: the constraint names `static operator =(a: TSelf, b: long)` and the
// call's other operand is an `int`. The call binds to the declaration that
// implements the constraint's operator — the `long` one — so the operand's
// own type never picks the `string` overload (which the call could not even
// be given: an `int` is not a `string`).
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, operand_type_does_not_pick_the_overload) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public interface IEq<TSelf>\n"
        "  static operator =(a: TSelf, b: long): bool;\n"
        "  static operator <>(a: TSelf, b: long): bool;\n"
        "end IEq;\n"
        "public record W(X: int): IEq<W>\n"
        "  public static method operator =(a: W, b: string): bool => a.X = b.Length;\n"
        "  public static method operator <>(a: W, b: string): bool => a.X <> b.Length;\n"
        "  public static method operator =(a: W, b: long): bool => a.X = b.ToString().Length;\n"
        "  public static method operator <>(a: W, b: long): bool => a.X <> b.ToString().Length;\n"
        "end W;\n"
        "public class G\n"
        "  public static method Op<T>(t: T): bool where T: IEq<T> => t = 42;\n"
        "end G;\n",
        "    Console.WriteLine(G.Op<W>(new W(2)).ToString());\n")),
        std::string("True\nexit=0"));
}

// §14.1: two overloads whose parameters are instantiations of ONE generic
// class are told apart by the type arguments, and a parameter that the
// conforming type writes with its own type parameter is read at the
// instantiation (`Array<E>` of `W<string>` is `Array<string>`).
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, overloads_over_one_generic_class) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public interface IAdd<TSelf, U>\n"
        "  static operator +(a: TSelf, b: U): string;\n"
        "end IAdd;\n"
        "public record V(S: string): IAdd<V, Array<string>>\n"
        "  public static method operator +(a: V, b: Array<int>): string => a.S + \"int\";\n"
        "  public static method operator +(a: V, b: Array<string>): string => a.S + b[0];\n"
        "end V;\n"
        "public record W<E>(A: int): IAdd<W<E>, Array<E>>\n"
        "  public static method operator +(a: W<E>, b: Array<int>): string => \"int\";\n"
        "  public static method operator +(a: W<E>, b: Array<E>): string => \"E\" + b.Count.ToString();\n"
        "end W;\n"
        "public class G\n"
        "  public static method P<T, U>(t: T, u: U): string where T: IAdd<T, U> => t + u;\n"
        "end G;\n",
        "    using var a: Array<string> := [\"q\", \"r\"];\n"
        "    Console.WriteLine(G.P<V, Array<string>>(new V(\"v\"), a));\n"
        "    Console.WriteLine(G.P<W<string>, Array<string>>(new W<string>(1), a));\n")),
        std::string("vq\nE2\nexit=0"));
}

// ---- controls (green before the fix) ---------------------------------------

// The operator reached DIRECTLY, on the conforming type: the same operator,
// the same body, the same answer. The control says the conforming type's own
// declaration was always reachable — the fix is about the way the call
// REACHES it.
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, operator_reached_directly) {
    BEZEL_EXPECT_EQ(runOut(program(
        kConstraint + kConforming,
        "    using var xs: Array<int> := [1, 2];\n"
        "    Console.WriteLine((new V(2) = xs).ToString());\n")),
        std::string("True\nexit=0"));
}

// The PRE-#11470 shape — the constraint's operator takes the recurrence
// parameter at BOTH positions — still dispatches.
BEZEL_TEST(codegen_constraint_operator_mixed_operand_11470, both_operands_the_type_parameter) {
    BEZEL_EXPECT_EQ(runOut(program(
        kSameConstraint + kSameConforming +
        "public class G\n"
        "  public static method OpS<T>(t: T, u: T): bool where T: ISame<T> => t = u;\n"
        "end G;\n",
        "    Console.WriteLine(G.OpS<U>(new U(2), new U(2)).ToString());\n")),
        std::string("True\nexit=0"));
}
