// Cross-module and same-module codegen: spec section 29.11 (the vtable-backed
// view a collection, a lazy query or a user class takes at an `IEnumerable<T>`
// parameter), section 5.1 (the conversion), section 22.5 (argument passing),
// section 37.6 (*Unbound owned temporaries*: who disposes the view), v0.377.
// Issues 11458 (and its duplicate 7039) and 11436.
//
// Every call path converts the argument with `Emitter::wrapEnumerableArg`. On
// the base only plain, static, virtual, interface and imported METHOD calls and
// a SAME-module constructor did; every other path handed the callee the raw
// collection pointer, and the callee read a vtable that is not there (SEGV).
// The second suite is the same argument at a formal written `x: T`, which is an
// `IEnumerable<int>` only after substitution (section 14.1).
//
// Each row compiles one program twice, as one module and with the declarations
// in an imported module, runs both under generated-code ASan and LSan, and
// calls 200 times: 1 + 2 + 3 a call, 1200 in all.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectOutput(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    expectOutput(r, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

const std::string kImports = "import System;\nimport System.Collections;\n";

// What every program declares: the reader, and a user class yielding 1, 2, 3.
const std::string kCommon =
    "public class H\n"
    "  public static method Sum(x: IEnumerable<int>): int\n"
    "    var t := 0; for var q in x do t := t + q; end for; return t;\n"
    "  end Sum;\n"
    "end H;\n"
    "public class Box: IEnumerable<int>\n"
    "  public constructor() end constructor;\n"
    "  public method GetEnumerator(): IEnumerator<int>\n"
    "    yield return 1; yield return 2; yield return 3;\n"
    "  end GetEnumerator;\n"
    "end Box;\n";

std::string mainOf(const std::string& setup, const std::string& body) {
    return "public class Program\n"
           "  public static method Main(): int\n"
           "    var n := 0;\n"
           "    " + setup + "\n"
           "    for var i in 0..<200 do\n"
           "      " + body + "\n"
           "    end for;\n"
           "    Console.WriteLine(n.ToString());\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::vector<ModuleSource> oneModule(const std::string& decls,
                                    const std::string& rest) {
    std::vector<ModuleSource> mods;
    mods.push_back(
        {"App", "module App;\n" + kImports + kCommon + decls + "\n" + rest});
    return mods;
}

std::vector<ModuleSource> twoModules(const std::string& decls,
                                     const std::string& rest) {
    std::vector<ModuleSource> mods;
    mods.push_back({"L", "module L;\n" + kImports + kCommon + decls + "\n"});
    mods.push_back({"App", "module App;\nimport L;\n" + kImports + rest});
    return mods;
}

// `appDecls`: declarations of the calling module in both forms.
void expectBothModules(const std::string& decls, const std::string& setup,
                       const std::string& body, const std::string& appDecls = "") {
    const std::string rest = appDecls + "\n" + mainOf(setup, body);
    expectClean(runAotModulesChecked(oneModule(decls, rest), "App"), "1200\n");
    expectClean(runAotModulesChecked(twoModules(decls, rest), "App"), "1200\n");
}

void expectSameModule(const std::string& decls, const std::string& setup,
                      const std::string& body) {
    expectClean(runAotModulesChecked(oneModule(decls, mainOf(setup, body)), "App"), "1200\n");
}

}  // namespace

// The issue's repro.
BEZEL_TEST(enumerable_view_argument_11458,
           issue_repro_imported_constructor_22_5) {
    std::vector<ModuleSource> mods;
    mods.push_back({"L", R"BZL(module L;
import System;
import System.Collections;
public class Base
  public constructor(xs: IEnumerable<int>)
    var t := 0;
    for var x in xs do t := t + x; end for;
    Console.WriteLine($"ie {t}");
  end constructor;
  public method SumE(xs: IEnumerable<int>): int
    var t := 0;
    for var x in xs do t := t + x; end for;
    return t;
  end SumE;
end Base;
)BZL"});
    mods.push_back({"App", R"BZL(module App;
import L;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    using var arr := new Array<int>(3);
    arr.Add(1); arr.Add(2); arr.Add(3);
    using var b := new L.Base(arr);
    using var b2 := new L.Base(arr);
    Console.WriteLine("m=" + b2.SumE(arr).ToString());
    return 0;
  end Main;
end Program;
)BZL"});
    expectClean(runAotModulesChecked(std::move(mods), "App"),
                 "ie 6\nie 6\nm=6\n");
}

// A named argument at an imported constructor.
BEZEL_TEST(enumerable_view_argument_11458,
           imported_constructor_named_argument_22_5) {
    expectBothModules(
        "public class C public N: int := 0;"
        " public constructor(x: IEnumerable<int>, k: int := 0)"
        " var t := 0; for var q in x do t := t + q; end for; N := t + k;"
        " end constructor; end C;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "using var c := new C(k := 0, x := a); n := n + c.N;");
}

// A nullable view parameter takes the same view.
BEZEL_TEST(enumerable_view_argument_11458,
           imported_constructor_nullable_parameter_7_2) {
    expectBothModules(
        "public class C public N: int := 0;"
        " public constructor(x: IEnumerable<int>?)"
        " var t := 0; if x <> null then for var q in x do t := t + q;"
        " end for; end if; N := t; end constructor; end C;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "using var c := new C(a); n := n + c.N;");
}

// `move q`: the wrapper owns the source and the callee disposes it, once.
BEZEL_TEST(enumerable_view_argument_11458,
           imported_constructor_owned_parameter_moved_source_37_6) {
    expectBothModules(
        "public class C public N: int := 0;"
        " public constructor(owned x: IEnumerable<int>) var t := 0; for"
        " var q in x do t := t + q; end for; N := t; end constructor;"
        " end C;",
        " ",
        "var q := new Box(); using var c := new C(move q); n := n + c.N;");
}

// The call is never reached: the wrapper is reclaimed on the unwind edge.
BEZEL_TEST(enumerable_view_argument_11458,
           imported_constructor_later_argument_throws_37_6) {
    expectBothModules(
        "public class C public N: int := 0;"
        " public constructor(owned x: IEnumerable<int>, k: int)"
        " var t := 0; for var q in x do t := t + q; end for; N := t + k;"
        " end constructor; end C; public class T"
        " public static method Bad(): int throw new Exception(\"e\");"
        " end Bad; end T;",
        " ",
        "try"
        " using var c := new C(new Box(), T.Bad()); n := n + c.N; catch "
        "e: Exception => n := n + 6; end try;");
}

// #11016: `c?.M(new Box())` at an imported `owned` parameter disposed it twice.
BEZEL_TEST(enumerable_view_argument_11458,
           imported_null_conditional_owned_parameter_37_6) {
    expectBothModules(
        "public class C public constructor() end constructor;"
        " public method M(owned x: IEnumerable<int>): int var t := 0; for"
        " var q in x do t := t + q; end for; return t; end M; end C;",
        "using var c: C? := new C();",
        "n := n + (c?.M(new Box()) ?? 0);");
}

// `base(a)`: the callee reads the view and keeps nothing.
BEZEL_TEST(enumerable_view_argument_11458,
           base_chain_call_reading_callee_12_8) {
    expectSameModule(
        "public class B public N: int := 0;"
        " public constructor(x: IEnumerable<int>) var t := 0; for"
        " var q in x do t := t + q; end for; N := t; end constructor;"
        " end B; public class D: B"
        " public constructor(a: Array<int>) base(a); end constructor;"
        " end D;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "using var c := new D(a); n := n + c.N;");
}

// `this(a, 0)`.
BEZEL_TEST(enumerable_view_argument_11458,
           this_chain_call_reading_callee_12_8) {
    expectBothModules(
        "public class D public N: int := 0;"
        " public constructor(x: IEnumerable<int>, k: int) var t := 0; for"
        " var q in x do t := t + q; end for; N := t + k; end constructor;"
        " public constructor(a: Array<int>) this(a, 0); end constructor;"
        " end D;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "using var c := new D(a); n := n + c.N;");
}

// `class D(a: Array<int>): B(a)`.
BEZEL_TEST(enumerable_view_argument_11458, inheritance_clause_argument_12_8) {
    expectSameModule(
        "public class B public N: int := 0;"
        " public constructor(x: IEnumerable<int>) var t := 0; for"
        " var q in x do t := t + q; end for; N := t; end constructor;"
        " end B; public class D(a: Array<int>): B(a) end D;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "using var c := new D(a); n := n + c.N;");
}

// The base constructor keeps the view through a local with a written type, and
// through a generic method's. The view leaks, as in the row above; what is
// pinned is that it was not freed under the object.
BEZEL_TEST(enumerable_view_argument_11458,
           base_chain_call_stored_alias_stays_valid_12_8) {
    for (const std::string store :
         {"var y: IEnumerable<int> := x; S := y;",
          "K.Keep<IEnumerable<int>>(C, x); S := C.V;"}) {
        const std::string decls =
            "public class Cell<T> public V: T; public constructor(v: T) V := v;"
            " end constructor; end Cell;"
            " public class K public static method Keep<T>(c: Cell<T>, v: T)"
            " var w: T := v; c.V := w; end Keep; end K;"
            " public class B public S: IEnumerable<int>?;"
            " private owned C: Cell<IEnumerable<int>>;"
            " public constructor(x: IEnumerable<int>, z: IEnumerable<int>)"
            " C := new Cell<IEnumerable<int>>(z); " + store +
            " end constructor; public method Go(): int return H.Sum(S!); end Go;"
            " end B; public class D: B"
            " public constructor(a: Array<int>) base(a, a); end constructor;"
            " end D;";
        const JitResult r = runAotModulesChecked(
            oneModule(decls,
                      mainOf("using var a := new Array<int>(3); a.Add(1);"
                             " a.Add(2); a.Add(3);",
                             "using var c := new D(a); n := n + c.Go();")),
            "App");
        BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
        BEZEL_EXPECT_EQ(r.stdoutText, "1200\n");
        BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                          std::string::npos);
    }
}

// The base class has a primary constructor: from `base(a)` and from the clause.
BEZEL_TEST(enumerable_view_argument_11458,
           primary_base_constructor_argument_22_10) {
    for (const std::string derived :
         {"public class D: B public constructor(a: Array<int>) base(a);"
          " end constructor; end D;",
          "public class D(a: Array<int>): B(a) end D;"})
        expectOutput(
            runAotModules(
                oneModule("public class B(x: IEnumerable<int>)"
                          " public method Go(): int return H.Sum(x); end Go;"
                          " end B; " + derived,
                          mainOf("using var a := new Array<int>(3); a.Add(1);"
                                 " a.Add(2); a.Add(3);",
                                 "using var c := new D(a); n := n + c.Go();")),
                "App"),
            "1200\n");
}

// A constant null stays null too (section 7.2).
BEZEL_TEST(enumerable_view_argument_11458, null_constant_argument_7_2) {
    expectBothModules(
        "public class C public N: int := 0;"
        " public constructor(x: IEnumerable<int>?)"
        " N := (if x = null then 6 else 1); end constructor; end C;",
        "", "using var c := new C(default(Box?)); n := n + c.N;");
}

// The source is borrowed through `a!`, `a as C`, `a ?? b` and a conditional: the
// view does not own it (sections 17.8, 17.4, 28.3).
BEZEL_TEST(enumerable_view_argument_11458, borrowed_source_forms_28_3) {
    for (const std::string arg :
         {"w!", "(o as Box)!", "y ?? a", "(if i > 5 then a else z)"})
        expectBothModules(
            "public class C public N: int := 0;"
            " public constructor(x: IEnumerable<int>) N := H.Sum(x);"
            " end constructor; end C;",
            "using var a := new Box(); using var z := new Box();"
            " var y: Box? := null; var w: Box? := a; var o: Object := a;",
            "using var c := new C(" + arg + "); n := n + c.N;");
}

// `class C(x: IEnumerable<int>)`.
BEZEL_TEST(enumerable_view_argument_11458, primary_constructor_argument_22_10) {
    expectBothModules(
        "public class C(x: IEnumerable<int>) public N: int := H.Sum(x);"
        " end C;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "using var c := new C(a); n := n + c.N;");
}

// `record R(X: IEnumerable<int>)`.
BEZEL_TEST(enumerable_view_argument_11458, positional_record_argument_9_1) {
    expectBothModules(
        "public record R(X: IEnumerable<int>);",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "var c := new R(a); n := n + H.Sum(c.X);");
}

// A binary operator operand.
BEZEL_TEST(enumerable_view_argument_11458, user_operator_operand_25_1) {
    expectBothModules(
        "public class V public K: int := 0; public constructor()"
        " end constructor;"
        " public static method operator +(a: V, x: IEnumerable<int>): int"
        " var t := 0; for var q in x do t := t + q;"
        " end for; return t + a.K; end operator +; end V;",
        "using"
        " var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);    "
        " using var v := new V();",
        "n := n + (v + a);");
}

// `v += a` calls the same operator.
BEZEL_TEST(enumerable_view_argument_11458,
           user_operator_compound_assignment_25_1) {
    expectBothModules(
        "public class V public K: int := 0;"
        " public constructor(k: int) K := k; end constructor;"
        " public static method operator +(a: V, x: IEnumerable<int>): "
        "owned V return new V(a.K + H.Sum(x)); end operator +; end V;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);"
        " var v := new V(0);",
        "v += a; n := v.K;");
}

// The same at a property target, whose accessors read and write the record.
BEZEL_TEST(enumerable_view_argument_11458,
           user_operator_compound_assignment_at_a_property_25_1) {
    expectBothModules(
        "public record Acc(K: int)"
        " public static method operator +(a: Acc, x: IEnumerable<int>): "
        "Acc return new Acc(a.K + H.Sum(x)); end operator +; end Acc;"
        " public class W private _k: int := 0; public constructor()"
        " end constructor;"
        " public property P: Acc get => new Acc(_k); set => do _k := "
        "value.K; end; end P; end W;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);"
        " using var w := new W();",
        "w.P += a; n := w.P.K;");
}

// An index is an argument.
BEZEL_TEST(enumerable_view_argument_11458, indexer_index_23_4) {
    expectBothModules(
        "public class V public constructor() end constructor;"
        " public property [x: IEnumerable<int>]: int => H.Sum(x); end V;",
        "using"
        " var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);    "
        " using var v := new V();",
        "n := n + v[a];");
}

// The dispatched accessor.
BEZEL_TEST(enumerable_view_argument_11458, virtual_indexer_index_23_4) {
    expectBothModules(
        "public class B public constructor() end constructor;"
        " public virtual property [x: IEnumerable<int>]: int => 0; end B;"
        " public class D: B public constructor() base(); end constructor;"
        " public override property [x: IEnumerable<int>]: int => H.Sum(x);"
        " end D;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);"
        " using var d := new D(); var b: B := d;",
        "n := n + b[a];");
}

// `v[1] := a`.
BEZEL_TEST(enumerable_view_argument_11458, indexer_setter_value_23_4) {
    expectBothModules(
        "public class V public N: int := 0; public constructor()"
        " end constructor;"
        " public property [i: int]: IEnumerable<int>? get => null; set => "
        "do N := H.Sum(value!); end; end; end V;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);"
        " using var v := new V();",
        "v[1] := a; n := n + v.N;");
}

// `v.P := a`.
BEZEL_TEST(enumerable_view_argument_11458, computed_setter_value_23_3) {
    expectBothModules(
        "public class V public N: int := 0; public constructor()"
        " end constructor;"
        " public property P: IEnumerable<int>? get => null; set => do"
        " var t := 0; for var q in value! do t := t + q;"
        " end for; N := t; end; end P;"
        " public static method Put(xs: Array<int>): int"
        " using var v := new V(); v.P := xs; return v.N; end Put; end V;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "n := n + V.Put(a);");
}

// A fresh source is owned by its wrapper and disposed once. Through an indexer: §39.1
// (v0.377) refuses a fresh value at a property whose setter is not `set(owned)`.
BEZEL_TEST(enumerable_view_argument_11458, indexer_setter_fresh_source_37_6) {
    expectBothModules(
        "public class V public N: int := 0; public constructor()"
        " end constructor;"
        " public property this[i: int]: IEnumerable<int>? get => null; set => do N "
        ":= H.Sum(value!); end; end; end V;",
        "using var v := new V();",
        "v[0] := new Box(); n := n + v.N;");
}

// #9893: a null reference stays null: it is not wrapped into a non-null view.
BEZEL_TEST(enumerable_view_argument_11458,
           null_user_class_at_nullable_formal_7_2) {
    expectBothModules(
        "public class C"
        " public static method M(x: IEnumerable<int>?): int if x <> null "
        "then return 1; end if; return 6; end M; end C;",
        "var a: Box? := null;",
        "n := n + C.M(a);");
}

// The base constructor KEEPS the view. It may outlive the chain call, so it has
// no disposal: the wrapper leaks (32 bytes), as it does at a field assignment.
// The output is what is pinned.
BEZEL_TEST(enumerable_view_argument_11458,
           base_chain_call_stored_view_stays_valid_12_8) {
    const std::string base =
        "public class B private _x: IEnumerable<int>;"
        " public constructor(x: IEnumerable<int>) _x := x; end constructor;"
        " public method S(): int return H.Sum(_x); end S; end B;";
    const std::string rest =
        "public class D: B public constructor(a: Array<int>) base(a);"
        " end constructor; end D;\n" +
        mainOf("using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
               "using var c := new D(a); n := n + c.S();");
    expectOutput(runAotModules(oneModule(base, rest), "App"), "1200\n");
    expectOutput(runAotModules(twoModules(base, rest), "App"), "1200\n");
}

// The issue's repro.
BEZEL_TEST(enumerable_view_argument_11436,
           issue_repro_contravariant_interface_12_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"P", R"BZL(module P;
import System;
public class Dog
  public method Name(): string => "dog";
end Dog;
public interface ISink<in T>
  method Put(x: T): string;
end ISink;
public class SE: ISink<IEnumerable<Dog>>
  public method Put(x: IEnumerable<Dog>): string
    var s := "";
    for var a in x do s := s + a.Name(); end;
    return s;
  end Put;
end SE;
public class Program
  public static method Main(): int
    var s: string := "";
    using var a := new SE();
    using var d1 := new Dog();
    var w: Array<Dog> := [d1];
    var x: ISink<IEnumerable<Dog>> := a;
    s := s + x.Put(w);
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
)BZL"});
    expectClean(runAotModulesChecked(std::move(mods), "P"), "dog\n");
}

// `x: T` at `T = IEnumerable<int>`.
BEZEL_TEST(enumerable_view_argument_11436,
           interface_type_parameter_formal_14_1) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<int>> public constructor()"
        " end constructor; public method M(x: IEnumerable<int>): int"
        " var t := 0; for var q in x do t := t + q; end for; return t;"
        " end M; end D;",
        "using"
        " var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);    "
        " using var d := new D(); var b: I<IEnumerable<int>> := d;",
        "n := n + b.M(a);");
}

// The `?.` spelling.
BEZEL_TEST(enumerable_view_argument_11436,
           interface_type_parameter_formal_null_conditional_7_5) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<int>> public constructor()"
        " end constructor; public method M(x: IEnumerable<int>): int"
        " var t := 0; for var q in x do t := t + q; end for; return t;"
        " end M; end D;",
        "using"
        " var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);    "
        " using var d := new D(); var b: I<IEnumerable<int>>? := d;",
        "n := n + (b?.M(a) ?? 0);");
}

// The caller has its own `T`; the formal is the receiver's.
BEZEL_TEST(enumerable_view_argument_11436,
           type_parameter_name_of_the_caller_does_not_bind_14_1) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<int>> public constructor()"
        " end constructor; public method M(x: IEnumerable<int>): int"
        " var t := 0; for var q in x do t := t + q; end for; return t;"
        " end M; end D;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);"
        " using var d := new D();",
        "n := n + Q.Go<string>(\"s\", d, a);",
        "public class Q"
        " public static method Go<T>(z: T, b: I<IEnumerable<int>>, a: "
        "Array<int>): int return b.M(a); end Go; end Q;");
}

// `J<U>: I<IEnumerable<U>>`.
BEZEL_TEST(enumerable_view_argument_11436,
           derived_interface_binds_the_base_parameter_11_2) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public interface J<U>: I<IEnumerable<U>> end J;"
        " public class D: J<int> public constructor() end constructor;"
        " public method M(x: IEnumerable<int>): int var t := 0; for"
        " var q in x do t := t + q; end for; return t; end M; end D;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);"
        " using var d := new D(); var b: J<int> := d;",
        "n := n + b.M(a);");
}

// A receiver of type `U`, `U: I<IEnumerable<int>>`.
BEZEL_TEST(enumerable_view_argument_11436, bound_type_parameter_receiver_14_2) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<int>> public constructor()"
        " end constructor; public method M(x: IEnumerable<int>): int"
        " var t := 0; for var q in x do t := t + q; end for; return t;"
        " end M; end D;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);"
        " using var d := new D();",
        "n := n + Q.Go<D>(d, a);",
        "public class Q"
        " public static method Go<U>(b: U, a: Array<int>): int where U: "
        "I<IEnumerable<int>> return b.M(a); end Go; end Q;");
}

// `M(a)`, `this.M(a)` and `base.M(a)`.
BEZEL_TEST(enumerable_view_argument_11436,
           inherited_generic_method_unqualified_this_base_12_3) {
    expectBothModules(
        "public class A<T> public constructor() end constructor;"
        " public method M(x: T): int return Go0(x); end M;"
        " public virtual method Go0(x: T): int return 0; end Go0; end A;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);"
        " using var d := new E();",
        "n := n + d.Go(a) + d.Go2(a) - d.Go3(a);",
        "public class E: A<IEnumerable<int>> public constructor() base();"
        " end constructor;"
        " public override method Go0(x: IEnumerable<int>): int return "
        "H.Sum(x); end Go0;"
        " public method Go(a: Array<int>): int return M(a); end Go;"
        " public method Go2(a: Array<int>): int return this.M(a);"
        " end Go2;"
        " public method Go3(a: Array<int>): int return base.M(a);"
        " end Go3; end E;");
}

// `G<IEnumerable<int>>.M(a, f)`.
BEZEL_TEST(enumerable_view_argument_11436, generic_static_method_14_1) {
    expectBothModules(
        "public class G<T>"
        " public static method M(x: T, f: (T) -> int): int return f(x);"
        " end M; end G;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "n := n + G<IEnumerable<int>>.M(a, H.Sum);");
}

// `new G<IEnumerable<int>>(a, f)`.
BEZEL_TEST(enumerable_view_argument_11436,
           generic_constructor_type_parameter_formal_14_1) {
    expectBothModules(
        "public class G<T> public N: int := 0;"
        " public constructor(x: T, f: (T) -> int) N := f(x);"
        " end constructor; end G;",
        "using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);",
        "using var c := new G<IEnumerable<int>>(a, H.Sum); n := n + c.N;");
}

// The callee disposes the wrapper and its fresh source.
BEZEL_TEST(enumerable_view_argument_11436, owned_type_parameter_formal_37_6) {
    expectBothModules(
        "public interface I<T> method M(owned x: T): int; end I;"
        " public class D: I<IEnumerable<int>> public constructor()"
        " end constructor;"
        " public method M(owned x: IEnumerable<int>): int var t := 0; for"
        " var q in x do t := t + q; end for; return t; end M; end D;",
        "using var d := new D(); var b: I<IEnumerable<int>> := d;",
        "n := n + b.M(new Box());");
}

// `Array<Dog>` at `ISink<IEnumerable<Dog>>` over an `IEnumerable<Animal>` method.
BEZEL_TEST(enumerable_view_argument_11436,
           covariant_source_at_contravariant_interface_12_9) {
    expectBothModules(
        "public class Animal public N: int := 0;"
        " public constructor(n: int) N := n; end constructor; end Animal;"
        " public class Dog: Animal public constructor(n: int) base(n);"
        " end constructor; end Dog; public class S"
        " public static method Sum(x: IEnumerable<Animal>): int"
        " var t := 0; for var q in x do t := t + q.N; end for; return t;"
        " end Sum; end S;"
        " public interface ISink<in T> method Put(x: T): int; end ISink;"
        " public class K: ISink<IEnumerable<Animal>> public constructor()"
        " end constructor;"
        " public method Put(x: IEnumerable<Animal>): int return S.Sum(x);"
        " end Put; end K;",
        "using var d1 := new Dog(1); using var d2 := new Dog(5);"
        " using var a := new Array<Dog>(2); a.Add(d1); a.Add(d2);"
        " using var k := new K(); var s: ISink<IEnumerable<Dog>> := k;",
        "n := n + s.Put(a);");
}

// `Dictionary` as `IEnumerable<DictionaryEntry<int, int>>`.
BEZEL_TEST(enumerable_view_argument_11436, dictionary_source_29_11) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<DictionaryEntry<int, int>>>"
        " public constructor() end constructor;"
        " public method M(x: IEnumerable<DictionaryEntry<int, int>>): int"
        " var t := 0; for var q in x do t := t + q.Value;"
        " end for; return t; end M; end D;",
        "using"
        " var a := new Dictionary<int, int>(); a.Add(1, 2); a.Add(2, 4);"
        " using var d := new D();"
        " var b: I<IEnumerable<DictionaryEntry<int, int>>> := d;",
        "n := n + b.M(a);");
}

// `string` as `IEnumerable<char>`.
BEZEL_TEST(enumerable_view_argument_11436, string_source_29_11) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<char>> public constructor()"
        " end constructor; public method M(x: IEnumerable<char>): int"
        " var t := 0; for var q in x do t := t + 1; end for; return t;"
        " end M; end D;",
        "using var d := new D(); var b: I<IEnumerable<char>> := d;"
        " var s := \"abcdef\";",
        "n := n + b.M(s);");
}

// A dictionary-backed `Set`.
BEZEL_TEST(enumerable_view_argument_11436, set_source_29_11) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<int>> public constructor()"
        " end constructor; public method M(x: IEnumerable<int>): int"
        " var t := 0; for var q in x do t := t + q; end for; return t;"
        " end M; end D;",
        "using var a := new Set<int>(); a.Add(1); a.Add(2); a.Add(3);    "
        " using var d := new D(); var b: I<IEnumerable<int>> := d;",
        "n := n + b.M(a);");
}

// A lazy query.
BEZEL_TEST(enumerable_view_argument_11436, lazy_query_source_29_11) {
    expectBothModules(
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<int>> public constructor()"
        " end constructor; public method M(x: IEnumerable<int>): int"
        " var t := 0; for var q in x do t := t + q; end for; return t;"
        " end M; end D;",
        "using"
        " var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);    "
        " using var d := new D(); var b: I<IEnumerable<int>> := d;",
        "n := n + b.M(a.Where(lambda(q) => q > 0));");
}

// The wrapper's slot lives in the frame across the `await` of a later operand.
BEZEL_TEST(enumerable_view_argument_11436, argument_before_an_await_30_1) {
    const std::string decls =
        "public interface I<T> method M(x: T): int; end I;"
        " public class D: I<IEnumerable<int>> public constructor()"
        " end constructor;"
        " public method M(x: IEnumerable<int>): int return H.Sum(x);"
        " end M; end D; public class C public N: int := 0;"
        " public constructor(x: IEnumerable<int>) N := H.Sum(x);"
        " end constructor; end C; public class P(x: IEnumerable<int>)"
        " public N: int := H.Sum(x); end P; public class V"
        " public N: int := 0; public constructor() end constructor;"
        " public property [x: IEnumerable<int>]: int => H.Sum(x);"
        " public property S: IEnumerable<int>? get => null; set => do N "
        ":= H.Sum(value!); end; end S; end V;";
    const std::string rest = R"BZL(public class Program
  public static async method Two(): Task<int> return 2; end Two;
  public static async method Main(): Task<int>
    var n := 0;
    using var a := new Array<int>(3); a.Add(1); a.Add(2); a.Add(3);
    using var d := new D(); var b: I<IEnumerable<int>> := d;
    for var i in 0..<200 do
      using var c := new C(a);
      n := n + b.M(a) + c.N + await Two() - 8;
    end for;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotModulesChecked(oneModule(decls, rest), "App"), "1200\n");
    expectClean(runAotModulesChecked(twoModules(decls, rest), "App"), "1200\n");
}

// Section 8.6: a value at an imported `x: T` whose `T` is `Object` is boxed. The
// box leaks (24 bytes), as it does at an imported formal written `Object`; the
// output is what is pinned.
BEZEL_TEST(enumerable_view_argument_11436,
           boxed_value_at_imported_type_parameter_formal_8_6) {
    expectOutput(
        runAotModules(twoModules(
            "public interface I<T> method M(x: T): int; end I;"
            " public class D: I<Object> public constructor() end constructor;"
            " public method M(x: Object): int return x.ToString().Length;"
            " end M; end D;",
            mainOf("using var d := new D(); var b: I<Object> := d;",
                   "n := n + b.M(123456);")), "App"),
        "1200\n");
}
