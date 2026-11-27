// Spec-derived regression tests for issue #9687: a lambda argument that
// captures `p`, and an UNMARKED owning-family literal argument of the SAME
// statement that consumes `p` (§28.3 *Captured owned bindings*, §22.5,
// §28.3's consume table row K3.1, v0.360).
//
//   var p := new Pt(8);
//   FnB(lambda() => p.v, [p]);   // FnB(f: () -> int, xs: owned OwningArray<Pt>)
//
// §28.3's consume table, row K3.1: "store into an `owned` field or
// owning-collection slot ... | none - the declared slot announces
// (marker-free) | moved-from". So the element `p` is transferred away by the
// statement exactly as `[move p]` is. §28.3 *Captured owned bindings*: a
// captured owned binding is borrow-state throughout the closure and the
// capture READS it, and §22.5 fixes only when the argument EXPRESSIONS run,
// not when the callee invokes the closure, so the closure would read the
// transferred value.
//
// THE DEFECT (MEASURED on r30-c1 @ 65cea7147): the marked `[move p]` spelling
// was already rejected ("closure captures `p` whose owned value is transferred
// away by this same statement"), because the same-statement capture scan
// records a `move` operand; the unmarked owning-slot element was not recorded,
// so the program compiled and `f()` in the callee read the slot codegen had
// nulled at the literal (ASan SEGV, address 0xc).
//
// ORACLE: `runAotChecked`. Each reject row pins the existing diagnostic text
// AND the real `line:column` of the captured `p` inside the lambda. The two
// named controls (a BORROWING-family literal, and a lambda that does not
// capture `p`) run 200 iterations and print. The other spec-decided twins
// live in the conformance corpus candidates, not here.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// All on line 1 so the program body's own lines are countable.
constexpr const char* kPrelude =
    "module M; import System; "
    "class Pt "
    "  public v: int; "
    "  public constructor(v: int) this.v := v; end constructor; "
    "end Pt; "
    "class Holder3 "
    "  public owned items: OwningArray<Pt>; "
    "  public n: int; "
    "  public constructor(f: () -> int, xs: owned OwningArray<Pt>) "
    "    this.items := xs; this.n := f(); "
    "  end constructor; "
    "end Holder3; "
    "public class Program "
    "  public static method FnB(f: () -> int, xs: owned OwningArray<Pt>): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end FnB; "
    "  public static method FnA(xs: owned OwningArray<Pt>, f: () -> int): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end FnA; "
    "  public static method FnN(f: () -> int, "
    "                           xs: owned OwningArray<OwningArray<Pt>>): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end FnN; "
    "  public static method FnD(f: () -> int, "
    "                           xs: owned OwningDictionary<string, Pt>): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end FnD; "
    "  public static method FnS(f: () -> int, xs: Array<Pt>): int "
    "    return xs.Count + f(); "
    "  end FnS; "
    "  public static method Wrap(xs: owned OwningArray<Pt>): owned OwningArray<Pt> "
    "    return xs; "
    "  end Wrap; "
    "  public static method Main(): int\n";

// `extraMethods` (ending in its own newline) sits AFTER Main, so the prelude's
// line count and every row's `Main` body lines are unchanged.
std::string program(const std::string& bodyLines,
                    const std::string& extraMethods = "") {
    return std::string(kPrelude) + bodyLines +
           "  end Main;\n" + extraMethods +
           "end Program;\n";
}

// 1-based `line:column` of byte `offset` in `src`.
std::string lineCol(const std::string& src, std::size_t offset) {
    std::size_t line = 1, last = std::string::npos;
    for (std::size_t i = 0; i < offset; ++i)
        if (src[i] == '\n') { ++line; last = i; }
    const std::size_t col = (last == std::string::npos) ? offset + 1 : offset - last;
    return std::to_string(line) + ":" + std::to_string(col);
}

// Rejected at compile time with the same-statement capture error on `name`,
// located at the capture: `marker` is a unique substring of `src` whose byte
// `markerOffset` is the captured identifier inside the lambda.
void expectCaptureRejected(const JitResult& r, const std::string& src,
                           const char* name, const char* marker,
                           std::size_t markerOffset) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    const std::size_t at = src.find(marker);
    BEZEL_EXPECT_TRUE(at != std::string::npos);
    const std::string needle =
        ":" + lineCol(src, at + markerOffset) + ": closure captures `" +
        std::string(name) +
        "` whose owned value is transferred away by this same statement "
        "(§28.3 / §22.5)";
    bool found = false;
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics()) {
        all += d.message;
        if (d.message.find(needle) != std::string::npos) found = true;
    }
    if (!found)
        std::cout << "    [ EXPECTED ] " << needle << "\n    [ GOT ] " << all << "\n";
    BEZEL_EXPECT_TRUE(found);
}

}  // namespace

// ROW 1 — the issue's repro: the lambda argument BEFORE the unmarked owning
// literal argument, in a bare call statement.
// RED on the base: accepted, then an ASan SEGV in the lambda at run time.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           lambda_before_unmarked_owning_literal_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    FnB(lambda() => p.v, [p]);\n"
        "    return 0;\n");
    expectCaptureRejected(runAotChecked(src), src, "p", "=> p.v, [p]", 3);
}

// ROW 2 — two bindings in one literal, both captured: each capture is the
// error. RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           two_unmarked_elements_both_captured_are_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var q := new Pt(9);\n"
        "    Console.WriteLine(FnB(lambda() => p.v + q.v, [p, q]));\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    expectCaptureRejected(r, src, "p", "=> p.v + q.v", 3);
    expectCaptureRejected(r, src, "q", "+ q.v, [p, q]", 2);
}

// ROW 3 — a NESTED literal: the inner literal's slot consumes `p` (§15.4
// resolution 3). RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           nested_owning_literal_element_is_rejected_spec_15_4) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    Console.WriteLine(FnN(lambda() => p.v, [[p]]));\n"
        "    return 0;\n");
    expectCaptureRejected(runAotChecked(src), src, "p", "=> p.v, [[p]]", 3);
}

// ROW 4 — an owning DICTIONARY literal's VALUE slot consumes `p` (an owning
// dictionary owns its values). RED on the base: accepted, then an ASan SEGV.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           owning_dictionary_literal_value_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    Console.WriteLine(FnD(lambda() => p.v, [\"a\": p]));\n"
        "    return 0;\n");
    expectCaptureRejected(runAotChecked(src), src, "p", "=> p.v, [\"a\"", 3);
}

// ROW 5 — the constructor twin, in a local-declaration initializer.
// RED on the base: accepted, then an ASan SEGV in the constructor's `f()`.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           constructor_argument_owning_literal_is_rejected_spec_22_5) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var h := new Holder3(lambda() => p.v, [p]);\n"
        "    Console.WriteLine(h.n);\n"
        "    return 0;\n");
    expectCaptureRejected(runAotChecked(src), src, "p", "=> p.v, [p]", 3);
}

// ROW 6 — the literal is the argument of an inner call that is itself an
// argument of the statement; and the source is an `owned` PARAMETER (`Use`,
// after Main). RED on the base: accepted, then an ASan SEGV.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           owned_parameter_and_inner_call_literal_are_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    Console.WriteLine(FnB(lambda() => p.v, Wrap([p])));\n"
        "    Console.WriteLine(Use(new Pt(9)));\n"
        "    return 0;\n",
        "  public static method Use(p: owned Pt): int "
        "return FnB(lambda() => p.v, [p]); end Use;\n");
    const JitResult r = runAotChecked(src);
    expectCaptureRejected(r, src, "p", "=> p.v, Wrap([p])", 3);
    expectCaptureRejected(r, src, "p", "=> p.v, [p]); end Use", 3);
}

// ROW 7 — the lambda AFTER the literal: the check is order-independent within
// the statement. RED on the base: rejected only by the later-argument read
// (#9649), without the capture diagnostic this row pins.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           lambda_after_unmarked_owning_literal_is_rejected_spec_22_5) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    Console.WriteLine(FnA([p], lambda() => p.v));\n"
        "    return 0;\n");
    expectCaptureRejected(runAotChecked(src), src, "p", "=> p.v))", 3);
}

// BOUNDARY CONTROL 1 (green on the base AND with the fix): a BORROWING-family
// literal (`Array<Pt>`) does not own its element slots, so `[p]` borrows `p`
// and the capture is legal. 200 iterations, printed.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           borrowing_literal_with_capturing_lambda_is_accepted_200x_spec_15_4) {
    const std::string src = program(
        "    var s := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var p := new Pt(i);\n"
        "      s := s + FnS(lambda() => p.v, [p]);\n"
        "    end;\n"
        "    Console.WriteLine(s);\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // sum over i of (1 + i) = 200 + 19900
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("20100\n"));
}

// BOUNDARY CONTROL 2 (green on the base AND with the fix): a lambda that does
// NOT capture `p` next to the owning literal that consumes it. 200
// iterations, printed.
BEZEL_TEST(ownership_owning_literal_same_stmt_capture_9687,
           non_capturing_lambda_with_owning_literal_is_accepted_200x_spec_28_3) {
    const std::string src = program(
        "    var s := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var p := new Pt(i);\n"
        "      var k := 3;\n"
        "      s := s + FnB(lambda() => k, [p]);\n"
        "    end;\n"
        "    Console.WriteLine(s);\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("800\n"));
}
