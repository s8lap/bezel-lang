// Spec-derived regression test for issue #11179 (spec §15.4 *Collection
// literals* and §27.4 *Lambda expressions*, v0.376).
//
// §15.4: a collection literal "is well-typed only in a context that provides
// the target type", and that type gives every element its own target. §27.4:
// "When the lambda's target type is known from context, parameter type
// annotations may be omitted". So in
//
//   using var fs: Array<(int) -> int> := [lambda(x) => x + 1];
//
// the element type `(int) -> int` is the lambda's target. The base refused it
// ("no target type to infer from (§27.4)").
//
// The element is a target-typed position for the RETURN too (§27.3, §5.1): the
// value converts to the slot's type. The base stored the unconverted value,
// also for the annotated spelling, and the call read garbage.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Runs `body` as the statements of `Main`, after the declarations `decls`.
JitResult runMain(const std::string& decls, const std::string& body) {
    return runAot(
        "module M; import System; import System.Collections.Generic; " + decls +
        " public class Program public static method Main(): int " + body +
        " return 0; end Main; end Program;");
}

const char* kNoTarget =
    "parameter `x` needs a type annotation: no target type to infer from "
    "(§27.4)";

}  // namespace

// The issue's repro.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           typed_local_spec_15_4_27_4) {
    auto r = runMain("",
                     "using var fs: Array<(int) -> int> := "
                     "[lambda(x) => x + 1, lambda(x) => x * 2]; "
                     "Console.WriteLine(fs[0](3)); Console.WriteLine(fs[1](3));");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n6\n");
}

// The issue's inline-array shape (§15.1).
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           inline_array_spec_15_1_27_4) {
    auto r = runMain("",
                     "var fs: [1](int) -> int := [lambda(x) => x + 1]; "
                     "Console.WriteLine(fs[0](3));");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n");
}

// The issue's argument shape, §15.4 "the parameter type of a method call":
// a method, an inline-array formal, a constructor.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           call_argument_spec_15_4_27_4) {
    auto r = runMain(
        "public class C public V: int; "
        "public constructor(fs: Array<(int) -> int>) this.V := fs[0](3); "
        "end constructor; "
        "public static method F(fs: Array<(int) -> long>): long => fs[0](3); "
        "public static method G(fs: [1]((int) -> long)): long => fs[0](3); "
        "end C;",
        "Console.WriteLine(C.F([lambda(x) => x - 5])); "
        "Console.WriteLine(C.G([lambda(x) => x - 5])); "
        "using var c := new C([lambda(x) => x + 1]); Console.WriteLine(c.V);");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "-2\n-2\n4\n");
}

// A field initializer, an assignment, a `return`, an arrow body and a
// parameter's default value.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           field_assignment_return_spec_15_4_27_4) {
    auto r = runMain(
        "public class C public owned Fs: Array<(int) -> int> := "
        "[lambda(x) => x + 1]; "
        "public static method Mk(k: int): owned Array<(int) -> int> "
        "return [lambda(x) => x + k]; end Mk; "
        "public static method Ar(k: int): owned Array<(int) -> int> => "
        "[lambda(x) => x - k]; "
        "public static method Df(fs: Array<(int) -> int> := "
        "[lambda(x) => x + 3]): int => fs[0](3); end C;",
        "using var c := new C(); Console.WriteLine(c.Fs[0](3)); "
        "c.Fs := [lambda(x) => x + 2]; Console.WriteLine(c.Fs[0](3)); "
        "using var fs := C.Mk(10); Console.WriteLine(fs[0](3)); "
        "using var gs := C.Ar(5); Console.WriteLine(gs[0](3)); "
        "Console.WriteLine(C.Df());");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n5\n13\n-2\n6\n");
}

// A nested literal's target is the outer element type; a dictionary literal's
// value takes the value type.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           nested_and_dictionary_spec_15_4_27_4) {
    auto r = runMain(
        "",
        "using var a: OwningArray<Array<(int) -> int>> := [[lambda(x) => x + 1]]; "
        "Console.WriteLine(a[0][0](3)); "
        "using var d: Dictionary<string, (int) -> int> := "
        "[\"a\": lambda(x) => x + 2]; Console.WriteLine(d[\"a\"](3));");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n5\n");
}

// §27.3 / §5.1: the returned value converts to the element type's return slot.
// The annotated spelling, admitted on the base with a wrong value.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           returned_value_converts_spec_27_3_5_1) {
    auto r = runMain(
        "",
        "using var a: Array<(int) -> long> := [lambda(x: int) => x - 5]; "
        "Console.WriteLine(a[0](3)); "
        "using var b: Array<(int) -> double> := [lambda(x: int) => x]; "
        "Console.WriteLine(b[0](3) = 3.0); "
        "using var c: Array<(int) -> int?> := [lambda(x: int) => x]; "
        "Console.WriteLine(c[0](3) ?? -1); "
        "var d: [1]((int) -> long) := [lambda(x: int) => x - 5]; "
        "Console.WriteLine(d[0](3));");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "-2\nTrue\n3\n-2\n");
}

// §27.3: a body whose value does not convert is refused. The base read the
// string's address as an `int`.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           returned_value_of_another_type_is_rejected_spec_27_3) {
    auto r = runMain("",
                     "using var a: Array<(int) -> int> := "
                     "[lambda(x: int) => \"s\"]; Console.WriteLine(a[0](3));");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the lambda body's returned value has a type that is not implicitly "
           "convertible"));
}

// §30.5 Pattern A: a `Task<Sq>` disposes the result it owns, and an async
// producer "may only `return` an OWNED expression". The ownership pass refuses a
// borrowed result at a typed local; it does not see an element's target. So the
// element's task must not take the borrowed `q` as its own: it was disposed a
// second time (heap-use-after-free) when the element was lowered at the slot.
// The element is either refused by §30.5 or runs clean.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           async_element_does_not_own_a_borrowed_result_spec_30_5) {
    for (const char* element :
         {"Array<(int) -> Task<Sq>> := [async lambda(x) => q]; "
          "n := n + fs[0](i).Result.Area();",
          "Array<(int) -> Task<Sq>> := [async lambda(x: int) => q]; "
          "n := n + fs[0](i).Result.Area();",
          "Array<(int) -> (int) -> Task<Sq>> := "
          "[lambda(x) => async lambda(y: int) => q]; "
          "n := n + fs[0](i)(i).Result.Area();"}) {
        auto r = runAotChecked(
            "module M; import System; import System.Collections.Generic; "
            "import System.Threading.Tasks; "
            "public class Sq public N: int; public Name: string; "
            "public constructor(n: int) this.N := n; "
            "this.Name := \"sq\" + n.ToString(); end constructor; "
            "public method Area(): int => this.N + this.Name.Length; end Sq; "
            "public class Program public static method Main(): int "
            "var n := 0; for var i in 0..<200 do using var q := new Sq(4); "
            "using var fs: " +
            std::string(element) +
            " end for; Console.WriteLine(n); return 0; end Main; end Program;");
        // A sanitizer report, a leak too, clears `ran`.
        BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
        if (r.diagnostics.hasErrors()) {
            BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§30.5 Pattern A"));
            continue;
        }
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, "1400\n");
    }
}

// Control. Catches a fix that records ANY formal: `T` is the callee's type
// parameter, not a type of the caller, and the lambda typed at it made the
// call read a `string` as another type.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           open_generic_formal_stays_refused_spec_14_5) {
    auto r = runMain(
        "public class C public static method F<T>(fs: Array<(T) -> T>, v: T): T "
        "=> fs[0](v); end C;",
        "Console.WriteLine(C.F([lambda(x) => x], \"a\"));");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoTarget));
}

// Control. Catches a fix that takes the element type of EVERY target: a stack
// literal drops the closure's reference, and a call through an element
// disposes the object that an `owned`-returning lambda hands out. Both are
// use-after-frees of the annotated spelling.
BEZEL_TEST(lambda_collection_literal_element_target_11179,
           unsound_element_stays_refused_spec_37_8_28_8) {
    auto s = runMain("",
                     "using var a: Stack<(int) -> int> := [lambda(x) => x]; "
                     "Console.WriteLine(a.Pop()(3));");
    BEZEL_EXPECT_FALSE(s.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(s, kNoTarget));
    auto o = runMain("public class K public V: int := 7; end K;",
                     "using var a: Array<(int) -> owned K> := "
                     "[lambda(x) => new K()]; using var k := a[0](3); "
                     "Console.WriteLine(k.V);");
    BEZEL_EXPECT_FALSE(o.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(o, kNoTarget));
}
