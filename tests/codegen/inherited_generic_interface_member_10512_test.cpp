// Regression tests for #10512: a member INHERITED from a generic interface
// (`IChild<T>: IGet<T>`) called through an interface-typed receiver
// (`e: IChild<string>`) was lowered against the ERASED type-parameter
// placeholder (`int`, an `i32`) instead of the instantiation's substitution
// (`string`, a pointer) — a silent wrong-code lowering that SEGVs at run time.
//
// Spec §14.1 (v0.361, "monomorphization"): a generic body is specialized
// "with each type parameter replaced by the supplied type argument", and
// §11.2 (*Generic members*): "The interface's substitution maps each of the
// interface's type parameters to the implementing type's argument". The
// substitution of an INHERITED member is the one the inheritance chain
// induces (`IChild<string>` -> `IGet<string>`), and it is the substitution the
// call site must use: the concrete implementor's signature is
// `define ptr @"bz$M.CC$Get"(ptr %0, ptr %1)` — a POINTER result — while the
// erased slot call was `call i32 %ifn(ptr %14, ptr %15)`, an `i32` result the
// next call then dereferenced as a `bz_string*` (the SEGV).
//
// BEFORE the fix (MEASURED on r30-c1 @ 05f5c3dc8, the base of this lane):
//   * the two-level `string` repro printed `443106256xygo` instead of `xygo`,
//     and its ASan build died with "SEGV ... in bz$M.CC$Other";
//   * the three-level chain, the diamond and the `long` / `double` type
//     arguments were REJECTED at compile time ("operator `+` is not defined
//     for type `?`") — the inherited member's result was typed `?`, the
//     unresolved form;
//   * the `record` type argument, the inherited PROPERTY and the inherited
//     INDEXER each failed IR verification ("Function return type does not
//     match operand type of return inst!") or crashed.
//
// The rows below pin the SHAPE of the substitution, one per chain arity, per
// type-argument kind, and per member kind (method / property / indexer).

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro: the inherited member `Get` is declared on
// `IGet<T>`, reached through `IChild<string>`.
const char* ICHILD =
    "module M;\n"
    "public interface IGet<T>\n"
    "  method Get(x: T): T;\n"
    "end IGet;\n"
    "public interface IChild<T>: IGet<T>\n"
    "  method Other(x: T): T;\n"
    "end IChild;\n"
    "public class CC: IChild<string>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(x: string): string return x + \"g\"; end Get;\n"
    "  public method Other(x: string): string return x + \"o\"; end Other;\n"
    "end CC;\n";

}  // namespace

// THE BUG: the inherited member's signature must be substituted through the
// inheritance chain at the call site. §14.1 / §11.2: `IChild<string>` inherits
// `IGet<string>`, so `e.Get(s)` runs `Get(x: string): string` — the
// instantiation's `string` (a pointer), never the erased `int` placeholder.
//
// RED on the base: stdout `443106256xygo` (the `int` placeholder read as a
// `bz_string*`), and the ASan build SEGVs in `bz$M.CC$Other`.
//
// The expected stdout: `a` is `s + "g"` = "xyg" and `b` is `a + "o"` =
// "xygo", so `$"{a}{b}"` is "xygxygo".
BEZEL_TEST(inherited_generic_interface_member_10512,
           issue_repro_spec_14_1_11_2_substitutes_through_the_chain) {
    auto r = runAot(std::string(ICHILD) +
        "public class Prog\n"
        "  static method C(e: IChild<string>, s: string): string\n"
        "    var a := e.Get(s);\n"
        "    var b := e.Other(a);\n"
        "    return $\"{a}{b}\";\n"
        "  end C;\n"
        "  public static method Main(): int\n"
        "    var cc := new CC();\n"
        "    var x := \"x\" + \"y\";\n"
        "    for var i in 0..<200 do\n"
        "      if i = 199 then Console.WriteLine(C(cc, x)); end if;\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("xygxygo\n"));
}

// A THREE-level chain (`IC<T>: IB<T>: IA<T>`): the substitution is threaded
// through every link. RED on the base: the result was typed `?`, so the `+`
// was refused ("operator `+` is not defined for type `?`").
BEZEL_TEST(inherited_generic_interface_member_10512,
           three_level_chain_spec_14_1_threads_every_link) {
    auto r = runAot(
        "module M;\n"
        "public interface IA<T>\n"
        "  method A(x: T): T;\n"
        "end IA;\n"
        "public interface IB<T>: IA<T>\n"
        "  method B(x: T): T;\n"
        "end IB;\n"
        "public interface IC<T>: IB<T>\n"
        "  method C(x: T): T;\n"
        "end IC;\n"
        "public class CC: IC<string>\n"
        "  public constructor() end constructor;\n"
        "  public method A(x: string): string return x + \"a\"; end A;\n"
        "  public method B(x: string): string return x + \"b\"; end B;\n"
        "  public method C(x: string): string return x + \"c\"; end C;\n"
        "end CC;\n"
        "public class Prog\n"
        "  static method Go(e: IC<string>, s: string): string\n"
        "    return e.A(s) + e.B(s) + e.C(s);\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Go(new CC(), \"x\"));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("xaxbxc\n"));
}

// A DIAMOND (`ITop<T>: ILeft<T>, IRight<T>`, both extending `IBase<T>`): the
// declaring interface is reached through TWO paths, and both compose the same
// instantiation (§11.2 requires every path to agree). RED on the base: the
// result was typed `?`.
BEZEL_TEST(inherited_generic_interface_member_10512,
           diamond_chain_spec_11_2_reaches_the_declaring_interface) {
    auto r = runAot(
        "module M;\n"
        "public interface IBase<T>\n"
        "  method Base(x: T): T;\n"
        "end IBase;\n"
        "public interface ILeft<T>: IBase<T>\n"
        "  method Left(x: T): T;\n"
        "end ILeft;\n"
        "public interface IRight<T>: IBase<T>\n"
        "  method Right(x: T): T;\n"
        "end IRight;\n"
        "public interface ITop<T>: ILeft<T>, IRight<T>\n"
        "  method Top(x: T): T;\n"
        "end ITop;\n"
        "public class CC: ITop<string>\n"
        "  public constructor() end constructor;\n"
        "  public method Base(x: string): string return x + \"b\"; end Base;\n"
        "  public method Left(x: string): string return x + \"l\"; end Left;\n"
        "  public method Right(x: string): string return x + \"r\"; end Right;\n"
        "  public method Top(x: string): string return x + \"t\"; end Top;\n"
        "end CC;\n"
        "public class Prog\n"
        "  static method Go(e: ITop<string>, s: string): string\n"
        "    return e.Base(s) + e.Left(s) + e.Right(s) + e.Top(s);\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Go(new CC(), \"x\"));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("xbxlxrxt\n"));
}

// A VALUE type argument (`long`): the placeholder `int` is an `i32` and the
// instantiation's `long` an `i64` — the width the erased call got wrong.
// RED on the base: the result was typed `?`.
BEZEL_TEST(inherited_generic_interface_member_10512,
           long_type_argument_spec_14_1_carries_the_instantiation_width) {
    auto r = runAot(
        "module M;\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "end IGet;\n"
        "public interface IChild<T>: IGet<T>\n"
        "  method Other(x: T): T;\n"
        "end IChild;\n"
        "public class CC: IChild<long>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(x: long): long return x + 1L; end Get;\n"
        "  public method Other(x: long): long return x + 2L; end Other;\n"
        "end CC;\n"
        "public class Prog\n"
        "  static method Go(e: IChild<long>, s: long): long\n"
        "    return e.Get(s) + e.Other(s);\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Go(new CC(), 10L).ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("23\n"));
}

// A FLOAT type argument (`double`): the placeholder `int` is an `i32` and the
// instantiation's `double` a floating-point value — a different ABI again.
// RED on the base: the result was typed `?`.
BEZEL_TEST(inherited_generic_interface_member_10512,
           double_type_argument_spec_14_1_carries_the_instantiation_abi) {
    auto r = runAot(
        "module M;\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "end IGet;\n"
        "public interface IChild<T>: IGet<T>\n"
        "  method Other(x: T): T;\n"
        "end IChild;\n"
        "public class CC: IChild<double>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(x: double): double return x + 1.0; end Get;\n"
        "  public method Other(x: double): double return x + 2.0; end Other;\n"
        "end CC;\n"
        "public class Prog\n"
        "  static method Go(e: IChild<double>, s: double): double\n"
        "    return e.Get(s) + e.Other(s);\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Go(new CC(), 10.0).ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("23\n"));
}

// A RECORD type argument: the placeholder `int` is an `i32` and the
// instantiation's record a STRUCT — the erased call returned an `i32` where
// the record's `{ i32 }` aggregate belongs. RED on the base: "IR
// verification failed" ("Function return type does not match operand type of
// return inst!").
BEZEL_TEST(inherited_generic_interface_member_10512,
           record_type_argument_spec_14_1_carries_the_instantiation_layout) {
    auto r = runAot(
        "module M;\n"
        "public record Pt(X: int);\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "end IGet;\n"
        "public interface IChild<T>: IGet<T>\n"
        "  method Other(x: T): T;\n"
        "end IChild;\n"
        "public class CC: IChild<Pt>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(x: Pt): Pt return new Pt(x.X + 1); end Get;\n"
        "  public method Other(x: Pt): Pt return new Pt(x.X + 2); end Other;\n"
        "end CC;\n"
        "public class Prog\n"
        "  static method Go(e: IChild<Pt>, s: Pt): Pt\n"
        "    return e.Get(s);\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    var r := Go(new CC(), new Pt(10));\n"
        "    Console.WriteLine(r.X.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("11\n"));
}

// An inherited PROPERTY (§23.2): the property's TYPE is the interface's `T`,
// so the same substitution applies to the property read. RED on the base:
// "IR verification failed".
BEZEL_TEST(inherited_generic_interface_member_10512,
           inherited_property_spec_23_2_substitutes_through_the_chain) {
    auto r = runAot(
        "module M;\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "  readonly property Val: T;\n"
        "end IGet;\n"
        "public interface IChild<T>: IGet<T>\n"
        "  method Other(x: T): T;\n"
        "end IChild;\n"
        "public class CC: IChild<string>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(x: string): string return x + \"g\"; end Get;\n"
        "  public method Other(x: string): string return x + \"o\"; end Other;\n"
        "  public property Val: string => \"V\";\n"
        "end CC;\n"
        "public class Prog\n"
        "  static method Go(e: IChild<string>): string\n"
        "    return e.Val;\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Go(new CC()));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("V\n"));
}

// An inherited INDEXER (§23.4): the indexer's RESULT type is the interface's
// `T`. RED on the base: the program died with a SEGV.
BEZEL_TEST(inherited_generic_interface_member_10512,
           inherited_indexer_spec_23_4_substitutes_through_the_chain) {
    auto r = runAot(
        "module M;\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "  readonly property [i: int]: T;\n"
        "end IGet;\n"
        "public interface IChild<T>: IGet<T>\n"
        "  method Other(x: T): T;\n"
        "end IChild;\n"
        "public class CC: IChild<string>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(x: string): string return x + \"g\"; end Get;\n"
        "  public method Other(x: string): string return x + \"o\"; end Other;\n"
        "  public property [i: int]: string\n"
        "    get => \"I\" + i.ToString();\n"
        "  end;\n"
        "end CC;\n"
        "public class Prog\n"
        "  static method Go(e: IChild<string>): string\n"
        "    return e[1];\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Go(new CC()));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("I1\n"));
}
