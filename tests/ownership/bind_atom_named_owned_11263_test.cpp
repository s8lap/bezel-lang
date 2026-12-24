// Issue #11263 — `h.F := (var z := 1; o);` took over the owned local `o`, which
// its scope frees again.
//
// §17.15 (v0.376): "A named owned binding written as the body is therefore
// classified as it is when written as an arm of an `if` expression", at a class
// or interface type "an unmarked read, and so a borrow of the binding". The
// owning positions refused it only at an `owned` argument (#11057).
//
// The store may also be an element of an owning collection literal (§15.4), a
// `??=` (§6.6) or an arm of `??` at an `owned` argument (§36.4).
//
// On the base every program below is accepted.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& members = "",
                    const std::string& decls = "") {
    return R"(module M;
public class I
  public N: int := 7;
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;
public class H
  public owned F: I? := new I();
  public owned A: OwningArray<I> := new OwningArray<I>();
end H;
)" + decls + "public class Program\n" + members +
           R"(  public static method Main(): int
    using var h := new H();
    var o := new I();
)" + body +
           R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(bind_atom_named_owned_11263,
           named_owned_body_is_refused_at_an_owned_store_spec_17_15) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owned local", program("h.F := (var z := 1; o);")},
             {"through `!`",
              program("var n: I? := new I(); h.F := (var z := 1; n!);")},
             {"nested atom", program("h.F := (var z := 1; (var y := 2; o));")},
             {"materializer local",
              program("var a: Array<I> := []; var s := a.ToArray(); "
                      "using var g := new G(); g.A := (var z := 1; s);",
                      "", "public class G public owned A: Array<I> := []; "
                          "end G;\n")},
             {"owned parameter in a constructor",
              program("using var g := new G(new I());", "",
                      "public class G public owned F: I; "
                      "public constructor(owned p: I) "
                      "  this.F := (var z := 1; p); "
                      "end constructor; end G;\n")},
             {"owned primary parameter in an initializer",
              program("using var g := new G(new I());", "",
                      "public class G(owned p: I) "
                      "  private owned _f: I := (var z := 1; p); "
                      "end G;\n")}},
            "a borrow cannot be stored into an `owned` field"),
        "");
}

BEZEL_TEST(bind_atom_named_owned_11263,
           named_owned_body_is_refused_at_an_owned_return_spec_17_15) {
    const std::string kGet = "using var x := Program.Get();";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`return`",
              program("using var x := Program.Get(new I());",
                      "  static method Get(owned p: I): owned I "
                      "return (var z := 1; p); end Get;\n")},
             {"lambda body",
              program("var f: (owned I) -> owned I := lambda(owned p: I) => "
                      "(var z := 1; p); using var x := f(new I());")},
             {"lambda's own local",
              program("var f: () -> owned I := lambda() => do "
                      "var p := new I(); return (var z := 1; p); end; "
                      "using var x := f();")}},
            "a borrow cannot be returned as an `owned` value"),
        "");
}

// §36.3 *State match on reassignment*, §39.9 (an owned local as the target).
BEZEL_TEST(bind_atom_named_owned_11263,
           named_owned_body_is_refused_at_an_owned_local_spec_36_3) {
    BEZEL_EXPECT_EQ(
        notRefused({{"reassignment", program("var x := new I(); "
                                             "x := (var z := 1; o);")}},
                   "is in the OWNED state and the right-hand side is an "
                   "unmarked read of `o`"),
        "");
}

// §37.4 (v0.376): "`using var y := (var n := 1; a);` is rejected".
BEZEL_TEST(bind_atom_named_owned_11263,
           using_var_over_a_named_owned_body_is_refused_spec_37_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owned local", program("using var y := (var n := 1; o);")},
             {"through `!`", program("using var y := (var n := 1; o)!;")},
             {"`using var` local",
              program("using var u := new I(); using var y := (var n := 1; u);")},
             {"conditional body",
              program("var p := new I(); "
                      "using var y := (var n := 1; (if n = 1 then o else p));")}},
            "is ambiguous: it does not say whether `y` adopts"),
        "");
}

// §15.4 (v0.376): "For owning targets, the literal's element expressions must
// produce owned values".
BEZEL_TEST(bind_atom_named_owned_11263,
           named_owned_body_is_refused_in_an_owning_literal_spec_15_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"local", program("using var a: OwningArray<I> := "
                               "[(var z := 1; o)];")},
             {"second element",
              program("using var a: OwningArray<I> := "
                      "[new I(), (var z := 1; o)];")},
             {"owning inline array",
              program("var a: [1 owned]I? := [(var z := 1; o)];")},
             {"field store", program("h.A := [(var z := 1; o)];")},
             {"argument",
              program("Program.Oa([(var z := 1; o)]);",
                      "  static method Oa(owned a: OwningArray<I>) "
                      "a.Dispose(); end Oa;\n")},
             {"`return`",
              program("using var a := Program.Mk(new I());",
                      "  static method Mk(owned p: I): owned OwningArray<I> "
                      "return [(var z := 1; p)]; end Mk;\n")}},
            "a borrow cannot be stored into a slot of an owning collection "
            "literal"),
        "");
}

// §6.6 (v0.376): `x ??= e` "assigns `e` only when `x`'s current value is null".
BEZEL_TEST(bind_atom_named_owned_11263,
           named_owned_body_is_refused_at_a_coalescing_store_spec_6_6) {
    BEZEL_EXPECT_EQ(
        notRefused({{"owned field", program("h.F ??= (var z := 1; o);")}},
                   "a borrow cannot be stored into an `owned` field"),
        "");
}

// §36.4, the `a ?? b` row (v0.376): a borrow arm makes the meet borrowed.
BEZEL_TEST(bind_atom_named_owned_11263,
           named_owned_body_as_an_arm_is_refused_at_an_owned_argument_spec_36_4) {
    const std::string kTake =
        "  static method E(owned i: I) i.Dispose(); end E;\n";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"right arm", program("var n: I? := null; "
                                   "Program.E(n ?? (var z := 1; o));",
                                   kTake)},
             {"both arms",
              program("var n: I? := new I(); "
                      "Program.E((var y := 1; n) ?? (var z := 1; o));",
                      kTake)}},
            "a borrow cannot be passed where an `owned` value is required"),
        "");
}

// §36.4, the `a ?? b` row (v0.376): "A named owned binding of class or
// interface type written as an arm is an unmarked read and therefore a borrow
// arm". The three positions above see it through `valueOwnership`.
BEZEL_TEST(bind_atom_named_owned_11263,
           named_owned_arm_is_refused_at_the_same_positions_spec_36_4) {
    const std::string kTake =
        "  static method E(owned i: I) i.Dispose(); end E;\n";
    BEZEL_EXPECT_EQ(
        notRefused({{"`??` at an `owned` argument",
                     program("var n: I? := new I(); Program.E(n ?? o);",
                             kTake)},
                    {"`??` over a throw",
                     program("var n: I? := new I(); "
                             "Program.E(n ?? throw new Exception(\"e\"));",
                             kTake)}},
                   "a borrow cannot be passed where an `owned` value is "
                   "required"),
        "");
    BEZEL_EXPECT_EQ(
        notRefused({{"element",
                     program("var n: I? := new I(); "
                             "using var a: OwningArray<I> := [n ?? o];")},
                    {"conditional in an atom",
                     program("var p := new I(); using var a: OwningArray<I> "
                             ":= [(var z := 1; (if z = 1 then o else p))];")}},
                   "a borrow cannot be stored into a slot of an owning "
                   "collection literal"),
        "");
    BEZEL_EXPECT_EQ(
        notRefused({{"`??=`", program("var p := new I(); "
                                      "h.F ??= (if p.N = 7 then o else p);")}},
                   "a borrow cannot be stored into an `owned` field"),
        "");
}
