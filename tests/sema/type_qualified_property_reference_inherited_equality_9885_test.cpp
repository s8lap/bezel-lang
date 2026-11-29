// Spec-derived regression test for issue #9885.
//
// SPEC §27.7.1 (v0.360): "A reference that captures no receiver — a static
// method reference to `M`, or the extension-method reference to `M` that
// §27.6 forms type-qualified, the receiver being the function's first
// parameter — equals every other such reference to `M`", and "property
// references follow the method-reference rule (the getter is the method)".
// §27.6 (v0.360): a type-qualified reference over an instance property forms
// the getter `(Receiver) -> P`. A derived type name that INHERITS the
// property names the same getter `M` as the declaring type's name, as `V.F`
// names `U.F`'s static method when `V : U`.
//
// THE DEFECT: `Bird.Legs` (Bird : Animal, `Legs` inherited) compared UNEQUAL
// to `Animal.Legs`, while the static twin `V.F` = `U.F` was equal. The
// per-module getter table (`Emitter::canonicalizeTypeQualifiedGetter`) keyed
// each formation on the member name and the formed function type, whose
// parameter is the receiver AS SPELLED, so the two spellings got different
// getter functions.
//
// Every row is RED on the pre-fix compiler and GREEN with the fix. The rows
// loop 200x under the checked (ASan) oracle. An OVERRIDING property is a
// different method and stays unequal (asserted inside the second row).
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

void expectRuns(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// §27.7.1 (v0.360), the issue's repro: `Animal.Legs` and `Bird.Legs` at
// `(Bird) -> int` are equal and hash alike, like the static twin `U.F` /
// `V.F`. Three counts of 200.
BEZEL_TEST(sema_type_qualified_property_reference_inherited_equality_9885,
           derived_type_name_reference_equals_declaring_spec_27_7_1) {
    expectRuns(
        "module M;\n"
        "class Animal\n"
        "  public virtual property Legs: int => 4;\n"
        "end Animal;\n"
        "class Bird : Animal\n"
        "end Bird;\n"
        "class U\n"
        "  public static method F(x: Bird): int\n"
        "    return 1;\n"
        "  end F;\n"
        "end U;\n"
        "class V : U\n"
        "end V;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var a: (Bird) -> int := Animal.Legs;\n"
        "      var b: (Bird) -> int := Bird.Legs;\n"
        "      if a = b then t := t + 1; end if;\n"
        "      if a.GetHashCode() = b.GetHashCode() then t := t + 1000; end if;\n"
        "      var p: (Bird) -> int := U.F;\n"
        "      var q: (Bird) -> int := V.F;\n"
        "      if p = q then t := t + 1000000; end if;\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "200200200\n");
}

// §27.7.1 (v0.360): the derived spelling formed FIRST (`Sparrow.Legs`, which
// inherits Bird's override) equals the declaring `Bird.Legs` formed after it;
// a non-virtual `Eyes` through two unrelated derived names and the declaring
// name is one value at `Object`; an OVERRIDING `Fish.Legs` is a different
// method and stays unequal to `Animal.Legs`. The shared getters still
// dispatch per receiver: `Animal.Legs` reads 0 on a Fish and 2 on a Sparrow.
// Per iteration 5 equality counts + 0 + 20 + 200 + 2000 + 20000.
BEZEL_TEST(sema_type_qualified_property_reference_inherited_equality_9885,
           derived_first_object_and_override_spec_27_7_1) {
    expectRuns(
        "module M;\n"
        "class Animal\n"
        "  public virtual property Legs: int => 4;\n"
        "  public property Eyes: int => 2;\n"
        "end Animal;\n"
        "class Bird : Animal\n"
        "  public override property Legs: int => 2;\n"
        "end Bird;\n"
        "class Sparrow : Bird\n"
        "end Sparrow;\n"
        "class Fish : Animal\n"
        "  public override property Legs: int => 0;\n"
        "end Fish;\n"
        "class Dog : Animal\n"
        "end Dog;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var s: (Sparrow) -> int := Sparrow.Legs;\n"
        "      var b: (Sparrow) -> int := Bird.Legs;\n"
        "      if s = b then t := t + 1; end if;\n"
        "      if s.GetHashCode() = b.GetHashCode() then t := t + 1; end if;\n"
        "      var o1: Object := Dog.Eyes;\n"
        "      var o2: Object := Sparrow.Eyes;\n"
        "      var o3: Object := Animal.Eyes;\n"
        "      if o1 = o2 then t := t + 1; end if;\n"
        "      if o2 = o3 then t := t + 1; end if;\n"
        "      var fa: (Fish) -> int := Animal.Legs;\n"
        "      var ff: (Fish) -> int := Fish.Legs;\n"
        "      if fa <> ff then t := t + 1; end if;\n"
        "      var ga: (Animal) -> int := Animal.Legs;\n"
        "      var ge: (Animal) -> int := Animal.Eyes;\n"
        "      var gd: (Dog) -> int := Dog.Eyes;\n"
        "      t := t + ga(new Fish()) + ga(new Sparrow()) * 10 + "
        "s(new Sparrow()) * 100 + ge(new Fish()) * 1000 + "
        "gd(new Dog()) * 10000;\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "4445000\n");
}
