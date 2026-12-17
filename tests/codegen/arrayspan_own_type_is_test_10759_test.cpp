// Codegen — fix #10759 (§12.7 / §17.4, v0.361): a type test over a stdlib
// VALUE BUILTIN that carries NO user TypeDecl — the SPAN VIEWS (§4.14 / §4.15)
// — must be decided at the operand's STATIC type.
//
// THE GOVERNING TEXT.
//
//   * spec §12.7 (v0.361) *Type tests: `is`, `is not`, `as`*:
//     "A test naming the operand's own type is admitted: statically true (for
//      `as`, the value wrapped as `T?`), or, over the nullable form, the null
//      test."
//   * spec §12.7 (v0.361), same section:
//     "A nullable target tests as its underlying type: `x is T?` has the
//      answer of `x is T` and narrows as it does … and `x as T?` is `x as T`."
//   * spec §17.4 (v0.361) *The `is`, `is not`, and `as` operators*:
//     "`as` on value types … produces `T?` … The result type of `as` is
//      always nullable, independent of whether the target is a value or
//      reference type."
//
// THE DEFECT (MEASURED on the base `r30-c1` @ `d9f3baa30` — every row below
// is RED on it):
//
//   The issue's own program
//
//     var a: Array<int> := [1,2,3];
//     var s := a.AsSpan();
//     Console.WriteLine(s is ArraySpan<int>);
//     Console.WriteLine(s is ArraySpan<int>?);
//     var r := 0..<5;
//     Console.WriteLine(r is Range<int>);
//
//   compiled with the internal warning #3079 ("the argument of this
//   `Console.WriteLine` failed to lower to a value, so the whole statement
//   emits nothing — not even the line terminator") on BOTH ArraySpan lines,
//   and printed only the `Range<int>` line ("True"). The bound spelling
//   `var b := s is ArraySpan<int>;` read FALSE.
//
//   WHY. `Emitter::lowerTypeTest` decides a test over a VALUE-typed operand
//   STATICALLY, but the SPAN VIEWS resolve to a DECLARATION-LESS Named ref
//   (`sema/SpanFamily.hpp`: "each resolves to a declaration-less Named
//   TypeRef"), so neither `concreteValueTypeOperand` (which needs a
//   `declaration`) nor `valueBuiltinName` (which is the BOX-key set, and the
//   span family is deliberately NOT a box key — a span boxes into
//   IReadOnlySpan<T> (§4.16) through its own vtable) admitted the operand;
//   and the `!targetDesc` bail fired FIRST for it (a span carries no runtime
//   descriptor — it is not boxed and not a reference type), so the test was
//   DROPPED and the statement emitted nothing.
//
// ORACLE. `runAot` — the real AOT path (fork-isolated `Driver::compileFile`
// + clang link + native exec). The generated code is also ASan-instrumented
// under `BEZEL_AOT_FORCE_SANITIZE=address`; the rows below read the
// program's STDOUT, so a dropped test shows up as an EMPTY line, not as a
// crash.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's VERBATIM program, with the body supplied by each row.
std::string prog(const std::string& body) {
    return
        "module M;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var a: Array<int> := [1,2,3];\n"
        "    var s := a.AsSpan();\n" +
        body +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

void expectOut(const std::string& src, const char* want) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(want));
}

}  // namespace

// §12.7: "A test naming the operand's own type is admitted: statically true",
// and "a nullable target tests as its underlying type: `x is T?` has the
// answer of `x is T`". The `Range<int>` line is the issue's own control — it
// already answered `True` on the base, because a `Range` carries the builtin
// range class sym (a `declaration`) while a span view carries none.
//
// Pre-fix: the two ArraySpan lines emitted NOTHING (internal warning #3079).
BEZEL_TEST(arrayspan_own_type_is_test_10759,
           arrayspan_is_own_type_spec_12_7) {
    expectOut(prog(
        "    Console.WriteLine(s is ArraySpan<int>);\n"
        "    Console.WriteLine(s is ArraySpan<int>?);\n"
        "    var r := 0..<5;\n"
        "    Console.WriteLine(r is Range<int>);\n"),
        "True\nTrue\nTrue\n");
}

// §12.7: the same test in its BOUND spelling — the issue's second symptom
// ("`var b := s is ArraySpan<int>;` producing False for an `ArraySpan<int>`
// operand"). The answer is the same static one.
//
// Pre-fix: read False.
BEZEL_TEST(arrayspan_own_type_is_test_10759,
           arrayspan_is_bound_form_spec_12_7) {
    expectOut(prog(
        "    var b := s is ArraySpan<int>;\n"
        "    Console.WriteLine(b);\n"),
        "True\n");
}

// §17.4: `is not` is the negation, and `as` on a value type produces `T?` —
// the value wrapped as `T?` on a match (§12.7), so the `as` result is not
// null.
//
// Pre-fix: `s is not ArraySpan<int>` emitted NOTHING (the dropped test), and
// `s as ArraySpan<int>` yielded `null` (so `c <> null` read False).
BEZEL_TEST(arrayspan_own_type_is_test_10759,
           arrayspan_is_not_and_as_spec_17_4) {
    expectOut(prog(
        "    Console.WriteLine(s is not ArraySpan<int>);\n"
        "    var c := s as ArraySpan<int>;\n"
        "    Console.WriteLine(c <> null);\n"),
        "False\nTrue\n");
}
