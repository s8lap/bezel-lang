// Codegen - #9769 / §22.3 + §27.5 + §28.9 (v0.360).
//
// THE ISSUE. #9746 counts an implicit-`this` field passed `out` or `ref`
// (`Program.Mk(out F)`) as a second store to the field, so the field's lambda
// is no longer a definite escape and its envdtor no longer frees the capture
// cell. The explicit spelling `Program.Mk(out this.F)` was not counted: the
// out write dropped the env, the envdtor freed `r`'s capture cell, and `Use`
// then read it (heap-use-after-free).
//
// THE RULE. §22.3: an `out` argument is assigned by the callee and copied back
// on normal return; a `ref` argument is a true alias the callee may write.
// §27.5: a captured variable lives as long as its declaring scope. §28.9.
// `this.F` and `F` name the same field, so both spellings count alike.
// A different object's field (`other.F`) is not this field.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& call) {
    return
        "module M;\n"
        "import System;\n"
        "public class Box\n"
        "  public F: () -> int := lambda() => 0;\n"
        "  public method Use(n: int, o: Box): int\n"
        "    var r := lambda() => n + 1;\n"
        "    F := lambda() => r() + 10;\n"
        "    var a := F();\n"
        "    var me := this;\n"
        "    " + call + "\n"
        "    return r() + a + F();\n"
        "  end Use;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Mk(out f: () -> int)\n"
        "    f := lambda() => 9;\n"
        "  end Mk;\n"
        "  public static method Rf(ref f: () -> int)\n"
        "    f := lambda() => 9;\n"
        "  end Rf;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var b := new Box();\n"
        "    var c := new Box();\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + b.Use(j mod 4, c);\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// LeakSanitizer's byte count (0 when it printed no summary); prints it.
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

void expectNoUaf(const std::string& src, const std::string& out,
                 unsigned long long maxLeakBytes) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    // The measured leak is the row's CEILING (#9952): a leak that grows fails.
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

}  // namespace

// The issue's repro. Expected sum 4800.
BEZEL_TEST(closure_this_field_out_ref_9769, out_this_field_spec_22_3) {
    expectNoUaf(program("Program.Mk(out this.F);"), "4800\n", 1600ull);
}

// `ref this.F` with a writing callee. Expected sum 4800.
BEZEL_TEST(closure_this_field_out_ref_9769, ref_this_field_spec_22_3) {
    expectNoUaf(program("Program.Rf(ref this.F);"), "4800\n", 1600ull);
}

// Over-match control: `o.F` is another object's field, so this.F keeps its
// own lambda: r()+a+F() = 3n+23 per call. Expected sum 5500.
BEZEL_TEST(closure_this_field_out_ref_9769, other_object_field_is_not_this_field) {
    expectNoUaf(program("Program.Mk(out o.F);"), "5500\n", 1600ull);
}

// #9833: `me` is a local alias of `this`, so `out me.F` is a second store to
// this.F (aliasing is not decidable syntactically; any `X.F` argument counts).
// Expected sum 4800.
BEZEL_TEST(closure_this_field_out_ref_9769, out_alias_of_this_field_9833) {
    expectNoUaf(program("Program.Mk(out me.F);"), "4800\n", 1600ull);
}

// #9833: the `ref` spelling through the alias. Expected sum 4800.
BEZEL_TEST(closure_this_field_out_ref_9769, ref_alias_of_this_field_9833) {
    expectNoUaf(program("Program.Rf(ref me.F);"), "4800\n", 1600ull);
}

// #9843: a plain assignment `me.F := lambda` through the alias `me` of `this`
// is a second store to this.F (§22.3, §27.5, §28.9). Expected sum 4400.
BEZEL_TEST(closure_this_field_out_ref_9769, assign_alias_of_this_field_9843) {
    expectNoUaf(program("me.F := lambda() => 7;"), "4400\n", 1600ull);
}

// #9843 control: `o.F := lambda` stores to another object, so this.F keeps
// its own lambda (3n+23 per call). Expected sum 5500.
BEZEL_TEST(closure_this_field_out_ref_9769, assign_other_object_field_9843) {
    expectNoUaf(program("o.F := lambda() => 7;"), "5500\n", 1600ull);
}

// #9849: the #9843 store made INSIDE a nested lambda of the method (`g` is
// called once). `me` aliases `this`, so the store is a second store to this.F
// and the field lambda must not free `r`'s capture cell (§22.3, §27.5, §28.9).
// Expected sum 4400.
BEZEL_TEST(closure_this_field_out_ref_9769, assign_alias_in_nested_lambda_called_once_9849) {
    expectNoUaf(program("var g := lambda() => do me.F := lambda() => 7; return 0; end;"
                        " var z := g();"),
                "4400\n", 1600ull);
}

// #9849: the nested lambda is called in a loop. Expected sum 4400.
BEZEL_TEST(closure_this_field_out_ref_9769, assign_alias_in_nested_lambda_loop_9849) {
    expectNoUaf(program("var g := lambda() => do me.F := lambda() => 7; return 0; end;"
                        " for var k in 0 ..< 3 do var z := g(); end for;"),
                "4400\n", 1600ull);
}

// #9849: two levels of nesting. Expected sum 4400.
BEZEL_TEST(closure_this_field_out_ref_9769, assign_alias_in_twice_nested_lambda_9849) {
    expectNoUaf(program("var g := lambda() => do"
                        " var h := lambda() => do me.F := lambda() => 7; return 0; end;"
                        " return h(); end; var z := g();"),
                "4400\n", 1600ull);
}

// #9849: the `out` argument form inside a nested lambda (#9769/#9833).
// Expected sum 4800.
BEZEL_TEST(closure_this_field_out_ref_9769, out_alias_in_nested_lambda_9849) {
    expectNoUaf(program("var g := lambda() => do Program.Mk(out me.F); return 0; end;"
                        " var z := g();"),
                "4800\n", 1600ull);
}

// #9849 control: a nested-lambda store to ANOTHER object's field leaves
// this.F alone (3n+23 per call). Expected sum 5500.
BEZEL_TEST(closure_this_field_out_ref_9769, assign_other_object_in_nested_lambda_9849) {
    expectNoUaf(program("var g := lambda() => do o.F := lambda() => 7; return 0; end;"
                        " var z := g();"),
                "5500\n", 1600ull);
}
