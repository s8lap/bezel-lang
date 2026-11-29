// Codegen - #9886 / §19.3 + §27.5 + §28.9 (v0.360).
//
// THE ISSUE. #694 treats a capturing lambda stored into a field EXACTLY ONCE
// in a method (`F := lambda() => x + 10;`) as a definite escape: the lambda's
// envdtor frees the capture cell it alone holds, and the frame does not.
// #9855 keeps the cell the frame's when a body the frame can make run stores F
// again. Its walk of the frame (FieldStoreUnitWalker9855) visited a `case`
// arm's guard and body but never its PATTERN, and a pattern holds expressions
// that run: a relational pattern's operand (`> Lim()`) and a range pattern's
// bounds are `PatternBound` expressions (§19.3, grammar A.7), and an
// alternative list carries them in any member. When the method called there
// stores F, the first lambda is dropped, its envdtor frees `x`'s cell, and
// `Use`'s next `x := x + 1` reads freed memory (heap-use-after-free).
//
// THE RULE. §27.5: a captured variable is one variable, shared by the frame
// and the closure. §28.9: the closure is released when its last holder lets
// go. So the frame's cell may be handed to the field's lambda only when
// nothing the frame can make run stores the field again, and a pattern's
// operand is something the frame runs. Every row loops 200x (a one-shot UAF
// can read a still-intact freed block) and runs under ASan (runAotChecked).
// The frame reads the captured `x` directly and calls no function value, so
// nothing in it is opaque.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Use` stores F once, runs `stmt`, then reads `x`'s cell again. `Lim` stores
// F again and returns -100.
std::string program(const std::string& stmt) {
    return
        "module M;\n"
        "import System;\n"
        "public class Box\n"
        "  public F: () -> int := lambda() => 0;\n"
        "  public method Lim(): int\n"
        "    F := lambda() => 7;\n"
        "    return -100;\n"
        "  end Lim;\n"
        "  public method Use(n: int, o: Box): int\n"
        "    var x := n;\n"
        "    x := x + 1;\n"
        "    F := lambda() => x + 10;\n"
        "    " + stmt + "\n"
        "    x := x + 1;\n"
        "    return x;\n"
        "  end Use;\n"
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

void expectNoUaf(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// Use(n) = n + 2, summed over 200 calls with n = j mod 4.
const char* kUse = "700\n";

}  // namespace

// §19.3: a relational pattern's operand is an expression the case runs; the
// issue's repro (the case is an expression, `x` is read after it).
BEZEL_TEST(field_lambda_store_from_case_pattern_9886,
           relational_operand_call_in_a_case_expression_stores_the_field_spec_19_3_27_5) {
    expectNoUaf(program("var t := (case x of > Lim() => 1, _ => 0); x := x + t * 0;"),
                kUse);
}

// §19.3: the same operand in a statement-position `case`.
BEZEL_TEST(field_lambda_store_from_case_pattern_9886,
           relational_operand_call_in_a_case_statement_stores_the_field_spec_19_3_27_5) {
    expectNoUaf(program("case x of > Lim() => x := x + 0, _ => x := x + 0 end;"), kUse);
}

// §19.3: a member of a `|` alternative list is a pattern of its own (a
// relational member here), so its operand is reached through the list.
BEZEL_TEST(field_lambda_store_from_case_pattern_9886,
           alternative_member_operand_call_stores_the_field_spec_19_3_27_5) {
    expectNoUaf(program("var t := (case x of < -500 | > Lim() => 1, _ => 0); x := x + t * 0;"),
                kUse);
}

// §19.3: a range pattern's bound is a `PatternBound` expression too.
BEZEL_TEST(field_lambda_store_from_case_pattern_9886,
           range_bound_call_stores_the_field_spec_19_3_27_5) {
    expectNoUaf(program("var t := (case x of -1000 .. Lim() => 1, _ => 0); x := x + t * 0;"),
                kUse);
}

// Boundary control (green before the fix): the same call from the arm's GUARD,
// which the walk already visited. It keeps the guard walk honest under a
// fix that moved the visit from the guard to the pattern, and runs the ASan
// leg a corpus case cannot.
BEZEL_TEST(field_lambda_store_from_case_pattern_9886,
           guard_call_stores_the_field_control_spec_19_3_27_5) {
    expectNoUaf(program("var t := (case x of var v when v > Lim() => 1, _ => 0); "
                        "x := x + t * 0;"),
                kUse);
}
