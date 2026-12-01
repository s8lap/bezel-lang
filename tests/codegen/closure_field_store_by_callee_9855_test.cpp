// Codegen - #9855 / §27.5 + §28.9 + §29.11 + §30.1 (v0.360).
//
// THE ISSUE. #694 treats a capturing lambda stored into a field EXACTLY ONCE
// in a method (`F := lambda() => r() + 10;`) as a definite escape: the
// lambda's envdtor frees the capture cell it alone holds, and the frame does
// not. #9769 / #9833 / #9843 / #9849 count a second store spelled in the SAME
// body. A store made by a CALLEE was not counted: `Use` stores F, calls a
// method (a plain method, an iterator, an async method; directly, or from a
// lambda the callee calls) that stores `me.F := lambda() => 7;`, which drops
// the first lambda, whose envdtor frees `r`'s capture cell; `Use` then calls
// `r()` and reads freed memory (heap-use-after-free). Recursion, and two
// interleaved enumerations of one iterator method, are the same shape: the
// body's own store runs again while its frame lives.
//
// THE RULE. §27.5: a captured variable is one variable, shared by the frame
// and the closure. §28.9: the closure is released when its last holder lets
// go. So the frame's cell may be handed to the field's lambda only when
// nothing the frame can make run stores the field again. §29.11: each
// enumeration of an iterator method is an independent activation; §30.1: an
// async method is suspended and resumed. Every row loops 200x (a one-shot UAF
// can read a still-intact freed block) and runs under ASan (runAotChecked).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Use` stores F once, reads it, runs `call`, then reads `r`'s cell through
// `r()` and the field again. `members` declares the callee.
std::string program(const std::string& call, const std::string& members) {
    return
        "module M;\n"
        "import System;\n"
        "public class Box\n"
        "  public F: () -> int := lambda() => 0;\n"
        "  public G: () -> int := lambda() => 0;\n"
        "  public method Use(n: int, o: Box): int\n"
        "    var r := lambda() => n + 1;\n"
        "    F := lambda() => r() + 10;\n"
        "    var a := F();\n"
        "    var me := this;\n"
        "    " + call + "\n"
        "    return r() + a + F();\n"
        "  end Use;\n" +
        members +
        "end Box;\n"
        "public class Program\n"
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    // The measured leak is the row's CEILING (#9952): a leak that grows fails.
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

// With the callee's store: Use(n) = (n+1) + (n+11) + 7, summed over 200
// calls with n = j mod 4.
const char* kCalleeStores = "4400\n";

}  // namespace

// The issue's plain-method shape: the callee stores the field directly.
BEZEL_TEST(closure_field_store_by_callee_9855,
           plain_method_callee_stores_the_field_spec_27_5_28_9) {
    expectNoUaf(program("SetF();",
                        "  public method SetF()\n"
                        "    F := lambda() => 7;\n"
                        "  end SetF;\n"),
                kCalleeStores, 1600ull);
}

// The plain-method callee stores the field from a lambda it calls.
BEZEL_TEST(closure_field_store_by_callee_9855,
           plain_method_callee_stores_the_field_in_a_nested_lambda_spec_27_5_28_9) {
    expectNoUaf(program("SetF();",
                        "  public method SetF()\n"
                        "    var g := lambda() => do F := lambda() => 7; return 0; end;\n"
                        "    var z := g();\n"
                        "  end SetF;\n"),
                kCalleeStores, 1600ull);
}

// An iterator method stores the field through an alias of the receiver while
// the caller enumerates it (§29.3).
BEZEL_TEST(closure_field_store_by_callee_9855,
           iterator_callee_stores_the_field_through_an_alias_spec_27_5_29_3) {
    expectNoUaf(program("var s := 0; for var v in Gen(me) do s := s + v; end for;",
                        "  public static method Gen(me: Box): IEnumerable<int>\n"
                        "    me.F := lambda() => 7;\n"
                        "    yield return 1;\n"
                        "  end Gen;\n"),
                kCalleeStores, 1600ull);
}

// The iterator stores the field from a lambda it calls.
BEZEL_TEST(closure_field_store_by_callee_9855,
           iterator_callee_stores_the_field_in_a_nested_lambda_spec_27_5_29_3) {
    expectNoUaf(program("var s := 0; for var v in Gen(me) do s := s + v; end for;",
                        "  public static method Gen(me: Box): IEnumerable<int>\n"
                        "    var g := lambda() => do me.F := lambda() => 7; return 0; end;\n"
                        "    var z := g();\n"
                        "    yield return 1;\n"
                        "  end Gen;\n"),
                kCalleeStores, 1600ull);
}

// An async method stores the field (§30.1).
BEZEL_TEST(closure_field_store_by_callee_9855,
           async_callee_stores_the_field_spec_27_5_30_1) {
    expectNoUaf(program("var t := Als();",
                        "  public async method Als(): Task<int>\n"
                        "    F := lambda() => 7;\n"
                        "    return 1;\n"
                        "  end Als;\n"),
                kCalleeStores, 1600ull);
}

// The async method stores the field from a lambda it calls.
BEZEL_TEST(closure_field_store_by_callee_9855,
           async_callee_stores_the_field_in_a_nested_lambda_spec_27_5_30_1) {
    expectNoUaf(program("var t := Als();",
                        "  public async method Als(): Task<int>\n"
                        "    var g := lambda() => do F := lambda() => 7; return 0; end;\n"
                        "    var z := g();\n"
                        "    return 1;\n"
                        "  end Als;\n"),
                kCalleeStores, 1600ull);
}

// The callee is the method itself: the recursive activation's own store
// drops the outer activation's lambda. After the recursion F holds the
// innermost activation's lambda (n = 0): Use(n) = (n+1) + (n+11) + 11.
BEZEL_TEST(closure_field_store_by_callee_9855,
           recursive_call_stores_the_field_again_spec_27_5_28_9) {
    expectNoUaf(program("if n > 0 then var q := Use(n - 1, o); end if;", ""),
                "5200\n", 4000ull);
}

// §29.11: two enumerations of one iterator method on one object, the second
// nested in the first: the inner activation's store drops the lambda the
// outer one's frame still reads through its captured cell.
BEZEL_TEST(closure_field_store_by_callee_9855,
           interleaved_enumerations_of_one_iterator_spec_27_5_29_11) {
    expectNoUaf(R"BZL(module M;
import System;
public class Box
  public F: () -> int := lambda() => 0;
  public method Gen(n: int): IEnumerable<int>
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    yield return F();
    yield return r();
  end Gen;
end Box;
public class Program
  public static method Main(): int
    var total := 0;
    var b := new Box();
    for var j in 0 ..< 200 do
      for var x in b.Gen(j mod 4) do
        for var y in b.Gen(1) do total := total + x + y; end for;
      end for;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL",
                "11600\n", 4800ull);
}

// CONTROL (base-green): the callee stores a DIFFERENT field, and nothing in
// the module stores F but `Use`: the lambda stays a definite escape, so its
// envdtor frees the cell once. Use(n) = (n+1) + (n+11) + (n+11).
BEZEL_TEST(closure_field_store_by_callee_9855,
           control_callee_stores_another_field_spec_27_5_28_9) {
    expectNoUaf(program("SetG(o); SetG(me);",
                        "  public static method SetG(x: Box)\n"
                        "    x.G := lambda() => 7;\n"
                        "  end SetG;\n"),
                "5500\n", 0ull);
}
