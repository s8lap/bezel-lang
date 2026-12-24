// narrow #10940 round 4 / spec §22.5 *Optional parameters and named
// arguments*, §4.2 *Target-typed integer constants*, §5.1 *Constant
// narrowing*, §15.4 *Collection literals* (v0.376).
//
// THE DEFECT (the review's G5 finding, on top of the #10940 fix). §22.5 says
// "naming an argument changes which parameter it binds to, never when it
// runs" — so a NAMED argument binds the parameter of that NAME, which need
// not be the parameter at the argument's PLACE in the argument list.
//
// The §4.2 widening gives an unsuffixed integer literal beyond `int`'s range
// the TARGET's type, and at a component-typed site (§15.4's collection-literal
// element) the target is the ELEMENT TYPE of the formal the argument binds
// to. The #10940 fix took that formal from the argument's PLACE, so a named
// argument written out of order was typed at the WRONG parameter.
//
// MEASURED on the #10940 tip (the round-1..3 commits), for
//
//     public static method F(a: Array<ulong>, b: Array<long>): string
//       => $"{a[0]} {b[0]}";
//     ...
//     Q.F(b := [18_000_000_000_000_000_000], a := [1UL]);
//
// the call was ADMITTED and printed `1 -446744073709551616` — the 64-bit
// truncation of 18 000 000 000 000 000 000 (§5.1: "A constant whose value
// does not fit the target's range is a compile error at the conversion site —
// never a silent truncation"). The literal was typed at the parameter at the
// argument's PLACE (`a: Array<ulong>`, which holds the value), and the
// `Array<ulong>` was then stored into `b: Array<long>`, which does not.
//
// THE FIX. The parameter a named argument binds to is looked up BY NAME
// (§22.5) at both positions that carry a component-typed argument — the call
// argument and the constructor argument — so the §4.2 target is the named
// parameter's own element type.
//
// The oracle is `runAot` (the strict AOT path, the only oracle a new row
// uses). Every accepted program is RUN and its stdout is asserted — the rows
// that pin the VALUE are the rows that catch the truncation.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The program's stdout with the trailing whitespace removed — `WriteLine`
// ends the line, and the assertion is about the VALUE, not the terminator.
std::string trimmed(const std::string& s) {
    std::size_t end = s.size();
    while (end > 0 && (s[end - 1] == '\n' || s[end - 1] == '\r' ||
                       s[end - 1] == ' ' || s[end - 1] == '\t'))
        --end;
    return s.substr(0, end);
}

// The shared assertion for an ACCEPTED program: it compiles, it RUNS, it
// exits 0, and its stdout IS `expected` — the value the widened literal must
// have, at the element's declared width.
//
// The stdout assertion is the half that matters for the value: a program that
// compiled but stored the literal at the wrong width would print a different
// number, and this row would be RED.
void expectRunsPrinting(const std::string& src, const std::string& expected) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), expected);
}

// The shared assertion for a REFUSED program: the compiler rejected it at
// COMPILE TIME (not a crash, not a hang, not a runtime signal), and the
// diagnostic says what the row is about.
//
// `failedAtCompileTimeWithRealLocation` is the discriminator that keeps a
// crash from passing as a rejection (issue #3892): a genuine rejection
// carries a real `<path>:<line>:<col>:` prefix, and none of the synthetic
// outcomes does.
void expectRefusedWith(const std::string& src, const std::string& needle) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, needle.c_str()));
}

// The §4.2 refusal the constant gets when it has no target to widen to: the
// literal keeps its own type and does not fit `int`.
const char* kNoTargetText = "integer literal does not fit in `int`";

}  // namespace

// ============================================================================
// The CALL argument — §22.5's named-argument binding.
// ============================================================================

// A NAMED argument out of order, with a value the NAMED parameter cannot
// hold: the literal is typed at `b: Array<long>`, 18 000 000 000 000 000 000
// does not fit `long`, so the program is REFUSED.
//
// §5.1: "A constant whose value does not fit the target's range is a compile
// error at the conversion site — never a silent truncation."
//
// RED without the fix: the call was ADMITTED and printed
// `-446744073709551616` — the literal was typed at the parameter at the
// argument's PLACE (`a: Array<ulong>`, which holds the value), and the
// `Array<ulong>` was stored into `b: Array<long>`, truncating it.
BEZEL_TEST(collection_literal_named_argument_target_10940,
           named_argument_out_of_order_refuses_a_value_that_does_not_fit) {
    expectRefusedWith(
        "module M; import System; public class Q "
        "public static method F(a: Array<ulong>, b: Array<long>): string "
        "  return $\"{a[0]} {b[0]}\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(Q.F(b := [18_000_000_000_000_000_000], a := [1UL])); "
        "return 0; end Main; end Q;",
        kNoTargetText);
}

// A NAMED argument out of order, with a value the NAMED parameter holds: the
// literal is typed at `b: Array<long>` and widens to `long`, and the program
// RUNS and prints the whole value.
//
// The two parameters are chosen so that the PLACE and the NAME disagree about
// the value: `a: Array<uint>` (at the argument's place) cannot hold
// 5 000 000 000 (uint's range ends at 4 294 967 295), while `b: Array<long>`
// (the parameter the argument names) holds it.
//
// RED without the fix: the call was REFUSED — the literal was typed at
// `a: Array<uint>`, which does not hold the value.
BEZEL_TEST(collection_literal_named_argument_target_10940,
           named_argument_out_of_order_widens_at_the_named_parameter) {
    expectRunsPrinting(
        "module M; import System; public class Q "
        "public static method F(a: Array<uint>, b: Array<long>): string "
        "  return $\"{a[0]} {b[0]}\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(Q.F(b := [5_000_000_000], a := [1UL])); "
        "return 0; end Main; end Q;",
        "1 5000000000");
}

// ============================================================================
// The CONSTRUCTOR argument — §22.5 says "every construction site in the
// language reaches it through the same binding — a call, a `new` expression,
// and a record construction alike".
// ============================================================================

// The constructor twin of the first row: the value the NAMED parameter cannot
// hold is REFUSED.
//
// RED without the fix: the constructor was ADMITTED and stored the truncated
// value (`-446744073709551616`).
BEZEL_TEST(collection_literal_named_argument_target_10940,
           constructor_named_argument_out_of_order_refuses_a_value_that_does_not_fit) {
    expectRefusedWith(
        "module M; import System; public class Box "
        "public A: Array<ulong>; public B: Array<long>; "
        "public constructor(a: Array<ulong>, b: Array<long>) "
        "  A := a; B := b; end constructor; "
        "end Box; public class Program "
        "public static method Main(): int "
        "var x := new Box(b := [18_000_000_000_000_000_000], a := [1UL]); "
        "Console.WriteLine(x.B[0]); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}

// The constructor twin of the second row: the value the NAMED parameter holds
// is admitted, at the named parameter's own width.
//
// RED without the fix: the construction was REFUSED — the literal was typed
// at `a: Array<uint>`, which does not hold the value.
BEZEL_TEST(collection_literal_named_argument_target_10940,
           constructor_named_argument_out_of_order_widens_at_the_named_parameter) {
    expectRunsPrinting(
        "module M; import System; public class Box "
        "public A: Array<uint>; public B: Array<long>; "
        "public constructor(a: Array<uint>, b: Array<long>) "
        "  A := a; B := b; end constructor; "
        "end Box; public class Program "
        "public static method Main(): int "
        "var x := new Box(b := [5_000_000_000], a := [1UL]); "
        "Console.WriteLine(x.B[0]); "
        "return 0; end Main; end Program;",
        "5000000000");
}
