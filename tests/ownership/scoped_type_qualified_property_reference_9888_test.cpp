// Spec-derived regression test for issue #9888.
//
// SPEC §28.14 *v1 admission bounds* item 3 (v0.360): "Unverifiable argument
// forms are rejected (liftable): a function-typed local, a non-`scoped`
// function-typed parameter, a field read, or a call result cannot have its
// capture set verified at the scoped call site. The verified forms are lambda
// literals and method references (whose capture is the receiver); the
// diagnostic directs to them or to a capture-free function."
// §27.7.1 (v0.360): "property references follow the method-reference rule
// (the getter is the method)". §27.6 (v0.360): a type-qualified reference over
// an instance property "produces the getter; its type is `(Receiver) ->
// PropertyType`" — it is formed over a type name, so it captures no receiver.
//
// THE DEFECT: a type-qualified property reference (`Box.Size`) passed to a
// `scoped` function-typed parameter was rejected with "the captures of this
// function-typed expression cannot be verified at this `scoped` call site —
// pass a lambda literal, a method reference, or a capture-free function
// (§28.14, v0.175)", while the static method-reference twin (`Box.Sz`) and
// the lambda twin at the same site were admitted. checkScopedAdmission's
// MemberAccessExpr arm recognised only a MethodSymbol, and the synthesized
// getter (`SemaContext::typeQualifiedPropertyRef`) carries none.
//
// Every row is RED on the pre-fix compiler and GREEN with the fix; each loops
// 200x under the checked (ASan) oracle. The rows pass the reference to a
// `scoped` METHOD parameter: the issue's `scoped` CONSTRUCTOR spelling runs
// the same admission check, but its stored closure leaks for the
// static-method and lambda twins too (#8771 item 2), so it would fail the
// ASan leg for a reason unrelated to this fix.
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

// §28.14 bound 3 (v0.360), the issue's repro at a `scoped` method parameter:
// `Box.Size` beside its static method-reference twin `Box.Sz` and its lambda
// twin. 200 x (7 + 7 + 7) = 4200.
BEZEL_TEST(ownership_scoped_type_qualified_property_reference_9888,
           user_property_reference_at_scoped_parameter_spec_28_14) {
    expectRuns(
        "module M;\n"
        "class Box\n"
        "  public property Size: int => 7;\n"
        "  public static method Sz(b: Box): int\n"
        "    return 7;\n"
        "  end Sz;\n"
        "end Box;\n"
        "class Keeper\n"
        "  public method Use(scoped f: (Box) -> int, b: Box): int\n"
        "    return f(b);\n"
        "  end Use;\n"
        "end Keeper;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var b := new Box();\n"
        "      var k := new Keeper();\n"
        "      t := t + k.Use(Box.Sz, b) + "
        "k.Use(lambda(x: Box) => x.Size, b) + k.Use(Box.Size, b);\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "4200\n");
}

// §28.14 bound 3 (v0.360), the issue's "same is expected" spellings: the
// `string` keyword (`string.Length`, stdlib §9.6), a built-in head
// (`StringBuilder.Length`) and a constructed generic user head
// (`Bag<int>.Size`, #9884) at a `scoped` parameter. Per iteration
// 5 + 3 + 2 = 10, so 2000.
BEZEL_TEST(ownership_scoped_type_qualified_property_reference_9888,
           builtin_and_generic_heads_at_scoped_parameter_spec_28_14) {
    expectRuns(
        "module M;\n"
        "import System.Text;\n"
        "class Bag<T>\n"
        "  public property Size: int => 2;\n"
        "end Bag;\n"
        "class Keeper\n"
        "  public method UseS(scoped f: (string) -> int, s: string): int\n"
        "    return f(s);\n"
        "  end UseS;\n"
        "  public method UseB(scoped f: (StringBuilder) -> int, "
        "sb: StringBuilder): int\n"
        "    return f(sb);\n"
        "  end UseB;\n"
        "  public method UseG(scoped f: (Bag<int>) -> int, g: Bag<int>): int\n"
        "    return f(g);\n"
        "  end UseG;\n"
        "end Keeper;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var k := new Keeper();\n"
        "      var sb := new StringBuilder(\"abc\");\n"
        "      var g := new Bag<int>();\n"
        "      t := t + k.UseS(string.Length, \"hello\") + "
        "k.UseB(StringBuilder.Length, sb) + k.UseG(Bag<int>.Size, g);\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "2000\n");
}
