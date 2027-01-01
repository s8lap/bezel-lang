// fix #6710 (§28.3.5 *The announcement table* row 4, §27.3, v0.368): a lambda
// may not return a fresh owned value of a BUILT-IN class at a plain slot, and
// an untargeted lambda whose every path does so has an `owned` return slot.
//
// §28.3.5 row 4, "a trivial-dispose class such as `Array<T>` included":
// "Lambda into such a slot: ... a fresh owned value rejected". A call through
// the slot is a borrow whose result is "never owned", so nobody frees it.
//
// On the base the check covered user classes only. Every row is red there: the
// rejected programs compiled and leaked (or were freed only because a `using
// var` adopted the borrow, #10903), and the inferred row leaked.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;

namespace {

std::string program(const std::string& members, const std::string& body) {
    return "module M;\n"
           "public class W\n"
           "  public N: int := 1;\n"
           "end W;\n"
           "public class U\n"
           "  private owned _a: Array<int> := [1, 2];\n"
           "  public method Mk(): owned Array<int> => [1, 2];\n" +
           members +
           "end U;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var n := 0;\n"
           "    using var u := new U();\n"
           "    for var i in 0..<200 do\n" +
           body +
           "    end for;\n"
           "    Console.WriteLine(n);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectFreshBodyRejected(
        const std::string& members, const std::string& body,
        const char* needle =
            "a lambda body's return path produces a fresh owned value") {
    const JitResult r = bezel::test::runAot(program(members, body));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, needle));
}

}  // namespace

// The issue's repro shape: a function-typed field initialized with a `Split`.
BEZEL_TEST(lambda_fresh_builtin_slot_6710, materializer_into_field_28_3_5) {
    expectFreshBodyRejected(
        "  public Cut: (string) -> Array<string> := "
        "lambda(s: string) => s.Split(\",\");\n",
        "      n := n + u.Cut(\"a,b\").Count;\n");
}

BEZEL_TEST(lambda_fresh_builtin_slot_6710, literal_into_local_28_3_5) {
    expectFreshBodyRejected("",
                            "      var f: () -> Array<int> := lambda() => [1];\n"
                            "      n := n + f().Count;\n");
}

BEZEL_TEST(lambda_fresh_builtin_slot_6710, returned_body_local_28_3_5) {
    expectFreshBodyRejected(
        "",
        "      var f: () -> Array<int> := lambda() => do\n"
        "        var q := new Array<int>();\n"
        "        return q;\n      end;\n"
        "      n := n + f().Count;\n");
}

// §27.3: an ascription "behaves exactly as a method's declared return type".
BEZEL_TEST(lambda_fresh_builtin_slot_6710, ascription_without_target_27_3) {
    for (const char* local : {"var", "const"})
        expectFreshBodyRejected("",
                                std::string("      ") + local +
                                    " f := lambda(): W => new W();\n"
                                    "      n := n + f().N;\n");
}

// §27.1.1: a method reference keeps its callee's `owned` slot marker.
BEZEL_TEST(lambda_fresh_builtin_slot_6710, owned_method_reference_27_1_1) {
    const JitResult r = bezel::test::runAot(
        program("", "      var f: () -> Array<int> := u.Mk;\n"
                    "      n := n + f().Count;\n"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "return slot is `owned` but the target's is the plain `Array`"));
}

// The mirror cell, §28.3.5 row 1: at an `owned` slot "a borrow is rejected",
// wherever the slot came from. A bare read of an `owned` field is a borrow.
// Red on the base: the inferred slot carried no `owned` for a built-in class,
// and the check let an owned field through (heap-use-after-free, W).
BEZEL_TEST(lambda_fresh_builtin_slot_6710, borrow_at_an_owned_slot_28_3_5) {
    for (const char* body :
         {"      var f := lambda() => u.Mk();\n"
          "      f := lambda() => u.Fa;\n"
          "      n := n + 1;\n",
          "      var f: () -> owned W := lambda() => u.Fw;\n"
          "      n := n + 1;\n"}) {
        const JitResult r = bezel::test::runAot(
            program("  public owned Fa: Array<int> := [1];\n"
                    "  public owned Fw: W := new W();\n",
                    body));
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
            r, "a borrow cannot be returned as an `owned` value: the lambda"));
    }
}

// The inferred slot is `owned` for each form that hands over a fresh value: a
// join with a `throw` arm, a binding atom, `x!`, an `owned` operator, a local
// owned on every path to the return, the lambda's own `owned` parameter, and
// `Pop()` (§36.4; §36.3 *Adoption*; the four programs of #11323 are f1, f6, f7
// and f8). Red on the base, which knew a `new` and a plain owned call only:
// each other call leaked its `W`.
BEZEL_TEST(lambda_fresh_builtin_slot_6710, every_owned_body_36_4) {
    const JitResult r = bezel::test::runAotChecked(program(
        "  public method MkW(): owned W? => new W();\n"
        "  public property Pw: W => _w;\n"
        "  public static method operator +(a: U, b: int): owned W => new W();\n"
        "  private owned _w: W := new W();\n",
        "      var f1 := lambda() => u.MkW() ?? throw new Exception(\"none\");\n"
        "      var f2 := lambda() => (var k := 1; new W());\n"
        "      var f3 := lambda() => do var a := u.MkW(); return a!; end;\n"
        "      var f4 := lambda() => do\n"
        "        var a: W;\n"
        "        if n mod 2 = 0 then a := new W(); else a := u.MkW()!; end if;\n"
        "        return a;\n      end;\n"
        "      var f5 := lambda() => do\n"
        "        var a: W? := null;\n"
        "        if n >= 0 then a := new W(); end if;\n"
        "        return a;\n      end;\n"
        "      var f6 := lambda(owned a: W) => a;\n"
        "      var f7 := lambda() => u + 1;\n"
        "      using var st := new OwningStack<W>();\n"
        "      st.Push(new W());\n"
        "      var f8 := lambda() => st.Pop();\n"
        "      using var c1 := f1();\n"
        "      using var c2 := f2();\n"
        "      using var c3 := f3();\n"
        "      using var c4 := f4();\n"
        "      using var c5 := f5();\n"
        "      using var c6 := f6(new W());\n"
        "      using var c7 := f7();\n"
        "      using var c8 := f8();\n"
        "      n := n + c1.N + c2.N + c3.N + c4.N + c5!.N + c6.N;\n"
        "      n := n + c7.N + c8.N;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1600\n");
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "AddressSanitizer"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "LeakSanitizer"));
}

// One path hands over, the other lends: no slot fits both (§36.5 rows 1 and 4),
// and with nothing that gives the type the error asks for one (§27.3, v0.388).
BEZEL_TEST(lambda_fresh_builtin_slot_6710, mixed_paths_have_no_slot_36_5) {
    expectFreshBodyRejected("  public property Pw: W => _w;\n"
                            "  private owned _w: W := new W();\n",
                            "      var f := lambda() => do\n"
                            "        if n > 0 then return new W(); end if;\n"
                            "        return u.Pw;\n      end;\n"
                            "      n := n + f().N;\n",
                            "its return type cannot be inferred to be `owned` or not");
}
