// Regression tests for #10907: a member of a constructed generic class, used
// on a receiver whose type is a type parameter bounded by that class
// (`x: T where T: Base<string>`), was lowered at the class's erased `W`, the
// §14.1 `i32` placeholder. The program printed 0, or the module failed IR
// verification.
//
// §14.2 (v0.366): `where T: SomeClass` admits "SomeClass (the class itself and
// its descendants)", and the body may use the bound's members. §14.1: the
// bound `Base<string>` is an instantiation, so its member of type `W` is a
// `string` there. §12: a derived class inherits that member at the type
// arguments its base clause writes.
//
// The rows that were right before the fix (`Base<int>`, a receiver typed
// `Base<string>`, a non-generic base) are corpus candidates, not rows here.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotModulesChecked;

namespace {

const char* const kClasses =
    "module P;\n"
    "public class Base<W>\n"
    "  public V: W;\n"
    "  public virtual method Get(): W => this.V;\n"
    "  public method GetN(): W => this.V;\n"
    "  public property PV: W => this.V;\n"
    "  public property [i: int]: W => this.V;\n"
    "  public property B: W\n"
    "    get => do\n"
    "      return this.V;\n"
    "    end;\n"
    "    set(value) => do\n"
    "      this.V := value;\n"
    "    end;\n"
    "  end B;\n"
    "  public method Set(v: W)\n"
    "    this.V := v;\n"
    "  end Set;\n"
    "  public constructor(v: W) this.V := v; end constructor;\n"
    "end Base;\n"
    "public class D: Base<string>\n"
    "  public constructor(v: string) base(v); end constructor;\n"
    "end D;\n"
    "public class D2: D\n"
    "  public constructor(v: string) base(v); end constructor;\n"
    "end D2;\n"
    "public class DL: Base<long>\n"
    "  public constructor(v: long) base(v); end constructor;\n"
    "end DL;\n"
    "public class DG<A>: Base<A>\n"
    "  public constructor(v: A) base(v); end constructor;\n"
    "end DG;\n";

// Declares `decls` next to the classes above and prints `call`, where `x` is
// `receiver`.
void expectPrints(const std::string& decls, const std::string& receiver,
                  const std::string& call, const std::string& out) {
    const JitResult r = runAot(std::string(kClasses) + decls +
                               "public class Program\n"
                               "  public static method Main(): int\n"
                               "    using var x := " + receiver + ";\n"
                               "    Console.WriteLine(" + call + ");\n"
                               "    return 0;\n"
                               "  end Main;\n"
                               "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out + "\n");
}

// `G.L<T>(x: T): result where T: bound`, with `body` after the header.
std::string genericMethod(const std::string& bound, const std::string& result,
                          const std::string& body) {
    return "public class G\n"
           "  public static method L<T>(x: T): " + result +
           " where T: " + bound + body + ";\n"
           "end G;\n";
}

void expectReads(const std::string& bound, const std::string& result,
                 const std::string& expr, const std::string& receiver,
                 const std::string& out) {
    expectPrints(genericMethod(bound, result, " => " + expr), receiver,
                 "G.L(x)", out);
}

}  // namespace

// ── The issue's table ────────────────────────────────────────────────────────

BEZEL_TEST(class_bound_member_spec_14_2_10907, issue_repro_virtual_method) {
    expectReads("Base<string>", "string", "x.Get()", "new D(\"abc\")", "abc");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, property) {
    expectReads("Base<string>", "string", "x.PV", "new D(\"abc\")", "abc");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, field) {
    expectReads("Base<string>", "string", "x.V", "new D(\"abc\")", "abc");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, bound_is_the_derived_class) {
    expectReads("D", "string", "x.Get()", "new D(\"abc\")", "abc");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, long_virtual_method) {
    expectReads("Base<long>", "long", "x.Get()", "new DL(7000000000)",
                "7000000000");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, long_non_virtual_method) {
    expectReads("Base<long>", "long", "x.GetN()", "new DL(7000000000)",
                "7000000000");
}

// These three did not compile: the erased template of `L` failed IR
// verification.
BEZEL_TEST(class_bound_member_spec_14_2_10907, member_of_virtual_result) {
    expectReads("Base<string>", "int", "x.Get().Length", "new D(\"abc\")", "3");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, member_of_non_virtual_result) {
    expectReads("Base<string>", "int", "x.GetN().Length", "new D(\"abc\")",
                "3");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, result_in_a_local) {
    expectPrints(genericMethod("Base<string>", "string",
                               "\n"
                               "    var s: string := x.Get();\n"
                               "    return s;\n"
                               "  end L"),
                 "new D(\"abc\")", "G.L(x)", "abc");
}

// ── Other base chains ────────────────────────────────────────────────────────

BEZEL_TEST(class_bound_member_spec_14_2_10907, two_level_chain) {
    expectReads("Base<string>", "string", "x.Get() + x.PV", "new D2(\"abc\")",
                "abcabc");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, bound_is_a_generic_derived_class) {
    expectReads("DG<string>", "string", "x.Get() + x.PV",
                "new DG<string>(\"abc\")", "abcabc");
}

// The bound's argument is another type parameter of the method.
BEZEL_TEST(class_bound_member_spec_14_2_10907, bound_argument_is_a_parameter) {
    expectPrints("public class G\n"
                 "  public static method L<T, K>(x: T, k: K): K"
                 " where T: Base<K> => x.Get();\n"
                 "end G;\n",
                 "new D(\"abc\")", "G.L(x, \"k\")", "abc");
}

// §14.2 *Type-parameter bounds*: `T` reaches the class through `U`.
BEZEL_TEST(class_bound_member_spec_14_2_10907, bound_through_a_parameter) {
    expectPrints("public class G\n"
                 "  public static method L<U, T>(x: T, u: U): int"
                 " where U: Base<string> where T: U => x.Get().Length;\n"
                 "end G;\n",
                 "new D2(\"abc\")", "G.L(x, x)", "3");
}

// The type argument is the bound itself. The method was right before the fix,
// the field and the property were not.
BEZEL_TEST(class_bound_member_spec_14_2_10907, argument_is_the_bound) {
    expectReads("Base<string>", "string", "$\"{x.V}/{x.PV}\"",
                "new Base<string>(\"abc\")", "abc/abc");
}

// ── Other uses of the same receiver ──────────────────────────────────────────

BEZEL_TEST(class_bound_member_spec_14_2_10907, null_conditional_call) {
    expectPrints("public class G\n"
                 "  public static method L<T>(x: T?): string"
                 " where T: Base<string> => x?.Get() ?? \"none\";\n"
                 "end G;\n",
                 "new D(\"abc\")", "G.L(x)", "abc");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, indexer) {
    expectReads("Base<long>", "long", "x[0]", "new DL(7000000000)",
                "7000000000");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, argument_of_the_class_parameter) {
    expectPrints(genericMethod("Base<string>", "string",
                               "\n"
                               "    x.Set(\"new\");\n"
                               "    return x.Get();\n"
                               "  end L"),
                 "new D(\"abc\")", "G.L(x)", "new");
}

// §23.3: an accessor with a block body is a function of its own, so its reader
// and its writer each name the instantiation.
BEZEL_TEST(class_bound_member_spec_14_2_10907, block_form_getter) {
    expectReads("Base<string>", "string", "x.B", "new D(\"abc\")", "abc");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, block_form_setter) {
    expectPrints(genericMethod("Base<string>", "string",
                               "\n"
                               "    x.B := \"new\";\n"
                               "    return x.Get();\n"
                               "  end L"),
                 "new D(\"abc\")", "G.L(x)", "new");
}

// The 5 alone was right before the fix, when setter and getter shared the
// erased slot; it is wrong again if only one of them is bound. The second value
// does not fit that slot.
BEZEL_TEST(class_bound_member_spec_14_2_10907, block_form_write_then_read) {
    expectPrints(genericMethod("Base<long>", "string",
                               "\n"
                               "    x.B := 5;\n"
                               "    var first := x.B;\n"
                               "    x.B := 7000000000;\n"
                               "    return $\"{first}/{x.B}\";\n"
                               "  end L"),
                 "new DL(1)", "G.L(x)", "5/7000000000");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, block_form_compound_assignment) {
    expectPrints(genericMethod("Base<long>", "long",
                               "\n"
                               "    x.B += 5;\n"
                               "    return x.B;\n"
                               "  end L"),
                 "new DL(7000000000)", "G.L(x)", "7000000005");
}

// The parameter belongs to the class, and an accessor body reads the member.
BEZEL_TEST(class_bound_member_spec_14_2_10907, accessor_of_a_generic_class) {
    expectPrints("public class H<T> where T: Base<string>\n"
                 "  protected _x: T;\n"
                 "  public constructor(x: T)\n"
                 "    this._x := x;\n"
                 "  end constructor;\n"
                 "  public virtual property N: int => this._x.Get().Length;\n"
                 "end H;\n"
                 "public class G\n"
                 "  public static method L(x: D): int\n"
                 "    using var h := new H<D>(x);\n"
                 "    return h.N;\n"
                 "  end L;\n"
                 "end G;\n",
                 "new D(\"abc\")", "G.L(x)", "3");
}

// ── Consumers that read the member's type (#10878) ───────────────────────────

BEZEL_TEST(class_bound_member_spec_14_2_10907, field_returned_by_a_lambda) {
    expectPrints("public class G\n"
                 "  public static method L<T>(x: T): string where T: Base<long>\n"
                 "    var f := lambda() => x.V;\n"
                 "    return $\"{f()}\";\n"
                 "  end L;\n"
                 "end G;\n",
                 "new DL(7000000001L)", "G.L(x)", "7000000001");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, indexer_returned_by_a_lambda) {
    expectPrints("public class G\n"
                 "  public static method L<T>(x: T): string where T: Base<long>\n"
                 "    var f := lambda() => x[0];\n"
                 "    return $\"{f()}\";\n"
                 "  end L;\n"
                 "end G;\n",
                 "new DL(7000000001L)", "G.L(x)", "7000000001");
}

BEZEL_TEST(class_bound_member_spec_14_2_10907, property_reference) {
    expectPrints("public class G\n"
                 "  public static method L<T>(x: T): string where T: Base<long>\n"
                 "    var f: () -> long := x.PV;\n"
                 "    return $\"{f()}\";\n"
                 "  end L;\n"
                 "end G;\n",
                 "new DL(7000000001L)", "G.L(x)", "7000000001");
}

// At a function type `K` this is still a reference, not a read of the property.
BEZEL_TEST(class_bound_member_spec_14_2_10907,
           property_reference_at_a_function_type) {
    expectPrints("public class G\n"
                 "  public static method Seven(): int => 7;\n"
                 "  public static method L<T, K>(x: T, k: K): K where T: Base<K>\n"
                 "    var g: () -> K := x.PV;\n"
                 "    return g();\n"
                 "  end L;\n"
                 "  public static method Run(x: Base<() -> int>): int\n"
                 "    var f := G.L<Base<() -> int>, () -> int>(x, G.Seven);\n"
                 "    return f();\n"
                 "  end Run;\n"
                 "end G;\n",
                 "new Base<() -> int>(G.Seven)", "G.Run(x)", "7");
}

// The receiver is itself a member read through a bound.
BEZEL_TEST(class_bound_member_spec_14_2_10907, nested_bound_store_then_read) {
    expectPrints("public class Out<U>\n"
                 "  public X: U;\n"
                 "  public constructor(x: U) this.X := x; end constructor;\n"
                 "end Out;\n"
                 "public class G\n"
                 "  public static method L<T, U>(o: T, u: U): string\n"
                 "      where T: Out<U> where U: Base<long>\n"
                 "    o.X.V := 7000000005L;\n"
                 "    return $\"{o.X.V}\";\n"
                 "  end L;\n"
                 "  public static method Run(x: DL): string\n"
                 "    using var o := new Out<DL>(x);\n"
                 "    return G.L(o, x);\n"
                 "  end Run;\n"
                 "end G;\n",
                 "new DL(1L)", "G.Run(x)", "7000000005");
}

// ── A stored string parameter (§28.9) ────────────────────────────────────────

namespace {

// The store took no reference of its own, so the caller and the object both
// released the one the argument carried.
const char* const kStore =
    "public class G\n"
    "  public static method L<T>(x: T, s: string) where T: Base<string>\n"
    "    x.V := s;\n"
    "  end L;\n"
    "end G;\n";

const char* const kStoreMain =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0..<100 do\n"
    "      using var x := new D(\"a\" + i.ToString());\n"
    "      G.L(x, \"new\" + i.ToString());\n"
    "      total := total + x.V.Length;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// 10 one-digit and 90 two-digit suffixes after "new": 40 + 450.
void expectStoredOnce(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "490\n");
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "Sanitizer"));
}

}  // namespace

BEZEL_TEST(class_bound_member_spec_14_2_10907, stored_string_parameter) {
    expectStoredOnce(runAotChecked(std::string(kClasses) + kStore + kStoreMain));
}

BEZEL_TEST(class_bound_member_spec_14_2_10907,
           stored_string_parameter_in_an_imported_body) {
    std::string lib = std::string(kClasses) + kStore;
    lib.replace(0, std::string("module P;").size(), "module Lib;");
    expectStoredOnce(runAotModulesChecked(
        {{"Lib", lib},
         {"App", "module App;\nimport Lib;\n" + std::string(kStoreMain)}},
        "App"));
}

// ── A property that holds a function ─────────────────────────────────────────

// The read was lowered as a reference to the property (§27.6), so the call
// returned the held function and the program crashed or printed nothing. It is
// refused until the read itself is lowered at the bound.
BEZEL_TEST(class_bound_member_spec_14_2_10907,
           function_valued_property_is_refused) {
    const JitResult r = runAot(
        std::string(kClasses) +
        "public class G\n"
        "  public static method Mk(): string => \"k\" + 1.ToString();\n"
        "  public static method L<T>(x: T) where T: Base<() -> string>\n"
        "    Console.WriteLine(x.B());\n"
        "  end L;\n"
        "end G;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var x := new Base<() -> string>(G.Mk);\n"
        "    G.L(x);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "reading the function-valued property"));
}

// ── A bound that names a type parameter ──────────────────────────────────────

// §14.2: "the bound is read at the instantiation". The bound's argument is the
// template's own parameter here, so it tells the erased template nothing. The
// first form of #10907 bound it to the placeholder type, and these valid
// programs stopped in IR verification.
BEZEL_TEST(class_bound_member_spec_14_2_10907,
           bound_that_names_a_type_parameter_spec_14_2) {
    const JitResult r = runAotChecked(
        "module P;\n"
        "public class IP<A>\n"
        "  public virtual method G(b: A): string => \"base\";\n"
        "end IP;\n"
        "public class S: IP<string>\n"
        "  public override method G(b: string): string => b;\n"
        "end S;\n"
        "public class L: IP<long>\n"
        "  public override method G(b: long): string => b.ToString();\n"
        "end L;\n"
        "public class M\n"
        "  public static method H<X, Z>(x: X, b: Z): string\n"
        "    where X: IP<Z> => x.G(b);\n"
        "end M;\n"
        "public class C<X, Z> where X: IP<Z>\n"
        "  public static method H(x: X, b: Z): string => x.G(b);\n"
        "end C;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var s := new S();\n"
        "    using var l := new L();\n"
        "    Console.WriteLine(M.H<S, string>(s, \"s\" + 1.ToString()));\n"
        "    Console.WriteLine(M.H<L, long>(l, 5000000000L));\n"
        "    Console.WriteLine(C<S, string>.H(s, \"c\" + 2.ToString()));\n"
        "    Console.WriteLine(C<L, long>.H(l, 6000000000L));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "s1\n5000000000\nc2\n6000000000\n");
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "Sanitizer"));
}
